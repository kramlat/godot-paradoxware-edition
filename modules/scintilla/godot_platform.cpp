#include "scintilla_headers.h"

#include "godot_platform.h"
#include "scintilla_view.h"

#include "core/io/image.h"
#include "core/math/geometry_2d.h"
#include "core/string/print_string.h"
#include "scene/gui/item_list.h"
#include "scene/main/viewport.h"
#include "scene/resources/image_texture.h"
#include "servers/rendering/rendering_server.h"
#include "servers/text/text_server.h"

// ---- painter ----

void ScintillaPainter::begin(RID p_parent) {
	parent = p_parent;
	for (const RID &layer : layers) {
		RenderingServer::get_singleton()->canvas_item_clear(layer);
	}
	clips.clear();
	textures.clear();
	used = 0;
	new_layer = true;
}

RID ScintillaPainter::target() {
	if (new_layer) {
		RenderingServer *rs = RenderingServer::get_singleton();
		if (used == (int)layers.size()) {
			RID item = rs->canvas_item_create();
			rs->canvas_item_set_parent(item, parent);
			layers.push_back(item);
		}
		const RID item = layers[used];
		// Behind the scroll bars and popups, which are child nodes.
		rs->canvas_item_set_draw_index(item, -1000000 + used);
		const bool clipped = !clips.is_empty();
		rs->canvas_item_set_custom_rect(item, clipped, clipped ? clips[clips.size() - 1] : Rect2());
		rs->canvas_item_set_clip(item, clipped);
		used++;
		new_layer = false;
	}
	return layers[used - 1];
}

void ScintillaPainter::push_clip(const Rect2 &p_rect) {
	clips.push_back(clips.is_empty() ? p_rect : clips[clips.size() - 1].intersection(p_rect));
	new_layer = true;
}

void ScintillaPainter::pop_clip() {
	if (!clips.is_empty()) {
		clips.remove_at(clips.size() - 1);
		new_layer = true;
	}
}

void ScintillaPainter::release() {
	images.clear();
	for (const RID &layer : layers) {
		RenderingServer::get_singleton()->free_rid(layer);
	}
	layers.clear();
	used = 0;
	new_layer = true;
}

static Ref<Font> code_font;

void scintilla_godot_set_code_font(const Ref<Font> &p_font) {
	code_font = p_font;
}

namespace Scintilla::Internal {

static ::Color to_color(ColourRGBA c) {
	return ::Color(c.GetRed() / 255.0f, c.GetGreen() / 255.0f, c.GetBlue() / 255.0f, c.GetAlpha() / 255.0f);
}

static Rect2 to_rect(PRectangle rc) {
	return Rect2(rc.left, rc.top, rc.Width(), rc.Height());
}

// Decodes UTF-8 one character at a time, so that byte positions stay exact even
// for invalid input. r_ends receives the byte offset after each character.
static ::String decode(std::string_view text, LocalVector<int> *r_ends) {
	LocalVector<char32_t> chars;
	const unsigned char *s = reinterpret_cast<const unsigned char *>(text.data());
	const size_t len = text.size();
	for (size_t i = 0; i < len;) {
		const unsigned char c = s[i];
		int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2
				: (c >> 4) == 14			  ? 3
				: (c >> 3) == 30			  ? 4
											  : 0;
		char32_t cp = n == 1 ? c : n == 2 ? c & 0x1f
				: n == 3				  ? c & 0x0f
										  : c & 0x07;
		bool ok = n > 0 && i + n <= len;
		for (int j = 1; ok && j < n; j++) {
			ok = (s[i + j] & 0xc0) == 0x80;
			cp = (cp << 6) | (s[i + j] & 0x3f);
		}
		if (!ok || cp == 0) {
			cp = 0xfffd;
			n = 1;
		}
		chars.push_back(cp);
		i += n;
		if (r_ends) {
			r_ends->push_back(i);
		}
	}
	chars.push_back(0);
	return ::String(chars.ptr());
}

// ---- fonts ----

class FontGodot : public Font {
public:
	Ref<::Font> font;
	int size = 14;

	explicit FontGodot(const FontParameters &fp) {
		size = MAX(1, (int)Math::round(fp.size));
		const bool bold = static_cast<int>(fp.weight) >= 600;
		if ((bold || fp.italic) && code_font.is_valid()) {
			Ref<FontVariation> variation;
			variation.instantiate();
			variation->set_base_font(code_font);
			variation->set_variation_embolden(bold ? 0.6f : 0.0f);
			if (fp.italic) {
				variation->set_variation_transform(Transform2D(1.0f, 0.2f, 0.0f, 1.0f, 0.0f, 0.0f));
			}
			font = variation;
		} else {
			font = code_font;
		}
	}
};

std::shared_ptr<Font> Font::Allocate(const FontParameters &fp) {
	return std::make_shared<FontGodot>(fp);
}

static const FontGodot *as_godot(const Font *f) {
	const FontGodot *g = static_cast<const FontGodot *>(f);
	return g && g->font.is_valid() ? g : nullptr;
}

// ---- surface ----

// One drawing operation. A surface with a painter draws it at once; a pixmap
// keeps it and replays it when copied.
struct Prim {
	enum Kind {
		RECT,
		POLYGON,
		POLYLINE,
		TEXT,
		CIRCLE,
		TEXTURE,
	};
	Kind kind = RECT;
	Rect2 rect;
	::Color color;
	Vector<Point2> points;
	Vector<::Color> colors;
	float width = 1.0f;
	::String text;
	Ref<::Font> font;
	int size = 0;
	Ref<Texture2D> texture;
};

class SurfaceGodot : public Surface {
	ScintillaPainter *painter = nullptr;
	LocalVector<Prim> record;
	bool initialised = false;

	void render(const Prim &p, const Vector2 &offset) {
		RenderingServer *rs = RenderingServer::get_singleton();
		const RID item = painter->target();
		Vector<Point2> points = p.points;
		for (int i = 0; i < points.size(); i++) {
			points.write[i] += offset;
		}
		Rect2 rect = p.rect;
		rect.position += offset;
		switch (p.kind) {
			case Prim::RECT:
				rs->canvas_item_add_rect(item, rect, p.color);
				break;
			case Prim::POLYGON:
				if (!Geometry2D::triangulate_polygon(points).is_empty()) {
					rs->canvas_item_add_polygon(item, points, p.colors);
				}
				break;
			case Prim::POLYLINE:
				rs->canvas_item_add_polyline(item, points, p.colors, p.width);
				break;
			case Prim::TEXT:
				p.font->draw_string(item, rect.position, p.text, HORIZONTAL_ALIGNMENT_LEFT, -1, p.size, p.color);
				break;
			case Prim::CIRCLE:
				rs->canvas_item_add_circle(item, rect.get_center(), MIN(rect.size.x, rect.size.y) / 2, p.color);
				break;
			case Prim::TEXTURE:
				p.texture->draw_rect(item, rect);
				painter->textures.push_back(p.texture);
				break;
		}
	}

	void emit(const Prim &p) {
		if (painter) {
			render(p, Vector2());
		} else {
			record.push_back(p);
		}
	}

	void fill(PRectangle rc, ColourRGBA colour) {
		if (rc.Width() <= 0 || rc.Height() <= 0 || colour.GetAlpha() == 0) {
			return;
		}
		Prim p;
		p.kind = Prim::RECT;
		p.rect = to_rect(rc);
		p.color = to_color(colour);
		emit(p);
	}

	void outline(const Vector<Point2> &pts, ColourRGBA colour, float width) {
		if (pts.size() < 2 || colour.GetAlpha() == 0) {
			return;
		}
		Prim p;
		p.kind = Prim::POLYLINE;
		p.points = pts;
		p.colors.push_back(to_color(colour));
		p.width = MAX(1.0f, width);
		emit(p);
	}

	void text(PRectangle rc, const Font *font_, XYPOSITION ybase, std::string_view s, ColourRGBA fore) {
		const FontGodot *f = as_godot(font_);
		if (!f || s.empty()) {
			return;
		}
		Prim p;
		p.kind = Prim::TEXT;
		p.rect = Rect2(rc.left, ybase, 0, 0);
		p.color = to_color(fore);
		p.text = decode(s, nullptr);
		p.font = f->font;
		p.size = f->size;
		emit(p);
	}

public:
	void Init(WindowID) override {
		painter = nullptr;
		initialised = true;
	}
	void Init(SurfaceID sid, WindowID) override {
		painter = static_cast<ScintillaPainter *>(sid);
		initialised = true;
	}
	std::unique_ptr<Surface> AllocatePixMap(int, int) override {
		std::unique_ptr<SurfaceGodot> s = std::make_unique<SurfaceGodot>();
		s->initialised = true;
		return s;
	}
	void SetMode(SurfaceMode) override {}
	void Release() noexcept override { painter = nullptr; }
	int SupportsFeature(Scintilla::Supports feature) noexcept override {
		return feature == Scintilla::Supports::FractionalStrokeWidth || feature == Scintilla::Supports::TranslucentStroke;
	}
	bool Initialised() override { return initialised; }
	int LogPixelsY() override { return 72; }
	int PixelDivisions() override { return 1; }
	// Style sizes are set in pixels, so "points" pass straight through.
	int DeviceHeightFont(int points) override { return points; }

	void LineDraw(Point start, Point end, Stroke stroke) override {
		outline({ Point2(start.x, start.y), Point2(end.x, end.y) }, stroke.colour, stroke.width);
	}
	void PolyLine(const Point *pts, size_t npts, Stroke stroke) override {
		Vector<Point2> v;
		for (size_t i = 0; i < npts; i++) {
			v.push_back(Point2(pts[i].x, pts[i].y));
		}
		outline(v, stroke.colour, stroke.width);
	}
	void Polygon(const Point *pts, size_t npts, FillStroke fs) override {
		Vector<Point2> v;
		for (size_t i = 0; i < npts; i++) {
			const Point2 pt(pts[i].x, pts[i].y);
			if (v.is_empty() || !v[v.size() - 1].is_equal_approx(pt)) {
				v.push_back(pt);
			}
		}
		if (v.size() > 1 && v[0].is_equal_approx(v[v.size() - 1])) {
			v.remove_at(v.size() - 1);
		}
		if (v.size() >= 3 && fs.fill.colour.GetAlpha() > 0) {
			Prim p;
			p.kind = Prim::POLYGON;
			p.points = v;
			p.colors.push_back(to_color(fs.fill.colour));
			emit(p);
		}
		if (v.size() >= 2) {
			v.push_back(v[0]);
			outline(v, fs.stroke.colour, fs.stroke.width);
		}
	}
	void RectangleDraw(PRectangle rc, FillStroke fs) override {
		fill(rc, fs.fill.colour);
		RectangleFrame(rc, fs.stroke);
	}
	void RectangleFrame(PRectangle rc, Stroke stroke) override {
		const XYPOSITION w = MAX(1.0, stroke.width);
		fill(PRectangle(rc.left, rc.top, rc.right, rc.top + w), stroke.colour);
		fill(PRectangle(rc.left, rc.bottom - w, rc.right, rc.bottom), stroke.colour);
		fill(PRectangle(rc.left, rc.top + w, rc.left + w, rc.bottom - w), stroke.colour);
		fill(PRectangle(rc.right - w, rc.top + w, rc.right, rc.bottom - w), stroke.colour);
	}
	void FillRectangle(PRectangle rc, Fill f) override { fill(rc, f.colour); }
	void FillRectangleAligned(PRectangle rc, Fill f) override { fill(rc, f.colour); }
	void FillRectangle(PRectangle rc, Surface &surfacePattern) override {
		// Scintilla only uses patterns for a two-colour dither; the first colour will do.
		const SurfaceGodot &pattern = static_cast<SurfaceGodot &>(surfacePattern);
		if (!pattern.record.is_empty()) {
			Prim p;
			p.kind = Prim::RECT;
			p.rect = to_rect(rc);
			p.color = pattern.record[0].color;
			emit(p);
		}
	}
	void RoundedRectangle(PRectangle rc, FillStroke fs) override { RectangleDraw(rc, fs); }
	void AlphaRectangle(PRectangle rc, XYPOSITION, FillStroke fs) override { RectangleDraw(rc, fs); }
	void GradientRectangle(PRectangle rc, const std::vector<ColourStop> &stops, GradientOptions options) override {
		if (stops.empty() || rc.Width() <= 0 || rc.Height() <= 0) {
			return;
		}
		const ::Color a = to_color(stops.front().colour);
		const ::Color b = to_color(stops.back().colour);
		const bool across = options == GradientOptions::leftToRight;
		Prim p;
		p.kind = Prim::POLYGON;
		p.points = { Point2(rc.left, rc.top), Point2(rc.right, rc.top), Point2(rc.right, rc.bottom), Point2(rc.left, rc.bottom) };
		p.colors = { a, across ? b : a, b, across ? a : b };
		emit(p);
	}
	void DrawRGBAImage(PRectangle rc, int width, int height, const unsigned char *pixels) override {
		if (width <= 0 || height <= 0) {
			return;
		}
		Vector<uint8_t> data;
		data.resize(width * height * 4);
		memcpy(data.ptrw(), pixels, data.size());
		Prim p;
		p.kind = Prim::TEXTURE;
		p.rect = to_rect(rc);
		const uint32_t key = hash_murmur3_buffer(pixels, data.size(), width);
		if (painter && painter->images.has(key)) {
			p.texture = painter->images[key];
		} else {
			p.texture = ImageTexture::create_from_image(Image::create_from_data(width, height, false, Image::FORMAT_RGBA8, data));
			if (painter) {
				if (painter->images.size() >= 64) {
					painter->images.clear(); // sizes from old zoom levels
				}
				painter->images.insert(key, p.texture);
			}
		}
		emit(p);
	}
	void Ellipse(PRectangle rc, FillStroke fs) override {
		Prim p;
		p.kind = Prim::CIRCLE;
		p.rect = to_rect(rc);
		p.color = to_color(fs.fill.colour);
		emit(p);
	}
	void Stadium(PRectangle rc, FillStroke fs, Ends) override { RectangleDraw(rc, fs); }
	void Copy(PRectangle rc, Point from, Surface &surfaceSource) override {
		const SurfaceGodot &source = static_cast<SurfaceGodot &>(surfaceSource);
		if (!painter) {
			return;
		}
		painter->push_clip(to_rect(rc));
		for (const Prim &p : source.record) {
			render(p, Vector2(rc.left - from.x, rc.top - from.y));
		}
		painter->pop_clip();
	}

	std::unique_ptr<IScreenLineLayout> Layout(const IScreenLine *) override { return nullptr; }

	void DrawTextNoClip(PRectangle rc, const Font *font_, XYPOSITION ybase, std::string_view s, ColourRGBA fore, ColourRGBA back) override {
		fill(rc, back);
		text(rc, font_, ybase, s, fore);
	}
	void DrawTextClipped(PRectangle rc, const Font *font_, XYPOSITION ybase, std::string_view s, ColourRGBA fore, ColourRGBA back) override {
		SetClip(rc);
		DrawTextNoClip(rc, font_, ybase, s, fore, back);
		PopClip();
	}
	void DrawTextTransparent(PRectangle rc, const Font *font_, XYPOSITION ybase, std::string_view s, ColourRGBA fore) override {
		text(rc, font_, ybase, s, fore);
	}

	void MeasureWidths(const Font *font_, std::string_view s, XYPOSITION *positions) override {
		const FontGodot *f = as_godot(font_);
		if (!f) {
			for (size_t i = 0; i < s.size(); i++) {
				positions[i] = (i + 1) * 8;
			}
			return;
		}
		LocalVector<int> ends;
		const ::String str = decode(s, &ends);
		const int count = ends.size();
		LocalVector<float> advance;
		LocalVector<int> cluster_end;
		advance.resize(count);
		cluster_end.resize(count);
		for (int i = 0; i < count; i++) {
			advance[i] = 0;
			cluster_end[i] = 0;
		}
		const RID shaped = TS->create_shaped_text();
		TS->shaped_text_add_string(shaped, str, f->font->get_rids(), f->size, f->font->get_opentype_features());
		TS->shaped_text_shape(shaped);
		const Glyph *glyphs = TS->shaped_text_get_glyphs(shaped);
		const int glyph_count = TS->shaped_text_get_glyph_count(shaped);
		for (int i = 0; i < glyph_count; i++) {
			const int start = glyphs[i].start;
			if (start >= 0 && start < count) {
				advance[start] += glyphs[i].advance * glyphs[i].repeat;
				cluster_end[start] = MAX(cluster_end[start], (int)glyphs[i].end);
			}
		}
		TS->free_rid(shaped);

		// A ligature spans several characters: share its width between them.
		float x = 0;
		size_t byte = 0;
		for (int i = 0; i < count;) {
			const int end = CLAMP(cluster_end[i], i + 1, count);
			const float each = advance[i] / (end - i);
			for (; i < end; i++) {
				x += each;
				while (byte < (size_t)ends[i]) {
					positions[byte++] = x;
				}
			}
		}
	}
	XYPOSITION WidthText(const Font *font_, std::string_view s) override {
		if (s.empty()) {
			return 0;
		}
		std::vector<XYPOSITION> positions(s.size());
		MeasureWidths(font_, s, positions.data());
		return positions.back();
	}

	// The document is always UTF-8, so the UTF-8 variants are the same.
	void DrawTextNoClipUTF8(PRectangle rc, const Font *font_, XYPOSITION ybase, std::string_view s, ColourRGBA fore, ColourRGBA back) override {
		DrawTextNoClip(rc, font_, ybase, s, fore, back);
	}
	void DrawTextClippedUTF8(PRectangle rc, const Font *font_, XYPOSITION ybase, std::string_view s, ColourRGBA fore, ColourRGBA back) override {
		DrawTextClipped(rc, font_, ybase, s, fore, back);
	}
	void DrawTextTransparentUTF8(PRectangle rc, const Font *font_, XYPOSITION ybase, std::string_view s, ColourRGBA fore) override {
		DrawTextTransparent(rc, font_, ybase, s, fore);
	}
	void MeasureWidthsUTF8(const Font *font_, std::string_view s, XYPOSITION *positions) override {
		MeasureWidths(font_, s, positions);
	}
	XYPOSITION WidthTextUTF8(const Font *font_, std::string_view s) override { return WidthText(font_, s); }

	XYPOSITION Ascent(const Font *font_) override {
		const FontGodot *f = as_godot(font_);
		return f ? Math::ceil(f->font->get_ascent(f->size)) : 12;
	}
	XYPOSITION Descent(const Font *font_) override {
		const FontGodot *f = as_godot(font_);
		return f ? Math::ceil(f->font->get_descent(f->size)) : 4;
	}
	XYPOSITION InternalLeading(const Font *) override { return 0; }
	XYPOSITION Height(const Font *font_) override { return Ascent(font_) + Descent(font_); }
	XYPOSITION AverageCharWidth(const Font *font_) override { return WidthText(font_, "n"); }

	void SetClip(PRectangle rc) override {
		if (painter) {
			painter->push_clip(to_rect(rc));
		}
	}
	void PopClip() override {
		if (painter) {
			painter->pop_clip();
		}
	}
	void FlushCachedState() override {}
	void FlushDrawing() override {}
};

std::unique_ptr<Surface> Surface::Allocate(Scintilla::Technology) {
	return std::make_unique<SurfaceGodot>();
}

// ---- windows ----

// A WindowID is a Control: the view itself, or a popup that is its child.
static Control *as_control(WindowID wid) {
	return static_cast<Control *>(wid);
}

static bool is_view(WindowID wid) {
	return Object::cast_to<ScintillaView>(as_control(wid)) != nullptr;
}

Window::~Window() noexcept {}

void Window::Destroy() noexcept {
	if (wid && !is_view(wid)) {
		as_control(wid)->queue_free();
	}
	wid = nullptr;
}

PRectangle Window::GetPosition() const {
	if (!wid) {
		return PRectangle();
	}
	// Popups are positioned relative to the view, so the view itself is the origin.
	const Point2 p = is_view(wid) ? Point2() : as_control(wid)->get_position();
	const Size2 s = as_control(wid)->get_size();
	return PRectangle(p.x, p.y, p.x + s.x, p.y + s.y);
}

void Window::SetPosition(PRectangle rc) {
	if (wid && !is_view(wid)) {
		as_control(wid)->set_position(Point2(rc.left, rc.top));
		as_control(wid)->set_size(Size2(rc.Width(), rc.Height()));
	}
}

void Window::SetPositionRelative(PRectangle rc, const Window *) {
	SetPosition(rc);
}

PRectangle Window::GetClientPosition() const {
	if (!wid) {
		return PRectangle();
	}
	const Size2 s = as_control(wid)->get_size();
	return PRectangle(0, 0, s.x, s.y);
}

void Window::Show(bool show) {
	if (wid && !is_view(wid)) {
		as_control(wid)->set_visible(show);
	}
}

void Window::InvalidateAll() {
	if (wid) {
		as_control(wid)->queue_redraw();
	}
}

void Window::InvalidateRectangle(PRectangle) {
	InvalidateAll();
}

void Window::SetCursor(Cursor curs) {
	if (!wid || curs == cursorLast) {
		return;
	}
	cursorLast = curs;
	Control::CursorShape shape = Control::CURSOR_ARROW;
	switch (curs) {
		case Cursor::text:
			shape = Control::CURSOR_IBEAM;
			break;
		case Cursor::hand:
			shape = Control::CURSOR_POINTING_HAND;
			break;
		case Cursor::horizontal:
			shape = Control::CURSOR_HSIZE;
			break;
		case Cursor::vertical:
			shape = Control::CURSOR_VSIZE;
			break;
		case Cursor::wait:
			shape = Control::CURSOR_WAIT;
			break;
		default:
			break;
	}
	as_control(wid)->set_default_cursor_shape(shape);
}

PRectangle Window::GetMonitorRect(Point) {
	if (!wid || !as_control(wid)->is_inside_tree()) {
		return PRectangle(0, 0, 4096, 4096);
	}
	// The editor window, in the view's coordinates.
	const Point2 origin = as_control(wid)->get_global_position();
	const Size2 s = as_control(wid)->get_viewport_rect().size;
	return PRectangle(-origin.x, -origin.y, s.x - origin.x, s.y - origin.y);
}

// ---- autocomplete list ----

class ListBoxGodot : public ListBox {
	int visible_rows = 8;
	int average_width = 8;
	int line_height = 16;

	ItemList *list() const { return Object::cast_to<ItemList>(as_control(wid)); }

public:
	void SetFont(const Font *font) override {
		const FontGodot *f = as_godot(font);
		if (list() && f) {
			list()->add_theme_font_override("font", f->font);
			list()->add_theme_font_size_override("font_size", f->size);
		}
	}
	void Create(Window &parent, int, Point, int lineHeight_, bool, Scintilla::Technology) override {
		line_height = lineHeight_;
		ItemList *items = memnew(ItemList);
		items->set_focus_mode(Control::FOCUS_NONE);
		items->set_visible(false);
		items->set_fixed_icon_size(Size2i(lineHeight_, lineHeight_));
		as_control(parent.GetID())->add_child(items, false, Node::INTERNAL_MODE_BACK);
		wid = items;
	}
	void SetAverageCharWidth(int width) override { average_width = width; }
	void SetVisibleRows(int rows) override { visible_rows = rows; }
	int GetVisibleRows() const override { return visible_rows; }
	PRectangle GetDesiredRect() override {
		int longest = 12;
		const int n = list() ? list()->get_item_count() : 0;
		for (int i = 0; i < n; i++) {
			longest = MAX(longest, list()->get_item_text(i).length());
		}
		const int rows = CLAMP(n, 1, visible_rows);
		return PRectangle(0, 0, MIN(longest, 80) * average_width + line_height * 2 + 24, rows * (line_height + 6) + 10);
	}
	int CaretFromEdge() override { return line_height + 8; }
	void Clear() noexcept override {
		if (list()) {
			list()->clear();
		}
	}
	void Append(char *s, int) override {
		if (list()) {
			list()->add_item(::String::utf8(s));
		}
	}
	int Length() override { return list() ? list()->get_item_count() : 0; }
	void Select(int n) override {
		if (!list()) {
			return;
		}
		if (n < 0) {
			list()->deselect_all();
		} else if (n < list()->get_item_count()) {
			list()->select(n);
			list()->ensure_current_is_visible();
		}
	}
	int GetSelection() override {
		if (!list()) {
			return -1;
		}
		const Vector<int> selected = list()->get_selected_items();
		return selected.is_empty() ? -1 : selected[0];
	}
	int Find(const char *) override { return -1; }
	std::string GetValue(int n) override {
		if (!list() || n < 0 || n >= list()->get_item_count()) {
			return std::string();
		}
		return list()->get_item_text(n).utf8().get_data();
	}
	void RegisterImage(int, const char *) override {}
	void RegisterRGBAImage(int, int, int, const unsigned char *) override {}
	void ClearRegisteredImages() override {}
	void SetDelegate(IListBoxDelegate *) override {}
	void SetList(const char *items, char separator, char typesep) override {
		Clear();
		if (!list()) {
			return;
		}
		const ::String all = ::String::utf8(items);
		for (const ::String &item : all.split(::String::chr(separator), false)) {
			const int mark = typesep ? item.rfind_char(typesep) : -1;
			list()->add_item(mark >= 0 ? item.left(mark) : item);
		}
	}
	void SetOptions(ListOptions) override {}
};

ListBox::ListBox() noexcept {}

ListBox::~ListBox() noexcept {}

std::unique_ptr<ListBox> ListBox::Allocate() {
	return std::make_unique<ListBoxGodot>();
}

// ---- menus (the editor shows its own context menu) ----

Menu::Menu() noexcept :
		mid(nullptr) {}

void Menu::CreatePopUp() {}

void Menu::Destroy() noexcept {
	mid = nullptr;
}

void Menu::Show(Point, const Window &) {}

// ---- system ----

namespace Platform {

ColourRGBA Chrome() {
	return ColourRGBA(0x40, 0x44, 0x4c);
}

ColourRGBA ChromeHighlight() {
	return ColourRGBA(0x60, 0x66, 0x70);
}

const char *DefaultFont() {
	return "code";
}

int DefaultFontSize() {
	return 14;
}

unsigned int DoubleClickTime() {
	return 500;
}

void DebugDisplay(const char *s) noexcept {
	print_verbose(::String::utf8(s));
}

void DebugPrintf(const char *, ...) noexcept {}

bool ShowAssertionPopUps(bool) noexcept {
	return false;
}

void Assert(const char *c, const char *file, int line) noexcept {
	ERR_PRINT(vformat("Scintilla assertion failed: %s (%s:%d)", c, file, line));
}

} // namespace Platform

} // namespace Scintilla::Internal
