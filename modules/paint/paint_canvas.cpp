#include "paint_canvas.h"

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/io/resource_loader.h"
#include "core/os/keyboard.h"
#include "editor/themes/editor_scale.h"

void PaintCanvas::_bind_methods() {
	ADD_SIGNAL(MethodInfo("picture_edited"));
	ADD_SIGNAL(MethodInfo("color_picked"));
	ADD_SIGNAL(MethodInfo("view_changed"));
	ADD_SIGNAL(MethodInfo("tool_requested", PropertyInfo(Variant::INT, "tool")));
	ADD_SIGNAL(MethodInfo("size_requested", PropertyInfo(Variant::INT, "change")));
	ADD_SIGNAL(MethodInfo("command_requested", PropertyInfo(Variant::INT, "command")));
	ADD_SIGNAL(MethodInfo("file_dropped", PropertyInfo(Variant::STRING, "path")));
}

PaintCanvas::PaintCanvas() {
	set_focus_mode(FOCUS_ALL);
	set_clip_contents(true);
	set_texture_filter(TEXTURE_FILTER_NEAREST);
	set_texture_repeat(TEXTURE_REPEAT_ENABLED);
	set_h_size_flags(SIZE_EXPAND_FILL);
	set_v_size_flags(SIZE_EXPAND_FILL);
}

// ---- showing the picture ----

void PaintCanvas::_reset_tiles() {
	columns = (document->size.x + TILE - 1) / TILE;
	rows = (document->size.y + TILE - 1) / TILE;
	tiles.clear();
	tiles.resize(columns * rows);
	stale.resize(columns * rows);
	for (bool &tile : stale) {
		tile = true;
	}
}

void PaintCanvas::_refresh_tiles() {
	for (int i = 0; i < columns * rows; i++) {
		if (!stale[i]) {
			continue;
		}
		const Rect2i rect = Rect2i(i % columns * TILE, i / columns * TILE, TILE, TILE).intersection(document->bounds());
		const Ref<Image> image = PaintDocument::blank(rect.size);
		document->composite(rect, image.ptr());
		if (tiles[i].is_null()) {
			tiles[i] = ImageTexture::create_from_image(image);
		} else {
			tiles[i]->update(image);
		}
		stale[i] = false;
	}
}

void PaintCanvas::invalidate(const Rect2i &p_rect) {
	const Rect2i rect = p_rect.intersection(document->bounds());
	if (rect.size.x <= 0 || rect.size.y <= 0 || columns == 0) {
		return;
	}
	for (int y = rect.position.y / TILE; y <= (rect.get_end().y - 1) / TILE; y++) {
		for (int x = rect.position.x / TILE; x <= (rect.get_end().x - 1) / TILE; x++) {
			stale[y * columns + x] = true;
		}
	}
	queue_redraw();
}

void PaintCanvas::picture_changed(bool p_refit) {
	_reset_tiles();
	selection = selection.intersection(document->bounds());
	has_last_end = false;
	if (p_refit) {
		selection = Rect2i();
		fit_wanted = true;
	}
	queue_redraw();
}

void PaintCanvas::fit() {
	if (!document || get_size().x < 16 || get_size().y < 16) {
		fit_wanted = true;
		return;
	}
	const Size2 space = get_size() - Size2(32, 32) * EDSCALE;
	zoom = MIN(space.x / document->size.x, space.y / document->size.y);
	// Small pictures look best with every pixel the same size.
	if (zoom > 1.0f) {
		zoom = Math::floor(zoom);
	}
	zoom = CLAMP(zoom, 0.02f, 64.0f);
	pan = ((get_size() - Size2(document->size) * zoom) / 2).floor();
	fit_wanted = false;
	queue_redraw();
	emit_signal(SNAME("view_changed"));
}

void PaintCanvas::zoom_by(float p_factor, const Point2 &p_around) {
	const Point2 anchor = _to_image(p_around);
	zoom = CLAMP(zoom * p_factor, 0.02f, 128.0f);
	pan = p_around - anchor * zoom;
	queue_redraw();
	emit_signal(SNAME("view_changed"));
}

void PaintCanvas::zoom_to(float p_zoom) {
	zoom_by(p_zoom / zoom, get_size() / 2);
}

void PaintCanvas::_draw_canvas() {
	draw_rect(Rect2(Point2(), get_size()), Color(0.08, 0.09, 0.12));
	if (!document || document->layers.is_empty()) {
		return;
	}
	if (columns != (document->size.x + TILE - 1) / TILE || rows != (document->size.y + TILE - 1) / TILE) {
		_reset_tiles();
	}
	_refresh_tiles();

	const Size2 shown = Size2(document->size) * zoom;
	const int around = settings.seamless ? 1 : 0;
	const Rect2 area(pan - shown * around, shown * (around * 2 + 1));

	// The checkerboard that shows through transparent pixels.
	if (checker.is_null()) {
		Ref<Image> image = Image::create_empty(16, 16, false, Image::FORMAT_RGBA8);
		image->fill(Color(0.32, 0.32, 0.34));
		image->fill_rect(Rect2i(0, 0, 8, 8), Color(0.42, 0.42, 0.44));
		image->fill_rect(Rect2i(8, 8, 8, 8), Color(0.42, 0.42, 0.44));
		checker = ImageTexture::create_from_image(image);
	}
	draw_texture_rect(checker, area, true);

	for (int ty = -around; ty <= around; ty++) {
		for (int tx = -around; tx <= around; tx++) {
			const Point2 origin = pan + shown * Vector2(tx, ty);
			for (int i = 0; i < columns * rows; i++) {
				const Point2 at = origin + Point2(i % columns * TILE, i / columns * TILE) * zoom;
				draw_texture_rect(tiles[i], Rect2(at, tiles[i]->get_size() * zoom), false);
			}
		}
	}

	// Grid lines, only where they are on screen.
	const auto grid = [&](const Size2i &p_step, const Color &p_color) {
		const Point2i first = Point2i((_to_image(Point2()) / Vector2(p_step)).floor()).maxi(0);
		const Point2i limit = Point2i((_to_image(get_size()) / Vector2(p_step)).ceil());
		for (int x = first.x; x <= MIN(limit.x, document->size.x / p_step.x); x++) {
			const float at = Math::floor(_to_screen(Point2(x * p_step.x, 0)).x) + 0.5f;
			draw_line(Point2(at, pan.y), Point2(at, pan.y + shown.y), p_color);
		}
		for (int y = first.y; y <= MIN(limit.y, document->size.y / p_step.y); y++) {
			const float at = Math::floor(_to_screen(Point2(0, y * p_step.y)).y) + 0.5f;
			draw_line(Point2(pan.x, at), Point2(pan.x + shown.x, at), p_color);
		}
	};
	if (settings.pixel_grid && zoom >= 8.0f) {
		grid(Size2i(1, 1), Color(0.5, 0.5, 0.5, 0.35));
	}
	if (settings.cell.x > 0 && settings.cell.y > 0) {
		grid(settings.cell, Color(0.2, 0.8, 1.0, 0.8));
	}
	if (settings.seamless) {
		draw_rect(Rect2(pan, shown), Color(1, 1, 1, 0.5), false);
	}
	if (settings.mirror_x) {
		const float at = pan.x + shown.x / 2;
		draw_line(Point2(at, pan.y), Point2(at, pan.y + shown.y), Color(1, 0.4, 0.8, 0.7));
	}
	if (settings.mirror_y) {
		const float at = pan.y + shown.y / 2;
		draw_line(Point2(pan.x, at), Point2(pan.x + shown.x, at), Color(1, 0.4, 0.8, 0.7));
	}

	if (has_selection()) {
		const Rect2 rect(_to_screen(selection.position), Size2(selection.size) * zoom);
		draw_rect(rect, Color(0, 0, 0), false, 1.0);
		const Point2 corners[4] = { rect.position, Point2(rect.get_end().x, rect.position.y), rect.get_end(), Point2(rect.position.x, rect.get_end().y) };
		for (int i = 0; i < 4; i++) {
			draw_dashed_line(corners[i], corners[(i + 1) % 4], Color(1, 1, 1), 1.0, 4.0 * EDSCALE);
		}
	}

	// The outline of what a click would draw.
	if (hovering && !panning && settings.tool != PAINT_SELECT && settings.tool != PAINT_MOVE && settings.tool != PAINT_PICKER) {
		const Vector2 at = _to_image(hover);
		if (settings.tool == PAINT_FILL || settings.size <= 1) {
			draw_rect(Rect2(_to_screen(at.floor()), Size2(zoom, zoom)), Color(1, 1, 1, 0.8), false);
		} else {
			draw_arc(hover, settings.size * 0.5f * zoom, 0, Math::TAU, 48, Color(1, 1, 1, 0.8), 1.0);
			draw_arc(hover, settings.size * 0.5f * zoom + 1, 0, Math::TAU, 48, Color(0, 0, 0, 0.8), 1.0);
		}
	}
}

void PaintCanvas::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_DRAW: {
			if (fit_wanted) {
				fit();
			}
			_draw_canvas();
		} break;
		case NOTIFICATION_MOUSE_EXIT: {
			hovering = false;
			queue_redraw();
		} break;
		case NOTIFICATION_FOCUS_EXIT:
		case NOTIFICATION_VISIBILITY_CHANGED: {
			// A release that happens elsewhere never arrives.
			if (drawing) {
				_finish();
			}
			panning = false;
		} break;
	}
}

// ---- drawing ----

void PaintCanvas::_start_mask() {
	mask.resize(document->size.x * document->size.y);
	memset(mask.ptr(), 0, mask.size());
	touched.resize(columns * rows);
	shaped.resize(columns * rows);
	for (int i = 0; i < columns * rows; i++) {
		touched[i] = false;
		shaped[i] = false;
	}
	stroke_bounds = Rect2i();
}

void PaintCanvas::_put(int p_x, int p_y, uint8_t p_coverage) {
	const int width = document->size.x;
	const int height = document->size.y;
	for (int copy = 0; copy < 4; copy++) {
		if (((copy & 1) && !settings.mirror_x) || ((copy & 2) && !settings.mirror_y)) {
			continue;
		}
		int x = (copy & 1) ? width - 1 - p_x : p_x;
		int y = (copy & 2) ? height - 1 - p_y : p_y;
		if (settings.seamless) {
			x = Math::posmod(x, width);
			y = Math::posmod(y, height);
		} else if (x < 0 || y < 0 || x >= width || y >= height) {
			continue;
		}
		if (has_selection() && !selection.has_point(Point2i(x, y))) {
			continue;
		}
		uint8_t &value = mask[y * width + x];
		if (p_coverage > value) {
			value = p_coverage;
			touched[y / TILE * columns + x / TILE] = true;
		}
	}
}

void PaintCanvas::_stamp(const Vector2 &p_at) {
	const bool hard = drawing_tool != PAINT_BRUSH && drawing_tool != PAINT_ERASER;
	const bool soft_eraser = drawing_tool == PAINT_ERASER && settings.hardness < 0.999f;
	const float radius = MAX(settings.size, 1) * 0.5f;
	Vector2 centre = p_at;
	if (hard || (drawing_tool == PAINT_ERASER && !soft_eraser)) {
		// Whole pixels: odd sizes centre on a pixel, even ones between four.
		centre = (settings.size & 1) ? p_at.floor() + Vector2(0.5, 0.5) : p_at.round();
	}
	const float inner = radius * settings.hardness;
	for (int y = Math::floor(centre.y - radius); y <= Math::ceil(centre.y + radius); y++) {
		for (int x = Math::floor(centre.x - radius); x <= Math::ceil(centre.x + radius); x++) {
			const float distance = Vector2(x + 0.5f, y + 0.5f).distance_to(centre);
			float coverage = 0.0f;
			if (hard || (drawing_tool == PAINT_ERASER && !soft_eraser)) {
				coverage = distance <= radius ? 1.0f : 0.0f;
			} else {
				coverage = CLAMP(radius - distance + 0.5f, 0.0f, 1.0f);
				if (settings.hardness < 0.999f) {
					coverage = MIN(coverage, CLAMP((radius - distance) / MAX(radius - inner, 0.001f), 0.0f, 1.0f));
				}
			}
			if (coverage > 0.0f) {
				_put(x, y, Math::round(coverage * 255.0f));
			}
		}
	}
}

void PaintCanvas::_stroke_line(const Vector2 &p_from, const Vector2 &p_to) {
	const bool hard = drawing_tool != PAINT_BRUSH && drawing_tool != PAINT_ERASER;
	const float spacing = hard ? 0.5f : MAX(0.5f, settings.size * 0.1f);
	const int steps = MAX(1, (int)Math::ceil(p_from.distance_to(p_to) / spacing));
	for (int i = 0; i <= steps; i++) {
		_stamp(p_from.lerp(p_to, float(i) / steps));
	}
}

void PaintCanvas::_shape(const Vector2 &p_from, const Vector2 &p_to) {
	const Vector2 low = p_from.min(p_to);
	const Vector2 high = p_from.max(p_to);
	if (drawing_tool == PAINT_LINE) {
		_stroke_line(p_from, p_to);
		return;
	}
	if (drawing_tool == PAINT_RECTANGLE) {
		if (settings.filled) {
			for (int y = Math::floor(low.y); y <= Math::floor(high.y); y++) {
				for (int x = Math::floor(low.x); x <= Math::floor(high.x); x++) {
					_put(x, y, 255);
				}
			}
		} else {
			_stroke_line(Vector2(low.x, low.y), Vector2(high.x, low.y));
			_stroke_line(Vector2(high.x, low.y), Vector2(high.x, high.y));
			_stroke_line(Vector2(high.x, high.y), Vector2(low.x, high.y));
			_stroke_line(Vector2(low.x, high.y), Vector2(low.x, low.y));
		}
		return;
	}
	// The ellipse that fits the dragged pixels.
	const Vector2 first = low.floor();
	const Vector2 end = high.floor() + Vector2(1, 1);
	const Vector2 centre = (first + end) / 2;
	const Vector2 radius = (end - first) / 2;
	if (settings.filled) {
		for (int y = first.y; y < end.y; y++) {
			for (int x = first.x; x < end.x; x++) {
				const Vector2 offset = (Vector2(x + 0.5f, y + 0.5f) - centre) / radius;
				if (offset.length_squared() <= 1.0f) {
					_put(x, y, 255);
				}
			}
		}
		return;
	}
	const Vector2 outline = (radius - Vector2(0.5, 0.5)).max(Vector2());
	const int steps = MAX(8, (int)Math::ceil(Math::TAU * MAX(outline.x, outline.y) * 2));
	for (int i = 0; i < steps; i++) {
		const float angle = Math::TAU * i / steps;
		_stamp(centre + Vector2(Math::cos(angle), Math::sin(angle)) * outline);
	}
}

void PaintCanvas::_flood(const Point2i &p_seed) {
	const int width = document->size.x;
	const int height = document->size.y;
	const Rect2i limit = target_rect();
	if (!limit.has_point(p_seed)) {
		return;
	}
	const uint8_t *pixels = document->get_snapshot()->ptr();
	const uint8_t *seed = pixels + (p_seed.y * width + p_seed.x) * 4;
	const auto matches = [&](int p_x, int p_y) {
		const uint8_t *pixel = pixels + (p_y * width + p_x) * 4;
		if (seed[3] == 0 && pixel[3] == 0) {
			return true;
		}
		for (int c = 0; c < 4; c++) {
			if (Math::abs(int(pixel[c]) - int(seed[c])) > settings.tolerance) {
				return false;
			}
		}
		return true;
	};

	if (!settings.contiguous) {
		for (int y = limit.position.y; y < limit.get_end().y; y++) {
			for (int x = limit.position.x; x < limit.get_end().x; x++) {
				if (matches(x, y)) {
					_put(x, y, 255);
				}
			}
		}
		return;
	}

	LocalVector<bool> seen;
	seen.resize(width * height);
	memset(seen.ptr(), 0, seen.size() * sizeof(bool));
	LocalVector<Point2i> waiting;
	waiting.push_back(p_seed);
	seen[p_seed.y * width + p_seed.x] = true;
	const Point2i steps[4] = { Point2i(1, 0), Point2i(-1, 0), Point2i(0, 1), Point2i(0, -1) };
	while (!waiting.is_empty()) {
		const Point2i at = waiting[waiting.size() - 1];
		waiting.remove_at(waiting.size() - 1);
		_put(at.x, at.y, 255);
		for (const Point2i &step : steps) {
			Point2i next = at + step;
			if (settings.seamless && !has_selection()) {
				next = Point2i(Math::posmod(next.x, width), Math::posmod(next.y, height));
			}
			if (limit.has_point(next) && !seen[next.y * width + next.x] && matches(next.x, next.y)) {
				seen[next.y * width + next.x] = true;
				waiting.push_back(next);
			}
		}
	}
}

// Puts the stroke so far onto the layer, working from how the layer was before.
void PaintCanvas::_apply() {
	const Ref<Image> layer = document->layer_image();
	const uint8_t *before = document->get_snapshot()->ptr();
	uint8_t *pixels = layer->ptrw();
	const bool erase = drawing_tool == PAINT_ERASER;
	const float strength = erase ? settings.opacity : settings.opacity * drawing_color.a;
	const float colour[3] = { drawing_color.r * 255.0f, drawing_color.g * 255.0f, drawing_color.b * 255.0f };

	for (int i = 0; i < columns * rows; i++) {
		if (!touched[i]) {
			continue;
		}
		touched[i] = false;
		shaped[i] = true;
		const Rect2i rect = Rect2i(i % columns * TILE, i / columns * TILE, TILE, TILE).intersection(document->bounds());
		for (int y = rect.position.y; y < rect.get_end().y; y++) {
			for (int x = rect.position.x; x < rect.get_end().x; x++) {
				const int index = y * document->size.x + x;
				if (mask[index] == 0) {
					continue;
				}
				const float amount = mask[index] / 255.0f * strength;
				const uint8_t *under = before + index * 4;
				uint8_t *out = pixels + index * 4;
				if (erase) {
					out[0] = under[0];
					out[1] = under[1];
					out[2] = under[2];
					out[3] = Math::round(under[3] * (1.0f - amount));
					continue;
				}
				const float under_alpha = under[3] / 255.0f;
				const float alpha = amount + under_alpha * (1.0f - amount);
				if (alpha <= 0.0f) {
					continue;
				}
				for (int c = 0; c < 3; c++) {
					out[c] = CLAMP(Math::round((amount * colour[c] + under_alpha * (1.0f - amount) * under[c]) / alpha), 0.0f, 255.0f);
				}
				out[3] = Math::round(alpha * 255.0f);
			}
		}
		stroke_bounds = stroke_bounds.has_area() ? stroke_bounds.merge(rect) : rect;
		invalidate(rect);
	}
}

void PaintCanvas::_pick(const Point2 &p_at, bool p_secondary) {
	const Point2i at = Point2i(p_at.floor());
	if (!document->bounds().has_point(at)) {
		return;
	}
	const Ref<Image> pixel = PaintDocument::blank(Size2i(1, 1));
	document->composite(Rect2i(at, Size2i(1, 1)), pixel.ptr());
	(p_secondary ? settings.background : settings.foreground) = pixel->get_pixel(0, 0);
	emit_signal(SNAME("color_picked"));
}

void PaintCanvas::_move_to(const Point2i &p_offset) {
	const Ref<Image> layer = document->layer_image();
	const Rect2i old_rect(lift_rect.position + move_offset, lift_rect.size);
	move_offset = p_offset;
	const Rect2i new_rect(lift_rect.position + move_offset, lift_rect.size);
	layer->copy_internals_from(lifted_from);
	layer->blend_rect(lifted, Rect2i(Point2i(), lift_rect.size), new_rect.position);
	invalidate(old_rect.merge(new_rect));
	stroke_bounds = stroke_bounds.merge(new_rect);
}

void PaintCanvas::_begin(const Point2 &p_at, bool p_secondary, bool p_shift) {
	if (!document->has_layer()) {
		return;
	}
	drawing_tool = settings.tool;
	drawing_color = p_secondary ? settings.background : settings.foreground;
	start = last = p_at;

	if (drawing_tool == PAINT_PICKER) {
		drawing = true;
		_pick(p_at, p_secondary);
		return;
	}
	if (drawing_tool == PAINT_SELECT) {
		drawing = true;
		selection = Rect2i();
		queue_redraw();
		return;
	}
	// The rest change pixels, which a hidden layer should not do unseen.
	if (!document->layers[document->active].visible) {
		return;
	}
	document->begin_pixels();
	drawing = true;

	if (drawing_tool == PAINT_MOVE) {
		lift_rect = has_selection() ? selection : document->bounds();
		lifted = document->layer_image()->get_region(lift_rect);
		lifted_from = PaintDocument::copy_of(document->get_snapshot());
		lifted_from->fill_rect(lift_rect, Color(0, 0, 0, 0));
		move_offset = Point2i();
		stroke_bounds = lift_rect;
		return;
	}

	_start_mask();
	if (drawing_tool == PAINT_FILL) {
		_flood(Point2i(p_at.floor()));
		_apply();
		_finish();
		return;
	}
	if (drawing_tool == PAINT_LINE || drawing_tool == PAINT_RECTANGLE || drawing_tool == PAINT_ELLIPSE) {
		_shape(start, start);
	} else if (p_shift && has_last_end) {
		_stroke_line(last_end, p_at);
	} else {
		_stamp(p_at);
	}
	_apply();
}

void PaintCanvas::_drag(const Point2 &p_at, bool p_shift) {
	if (drawing_tool == PAINT_PICKER) {
		_pick(p_at, drawing_color == settings.background);
		return;
	}
	Vector2 to = p_at;
	if (p_shift && (drawing_tool == PAINT_RECTANGLE || drawing_tool == PAINT_ELLIPSE || drawing_tool == PAINT_SELECT)) {
		const Vector2 span = to - start;
		const float side = MAX(Math::abs(span.x), Math::abs(span.y));
		to = start + Vector2(span.x < 0 ? -side : side, span.y < 0 ? -side : side);
	} else if (p_shift && drawing_tool == PAINT_LINE) {
		const float angle = Math::snapped((to - start).angle(), Math::PI / 4);
		to = start + Vector2::from_angle(angle) * (to - start).length();
	}

	if (drawing_tool == PAINT_SELECT) {
		const Point2i a = Point2i(start.floor());
		const Point2i b = Point2i(to.floor());
		selection = Rect2i(a.min(b), (a - b).abs() + Size2i(1, 1)).intersection(document->bounds());
		// A click without a drag clears the selection.
		if (a == b) {
			selection = Rect2i();
		}
		queue_redraw();
	} else if (drawing_tool == PAINT_MOVE) {
		_move_to(Point2i((to - start).round()));
	} else if (drawing_tool == PAINT_LINE || drawing_tool == PAINT_RECTANGLE || drawing_tool == PAINT_ELLIPSE) {
		// Take the previous preview away, then draw the new one.
		const Ref<Image> layer = document->layer_image();
		for (int i = 0; i < columns * rows; i++) {
			if (!shaped[i]) {
				continue;
			}
			shaped[i] = false;
			const Rect2i rect = Rect2i(i % columns * TILE, i / columns * TILE, TILE, TILE).intersection(document->bounds());
			layer->blit_rect(document->get_snapshot(), rect, rect.position);
			for (int y = rect.position.y; y < rect.get_end().y; y++) {
				memset(mask.ptr() + y * document->size.x + rect.position.x, 0, rect.size.x);
			}
			invalidate(rect);
		}
		_shape(start, to);
		_apply();
	} else {
		_stroke_line(last, to);
		_apply();
	}
	last = to;
}

void PaintCanvas::_finish() {
	if (!drawing) {
		return;
	}
	drawing = false;
	if (drawing_tool == PAINT_PICKER || drawing_tool == PAINT_SELECT) {
		queue_redraw();
		return;
	}
	if (drawing_tool == PAINT_MOVE) {
		if (has_selection()) {
			selection = Rect2i(selection.position + move_offset, selection.size).intersection(document->bounds());
		}
		lifted.unref();
		lifted_from.unref();
	} else {
		last_end = last;
		has_last_end = true;
	}
	document->end_pixels(stroke_bounds);
	queue_redraw();
	emit_signal(SNAME("picture_edited"));
}

// ---- selection and clipboard ----

Rect2i PaintCanvas::target_rect() const {
	return has_selection() ? selection : document->bounds();
}

void PaintCanvas::set_selection(const Rect2i &p_rect) {
	selection = p_rect.intersection(document->bounds());
	queue_redraw();
}

void PaintCanvas::copy() {
	if (document->has_layer()) {
		clipboard = document->layer_image()->get_region(target_rect());
		clipboard_position = target_rect().position;
	}
}

bool PaintCanvas::delete_selected() {
	if (!document->has_layer() || drawing) {
		return false;
	}
	const Rect2i rect = target_rect();
	document->begin_pixels();
	document->layer_image()->fill_rect(rect, Color(0, 0, 0, 0));
	document->end_pixels(rect);
	invalidate(rect);
	emit_signal(SNAME("picture_edited"));
	return true;
}

// ---- input ----

void PaintCanvas::_key(const Ref<InputEventKey> &p_key) {
	const Key code = p_key->get_keycode();
	const bool command = p_key->is_command_or_control_pressed();
	const bool shift = p_key->is_shift_pressed();
	int tool = -1;

	if (command) {
		if (code == Key::Z) {
			_command(shift ? PAINT_REDO : PAINT_UNDO);
		} else if (code == Key::Y) {
			_command(PAINT_REDO);
		} else if (code == Key::S && !shift) {
			_command(PAINT_SAVE);
		} else if (code == Key::C) {
			_command(PAINT_COPY);
		} else if (code == Key::X) {
			_command(PAINT_CUT);
		} else if (code == Key::V) {
			_command(PAINT_PASTE);
		} else if (code == Key::A) {
			_command(shift ? PAINT_DESELECT : PAINT_SELECT_ALL);
		} else {
			return; // The editor's own shortcuts stay as they are.
		}
		accept_event();
		return;
	}
	if (p_key->is_alt_pressed()) {
		return;
	}

	switch (code) {
		case Key::P:
			tool = PAINT_PENCIL;
			break;
		case Key::B:
			tool = PAINT_BRUSH;
			break;
		case Key::E:
			tool = PAINT_ERASER;
			break;
		case Key::G:
			tool = PAINT_FILL;
			break;
		case Key::I:
			tool = PAINT_PICKER;
			break;
		case Key::L:
			tool = PAINT_LINE;
			break;
		case Key::R:
			tool = PAINT_RECTANGLE;
			break;
		case Key::O:
			tool = PAINT_ELLIPSE;
			break;
		case Key::M:
			tool = PAINT_SELECT;
			break;
		case Key::V:
			tool = PAINT_MOVE;
			break;
		case Key::X:
			_command(PAINT_SWAP_COLORS);
			break;
		case Key::BRACKETLEFT:
			emit_signal(SNAME("size_requested"), -1);
			break;
		case Key::BRACKETRIGHT:
			emit_signal(SNAME("size_requested"), 1);
			break;
		case Key::KEY_DELETE:
		case Key::BACKSPACE:
			_command(PAINT_DELETE);
			break;
		case Key::ESCAPE:
			_command(PAINT_DESELECT);
			break;
		case Key::HOME:
			fit();
			break;
		default:
			return;
	}
	if (tool >= 0) {
		emit_signal(SNAME("tool_requested"), tool);
	}
	accept_event();
}

void PaintCanvas::gui_input(const Ref<InputEvent> &p_event) {
	if (!document || document->layers.is_empty()) {
		return;
	}

	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		const MouseButton index = button->get_button_index();
		if (button->is_pressed()) {
			grab_focus();
			if (index == MouseButton::WHEEL_UP) {
				zoom_by(1.25, button->get_position());
			} else if (index == MouseButton::WHEEL_DOWN) {
				zoom_by(0.8, button->get_position());
			} else if (index == MouseButton::MIDDLE || (index == MouseButton::LEFT && Input::get_singleton()->is_key_pressed(Key::SPACE))) {
				panning = true;
			} else if ((index == MouseButton::LEFT || index == MouseButton::RIGHT) && !drawing) {
				_begin(_to_image(button->get_position()), index == MouseButton::RIGHT, button->is_shift_pressed());
			}
		} else if (index == MouseButton::MIDDLE) {
			panning = false;
		} else if (index == MouseButton::LEFT || index == MouseButton::RIGHT) {
			panning = false;
			_finish();
		}
		accept_event();
		return;
	}

	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		hover = motion->get_position();
		hovering = true;
		if (panning) {
			pan += motion->get_relative();
		} else if (drawing) {
			_drag(_to_image(motion->get_position()), motion->is_shift_pressed());
		}
		queue_redraw();
		accept_event();
		return;
	}

	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && !drawing) {
		_key(key);
	}
}

bool PaintCanvas::can_drop_data(const Point2 &p_point, const Variant &p_data) const {
	const Dictionary data = p_data;
	if (String(data.get("type", "")) != "files") {
		return false;
	}
	const PackedStringArray files = data.get("files", PackedStringArray());
	if (files.size() != 1) {
		return false;
	}
	const String extension = files[0].get_extension().to_lower();
	return extension == "png" || extension == "jpg" || extension == "jpeg" || extension == "webp" || extension == "bmp" || extension == "tga" || extension == "svg" || extension == "ora" || (PaintDocument::is_resource_path(files[0]) && PaintDocument::is_artwork_class(ResourceLoader::get_resource_type(files[0])));
}

void PaintCanvas::drop_data(const Point2 &p_point, const Variant &p_data) {
	const Dictionary data = p_data;
	const PackedStringArray files = data.get("files", PackedStringArray());
	if (files.size() == 1) {
		emit_signal(SNAME("file_dropped"), files[0]);
	}
}

// ---- animation preview ----

PaintPreview::PaintPreview() {
	set_custom_minimum_size(Size2(128, 128) * EDSCALE);
	set_texture_filter(TEXTURE_FILTER_NEAREST);
	set_process(true);
}

int PaintPreview::_frame_count() const {
	const Size2i cell = settings->cell;
	if (cell.x <= 0 || cell.y <= 0) {
		return 1;
	}
	return MAX(1, document->size.x / cell.x) * MAX(1, document->size.y / cell.y);
}

Rect2i PaintPreview::_frame_rect(int p_frame) const {
	const Size2i cell = settings->cell;
	if (cell.x <= 0 || cell.y <= 0) {
		return document->bounds();
	}
	const int across = MAX(1, document->size.x / cell.x);
	return Rect2i(Point2i(p_frame % across, p_frame / across) * cell, cell).intersection(document->bounds());
}

void PaintPreview::_notification(int p_what) {
	if (!document || document->layers.is_empty()) {
		return;
	}
	switch (p_what) {
		case NOTIFICATION_PROCESS: {
			if (!is_visible_in_tree()) {
				break;
			}
			elapsed += get_process_delta_time();
			if (elapsed >= 1.0 / MAX(frames_per_second, 0.1f)) {
				elapsed = 0.0;
				const int count = _frame_count();
				// Empty cells at the end of a sheet are not part of the animation.
				for (int i = 0; i < count; i++) {
					frame = (frame + 1) % count;
					const Rect2i rect = _frame_rect(frame);
					const Ref<Image> image = PaintDocument::blank(rect.size);
					document->composite(rect, image.ptr());
					if (count == 1 || !image->is_invisible()) {
						break;
					}
				}
				queue_redraw();
			}
		} break;
		case NOTIFICATION_DRAW: {
			frame %= _frame_count();
			const Rect2i rect = _frame_rect(frame);
			if (rect.size.x <= 0 || rect.size.y <= 0) {
				break;
			}
			const Ref<Image> image = PaintDocument::blank(rect.size);
			document->composite(rect, image.ptr());
			texture = ImageTexture::create_from_image(image);
			const float scale = MIN(get_size().x / rect.size.x, get_size().y / rect.size.y);
			const Size2 shown = Size2(rect.size) * (scale > 1 ? Math::floor(scale) : scale);
			draw_rect(Rect2(Point2(), get_size()), Color(0.3, 0.3, 0.32));
			draw_texture_rect(texture, Rect2(((get_size() - shown) / 2).floor(), shown), false);
		} break;
	}
}
