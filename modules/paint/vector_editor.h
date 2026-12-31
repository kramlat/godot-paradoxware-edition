// The vector side of the Paint tab, shown for SVG pictures.
#pragma once

#include "vector_document.h"

#include "scene/gui/box_container.h"

class AcceptDialog;
class Button;
class CheckBox;
class ColorPickerButton;
class ConfirmationDialog;
class EditorFileDialog;
class ImageTexture;
class InputEvent;
class Label;
class MenuButton;
class SpinBox;

class VectorEditor : public VBoxContainer {
	GDCLASS(VectorEditor, VBoxContainer);

public:
	enum Tool {
		TOOL_SELECT,
		TOOL_NODES,
		TOOL_RECT,
		TOOL_ELLIPSE,
		TOOL_LINE,
		TOOL_PEN,
		TOOL_MAX,
	};

private:
	enum Drag {
		DRAG_NONE,
		DRAG_PAN,
		DRAG_MOVE,
		DRAG_SCALE,
		DRAG_HANDLE,
		DRAG_CREATE,
		DRAG_PEN,
	};

	VectorDocument document;
	String path; // Empty until the picture has a file.

	Size2 page; // The size of the picture in its own pixels.
	Ref<ImageTexture> rendered;
	bool stale = true;
	float zoom = 1.0;
	Vector2 pan;
	bool fit_pending = true;

	Tool tool = TOOL_SELECT;
	Ref<SvgNode> selected;
	int active_handle = -1;

	Drag drag = DRAG_NONE;
	int drag_part = 0;
	Vector2 drag_from; // In the root's units, or the screen's while panning.
	Rect2 drag_box;
	LocalVector<SvgNode::Attribute> drag_attributes;
	bool drag_changed_before = false;

	Vector<SvgSegment> pen;
	Vector2 pen_out; // The control point leaving the last point.

	bool styling = false; // A colour is being picked.
	bool updating = false; // Controls are being set from the shape.

	Control *canvas = nullptr;
	Label *title = nullptr;
	Label *zoom_label = nullptr;
	Button *tool_buttons[TOOL_MAX] = {};
	ColorPickerButton *fill_colour = nullptr;
	ColorPickerButton *stroke_colour = nullptr;
	CheckBox *fill_on = nullptr;
	CheckBox *stroke_on = nullptr;
	SpinBox *stroke_width = nullptr;

	EditorFileDialog *file_dialog = nullptr;
	bool file_dialog_saves = false;
	ConfirmationDialog *discard_dialog = nullptr;
	Callable after_discard;
	ConfirmationDialog *new_dialog = nullptr;
	SpinBox *new_width = nullptr;
	SpinBox *new_height = nullptr;
	AcceptDialog *message = nullptr;

	Callable new_raster;
	Callable as_raster;

	// Screen from page, page from root units, screen from root units.
	Transform2D _screen() const;
	Transform2D _view() const { return document.view_transform(page); }
	Transform2D _whole() const { return _screen() * _view(); }

	void _render();
	void _measure();
	void _fit();
	void _zoom_by(float p_factor, const Vector2 &p_around);
	void _draw();
	void _input(const Ref<InputEvent> &p_event);
	void _press(const Vector2 &p_at, bool p_double);
	void _motion(const Vector2 &p_at, bool p_keep);
	void _release(const Vector2 &p_at);

	Ref<SvgNode> _hit(const Vector2 &p_at) const;
	Rect2 _box(const Ref<SvgNode> &p_node) const; // In the root's units.
	void _box_handles(Vector2 *r_points) const; // Eight, on the screen.
	void _screen_handles(LocalVector<Vector2> &r_points, LocalVector<SvgHandle> &r_handles) const;
	void _remember_attributes();
	void _restore_attributes();
	// Applies a change of the whole picture's coordinates to the selection.
	void _transform(const Transform2D &p_change);

	Ref<SvgNode> _add_shape(const String &p_name);
	void _pen_update();
	void _pen_finish(bool p_close);

	void _select(const Ref<SvgNode> &p_node);
	void _set_tool(int p_tool);
	String _effective(const Ref<SvgNode> &p_node, const String &p_name) const;
	void _apply_style(const Ref<SvgNode> &p_node, bool p_fill, bool p_stroke, bool p_width);
	void _colour_changed(const Color &p_colour, bool p_stroke);
	void _colour_done();
	void _style_toggled(bool p_stroke);
	void _width_changed(double p_width);

	void _edited();
	void _undo(bool p_redo);
	void _menu(int p_id);
	void _update_title();

	void _ask_discard(const Callable &p_then);
	void _discard_confirmed();
	void _show_new_dialog();
	void _new_confirmed();
	void _show_file_dialog(bool p_save);
	void _file_chosen(const String &p_path);
	void _load(const String &p_path);
	bool _save_to(const String &p_path);
	void _save();
	void _show_message(const String &p_text);

protected:
	static void _bind_methods() {}
	void _notification(int p_what);

public:
	// Opens a picture, asking first if the current one has unsaved changes.
	void open(const String &p_path);
	void new_picture();
	String unsaved_message() const;
	void save_if_possible();
	void set_raster_callbacks(const Callable &p_new, const Callable &p_as);

	VectorEditor();
};
