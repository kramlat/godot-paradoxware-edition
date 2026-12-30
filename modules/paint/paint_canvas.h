// The drawing surface: shows the picture and turns the mouse into changes to it.
#pragma once

#include "paint_document.h"

#include "scene/gui/control.h"
#include "scene/resources/image_texture.h"

enum PaintTool {
	PAINT_PENCIL,
	PAINT_BRUSH,
	PAINT_ERASER,
	PAINT_FILL,
	PAINT_PICKER,
	PAINT_LINE,
	PAINT_RECTANGLE,
	PAINT_ELLIPSE,
	PAINT_SELECT,
	PAINT_MOVE,
	PAINT_TOOL_MAX,
};

// Keys the canvas passes on to the editor.
enum PaintCommand {
	PAINT_UNDO,
	PAINT_REDO,
	PAINT_SAVE,
	PAINT_COPY,
	PAINT_CUT,
	PAINT_PASTE,
	PAINT_DELETE,
	PAINT_SELECT_ALL,
	PAINT_DESELECT,
	PAINT_SWAP_COLORS,
};

struct PaintSettings {
	PaintTool tool = PAINT_PENCIL;
	Color foreground = Color(0, 0, 0);
	Color background = Color(1, 1, 1);
	int size = 1;
	float opacity = 1.0;
	float hardness = 0.7;
	int tolerance = 0;
	bool filled = false;
	bool contiguous = true;
	bool mirror_x = false;
	bool mirror_y = false;
	bool seamless = false; // Strokes wrap around the edges; the picture repeats.
	bool pixel_grid = true;
	Size2i cell; // Sprite sheet cells; zero for none.
};

class PaintCanvas : public Control {
	GDCLASS(PaintCanvas, Control);

	static const int TILE = 256;

	static inline Ref<Image> clipboard;
	static inline Point2i clipboard_position;

	PaintDocument *document = nullptr;

	// The picture is shown in tiles, so that a stroke redraws only what it touches.
	LocalVector<Ref<ImageTexture>> tiles;
	LocalVector<bool> stale;
	int columns = 0;
	int rows = 0;
	Ref<ImageTexture> checker;

	float zoom = 1.0;
	Vector2 pan;
	bool fit_wanted = true;
	bool panning = false;
	Point2 hover;
	bool hovering = false;

	// The stroke or drag in progress.
	bool drawing = false;
	PaintTool drawing_tool = PAINT_PENCIL;
	Color drawing_color;
	Vector2 start;
	Vector2 last;
	Vector2 last_end; // Where the last stroke ended, for Shift+click lines.
	bool has_last_end = false;
	LocalVector<uint8_t> mask; // How much of the stroke each pixel has had.
	LocalVector<bool> touched; // Tiles the mask changed in since they were applied.
	LocalVector<bool> shaped; // Tiles the shape preview changed.
	Rect2i stroke_bounds;

	// Moving: what was lifted and what is left behind.
	Ref<Image> lifted;
	Ref<Image> lifted_from;
	Rect2i lift_rect;
	Point2i move_offset;

	Rect2i selection;

	Point2 _to_image(const Point2 &p_screen) const { return (p_screen - pan) / zoom; }
	Point2 _to_screen(const Point2 &p_image) const { return p_image * zoom + pan; }

	void _reset_tiles();
	void _refresh_tiles();
	void _draw_canvas();

	void _begin(const Point2 &p_at, bool p_secondary, bool p_shift);
	void _drag(const Point2 &p_at, bool p_shift);
	void _finish();

	void _put(int p_x, int p_y, uint8_t p_coverage);
	void _stamp(const Vector2 &p_at);
	void _stroke_line(const Vector2 &p_from, const Vector2 &p_to);
	void _shape(const Vector2 &p_from, const Vector2 &p_to);
	void _flood(const Point2i &p_seed);
	void _apply();
	void _start_mask();
	void _pick(const Point2 &p_at, bool p_secondary);
	void _move_to(const Point2i &p_offset);
	void _key(const Ref<InputEventKey> &p_key);
	void _command(PaintCommand p_command) { emit_signal(SNAME("command_requested"), int(p_command)); }

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	PaintSettings settings;

	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual bool can_drop_data(const Point2 &p_point, const Variant &p_data) const override;
	virtual void drop_data(const Point2 &p_point, const Variant &p_data) override;

	void set_document(PaintDocument *p_document) { document = p_document; }
	// After the picture was replaced or its layers changed.
	void picture_changed(bool p_refit = false);
	void invalidate(const Rect2i &p_rect);

	float get_zoom() const { return zoom; }
	void zoom_by(float p_factor, const Point2 &p_around);
	void zoom_to(float p_zoom);
	void fit();

	bool has_selection() const { return selection.size.x > 0 && selection.size.y > 0; }
	Rect2i get_selection() const { return selection; }
	// The selection, or the whole picture when there is none.
	Rect2i target_rect() const;
	void set_selection(const Rect2i &p_rect);
	bool is_drawing() const { return drawing; }

	void copy();
	bool delete_selected();
	Ref<Image> get_clipboard() const { return clipboard; }
	Point2i get_clipboard_position() const { return clipboard_position; }
	static void clear_clipboard() { clipboard.unref(); }

	PaintCanvas();
};

// Plays the cells of a sprite sheet as an animation.
class PaintPreview : public Control {
	GDCLASS(PaintPreview, Control);

	PaintDocument *document = nullptr;
	const PaintSettings *settings = nullptr;
	Ref<ImageTexture> texture;
	double elapsed = 0.0;
	int frame = 0;

	Rect2i _frame_rect(int p_frame) const;
	int _frame_count() const;

protected:
	static void _bind_methods() {}
	void _notification(int p_what);

public:
	float frames_per_second = 8.0;

	void setup(PaintDocument *p_document, const PaintSettings *p_settings) {
		document = p_document;
		settings = p_settings;
	}

	PaintPreview();
};
