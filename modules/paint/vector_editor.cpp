#include "vector_editor.h"

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/math/geometry_2d.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/keyboard.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"
#include "scene/resources/image_texture.h"

enum VectorMenu {
	VMENU_NEW,
	VMENU_OPEN,
	VMENU_SAVE,
	VMENU_SAVE_AS,
	VMENU_REVERT,
	VMENU_AS_RASTER,
	VMENU_NEW_RASTER,

	VMENU_UNDO,
	VMENU_REDO,
	VMENU_DUPLICATE,
	VMENU_DELETE,

	VMENU_FORWARD,
	VMENU_BACKWARD,
	VMENU_FRONT,
	VMENU_BACK,
	VMENU_ROTATE_CW,
	VMENU_ROTATE_CCW,
	VMENU_FLIP_H,
	VMENU_FLIP_V,
	VMENU_GROUP,

	VMENU_FIT,
	VMENU_ACTUAL_SIZE,
	VMENU_ZOOM_IN,
	VMENU_ZOOM_OUT,
};

static const int MAX_RENDER = 4096;
static const float REACH = 6; // How near a click must be, in screen pixels.

// ---- building the window ----

VectorEditor::VectorEditor() {
	set_name("Vector");
	set_v_size_flags(SIZE_EXPAND_FILL);

	HBoxContainer *bar = memnew(HBoxContainer);
	add_child(bar);
	const auto menu = [&](const String &p_text) {
		MenuButton *button = memnew(MenuButton);
		button->set_text(p_text);
		button->set_switch_on_hover(true);
		button->set_flat(false);
		button->set_theme_type_variation("FlatMenuButton");
		button->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &VectorEditor::_menu));
		bar->add_child(button);
		return button->get_popup();
	};

	PopupMenu *popup = menu("File");
	popup->add_item("New Vector Picture...", VMENU_NEW);
	popup->add_item("Open...", VMENU_OPEN);
	popup->add_item("Save", VMENU_SAVE);
	popup->add_item("Save As...", VMENU_SAVE_AS);
	popup->add_item("Revert", VMENU_REVERT);
	popup->add_separator();
	popup->add_item("Open a Raster Copy", VMENU_AS_RASTER);
	popup->add_item("Back to Raster Painting", VMENU_NEW_RASTER);

	popup = menu("Edit");
	popup->add_item("Undo (Ctrl+Z)", VMENU_UNDO);
	popup->add_item("Redo (Ctrl+Shift+Z)", VMENU_REDO);
	popup->add_separator();
	popup->add_item("Duplicate (Ctrl+D)", VMENU_DUPLICATE);
	popup->add_item("Delete (Del)", VMENU_DELETE);

	popup = menu("Object");
	popup->add_item("Bring Forward", VMENU_FORWARD);
	popup->add_item("Send Backward", VMENU_BACKWARD);
	popup->add_item("Bring to Front", VMENU_FRONT);
	popup->add_item("Send to Back", VMENU_BACK);
	popup->add_separator();
	popup->add_item("Rotate Clockwise", VMENU_ROTATE_CW);
	popup->add_item("Rotate Anticlockwise", VMENU_ROTATE_CCW);
	popup->add_item("Flip Horizontally", VMENU_FLIP_H);
	popup->add_item("Flip Vertically", VMENU_FLIP_V);
	popup->add_separator();
	popup->add_item("Select the Group Around It", VMENU_GROUP);

	popup = menu("View");
	popup->add_item("Fit (Home)", VMENU_FIT);
	popup->add_item("Actual Size", VMENU_ACTUAL_SIZE);
	popup->add_item("Zoom In", VMENU_ZOOM_IN);
	popup->add_item("Zoom Out", VMENU_ZOOM_OUT);

	bar->add_child(memnew(VSeparator));
	title = memnew(Label);
	title->set_h_size_flags(SIZE_EXPAND_FILL);
	title->set_clip_text(true);
	bar->add_child(title);
	zoom_label = memnew(Label);
	bar->add_child(zoom_label);

	// Style.
	HBoxContainer *style = memnew(HBoxContainer);
	add_child(style);
	const auto paint = [&](const String &p_label, const Color &p_colour, bool p_on, bool p_stroke, CheckBox *&r_check, ColorPickerButton *&r_picker) {
		r_check = memnew(CheckBox);
		r_check->set_text(p_label);
		r_check->set_pressed(p_on);
		r_check->set_focus_mode(FOCUS_NONE);
		r_check->connect(SceneStringName(toggled), callable_mp(this, &VectorEditor::_style_toggled).unbind(1).bind(p_stroke));
		style->add_child(r_check);
		r_picker = memnew(ColorPickerButton);
		r_picker->set_pick_color(p_colour);
		r_picker->set_custom_minimum_size(Size2(40, 0) * EDSCALE);
		r_picker->set_focus_mode(FOCUS_NONE);
		r_picker->connect("color_changed", callable_mp(this, &VectorEditor::_colour_changed).bind(p_stroke));
		r_picker->connect("popup_closed", callable_mp(this, &VectorEditor::_colour_done));
		style->add_child(r_picker);
	};
	paint("Fill", Color(0.25, 0.55, 0.9), true, false, fill_on, fill_colour);
	paint("Outline", Color(0, 0, 0), true, true, stroke_on, stroke_colour);
	style->add_child(memnew(Label("Width")));
	stroke_width = memnew(SpinBox);
	stroke_width->set_min(0);
	stroke_width->set_max(1000);
	stroke_width->set_step(0.25);
	stroke_width->set_value(2);
	stroke_width->connect(SceneStringName(value_changed), callable_mp(this, &VectorEditor::_width_changed));
	style->add_child(stroke_width);

	HBoxContainer *middle = memnew(HBoxContainer);
	middle->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(middle);

	VBoxContainer *tools = memnew(VBoxContainer);
	middle->add_child(tools);
	Ref<ButtonGroup> group;
	group.instantiate();
	GridContainer *toolbox = memnew(GridContainer);
	toolbox->set_columns(4);
	tools->add_child(toolbox);
	const char *names[TOOL_MAX][2] = {
		{ "Select", "Move and resize shapes (S). Shift keeps the proportions." },
		{ "Nodes", "Drag the points of a shape; Del removes one (N)." },
		{ "Rectangle", "R. Shift makes a square." },
		{ "Ellipse", "E. Shift makes a circle." },
		{ "Line", "L" },
		{ "Pen", "P. Click for corners, drag for curves. Click the first point to close, Enter or double-click to finish." },
	};
	for (int i = 0; i < TOOL_MAX; i++) {
		Button *button = memnew(Button);
		button->set_tooltip_text(String(names[i][0]) + ": " + names[i][1]);
		button->set_accessibility_name(names[i][0]);
		button->set_icon_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		// The theme tints the icon of a pressed button; the frame already shows that.
		for (const char *color : { "icon_normal_color", "icon_hover_color", "icon_pressed_color", "icon_hover_pressed_color", "icon_focus_color" }) {
			button->add_theme_color_override(color, Color(1, 1, 1));
		}
		button->set_toggle_mode(true);
		button->set_button_group(group);
		button->set_focus_mode(FOCUS_NONE);
		button->connect(SceneStringName(pressed), callable_mp(this, &VectorEditor::_set_tool).bind(i));
		toolbox->add_child(button);
		tool_buttons[i] = button;
	}
	tool_buttons[TOOL_SELECT]->set_pressed(true);

	canvas = memnew(Control);
	canvas->set_h_size_flags(SIZE_EXPAND_FILL);
	canvas->set_v_size_flags(SIZE_EXPAND_FILL);
	canvas->set_clip_contents(true);
	canvas->set_focus_mode(FOCUS_ALL);
	canvas->connect(SceneStringName(draw), callable_mp(this, &VectorEditor::_draw));
	canvas->connect(SceneStringName(gui_input), callable_mp(this, &VectorEditor::_input));
	middle->add_child(canvas);

	file_dialog = memnew(EditorFileDialog);
	file_dialog->connect("file_selected", callable_mp(this, &VectorEditor::_file_chosen));
	add_child(file_dialog);

	discard_dialog = memnew(ConfirmationDialog);
	discard_dialog->set_text("The picture has changes that are not saved. Throw them away?");
	discard_dialog->set_ok_button_text("Throw Away");
	discard_dialog->connect(SceneStringName(confirmed), callable_mp(this, &VectorEditor::_discard_confirmed));
	add_child(discard_dialog);

	new_dialog = memnew(ConfirmationDialog);
	new_dialog->set_title("New Vector Picture");
	VBoxContainer *box = memnew(VBoxContainer);
	new_dialog->add_child(box);
	for (SpinBox **size : { &new_width, &new_height }) {
		box->add_child(memnew(Label(size == &new_width ? "Width" : "Height")));
		*size = memnew(SpinBox);
		(*size)->set_min(1);
		(*size)->set_max(16384);
		(*size)->set_value(256);
		box->add_child(*size);
	}
	new_dialog->connect(SceneStringName(confirmed), callable_mp(this, &VectorEditor::_new_confirmed));
	add_child(new_dialog);

	message = memnew(AcceptDialog);
	add_child(message);

	document.load_text(VectorDocument::blank_text(256, 256));
	page = Size2(256, 256);
	_update_title();
}

void VectorEditor::set_raster_callbacks(const Callable &p_new, const Callable &p_as) {
	new_raster = p_new;
	as_raster = p_as;
}

void VectorEditor::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		// In the order of Tool.
		static const char *tool_icons[TOOL_MAX] = { "VectorSelect", "VectorNodes", "PaintRectangle", "PaintEllipse", "PaintLine", "VectorPen" };
		for (int i = 0; i < TOOL_MAX; i++) {
			tool_buttons[i]->set_button_icon(get_editor_theme_icon(tool_icons[i]));
		}
	}
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		callable_mp(canvas, &Control::grab_focus).call_deferred(false);
	}
}

void VectorEditor::_update_title() {
	const String name = path.is_empty() ? String("Untitled") : path;
	title->set_text(vformat("%s%s   %d x %d", name, document.is_modified() ? " (*)" : "", (int)page.x, (int)page.y));
	title->set_tooltip_text(name);
}

// ---- drawing ----

Transform2D VectorEditor::_screen() const {
	return Transform2D(zoom, 0, 0, zoom, pan.x, pan.y);
}

void VectorEditor::_measure() {
	Ref<Image> image;
	image.instantiate();
	if (image->load_svg_from_string(document.text(), 1.0) == OK && !image->is_empty()) {
		page = image->get_size();
	}
}

void VectorEditor::_render() {
	stale = false;
	if (page.x <= 0 || page.y <= 0) {
		rendered.unref();
		return;
	}
	// Sharp at the zoom in use, within what a texture can sensibly be.
	const float scale = MIN(zoom, MAX_RENDER / MAX(page.x, page.y));
	Ref<Image> image;
	image.instantiate();
	if (image->load_svg_from_string(document.text(), scale) != OK || image->is_empty()) {
		rendered.unref();
		return;
	}
	rendered = ImageTexture::create_from_image(image);
}

void VectorEditor::_fit() {
	const Size2 room = canvas->get_size() - Size2(32, 32);
	if (room.x <= 0 || room.y <= 0) {
		return;
	}
	fit_pending = false;
	zoom = CLAMP(MIN(room.x / page.x, room.y / page.y), 0.05f, 64.0f);
	pan = (canvas->get_size() - page * zoom) / 2;
	stale = true;
}

void VectorEditor::_zoom_by(float p_factor, const Vector2 &p_around) {
	const float next = CLAMP(zoom * p_factor, 0.05f, 64.0f);
	pan = p_around - (p_around - pan) * (next / zoom);
	zoom = next;
	stale = true;
	canvas->queue_redraw();
}

void VectorEditor::_draw() {
	if (fit_pending) {
		_fit();
	}
	if (stale) {
		_render();
	}
	zoom_label->set_text(vformat("%d%%", (int)Math::round(zoom * 100)));

	const Rect2 area(pan, page * zoom);
	// A checked ground, so that white and transparent can be told apart.
	const Rect2 seen = area.intersection(Rect2(Point2(), canvas->get_size()));
	const float square = 12 * EDSCALE;
	canvas->draw_rect(seen, Color(0.80, 0.80, 0.80));
	for (int y = 0; y * square < seen.size.y; y++) {
		for (int x = y % 2; x * square < seen.size.x; x += 2) {
			canvas->draw_rect(Rect2(seen.position + Vector2(x, y) * square, Size2(square, square)).intersection(seen), Color(0.65, 0.65, 0.65));
		}
	}
	if (rendered.is_valid()) {
		canvas->draw_texture_rect(rendered, area, false);
	}
	canvas->draw_rect(area, Color(0, 0, 0, 0.5), false);

	if (selected.is_null()) {
		return;
	}
	const Color mark(0.1, 0.55, 1.0);
	LocalVector<Ref<SvgNode>> parts;
	parts.push_back(selected);
	for (uint32_t i = 0; i < parts.size(); i++) {
		const Ref<SvgNode> node = parts[i];
		if (VectorDocument::is_shape(node)) {
			const Transform2D place = _whole() * VectorDocument::local_transform(node.ptr());
			LocalVector<PackedVector2Array> lines;
			VectorDocument::outline(node, lines);
			for (const PackedVector2Array &line : lines) {
				canvas->draw_polyline(place.xform(line), mark, 1.5);
			}
		} else {
			for (const Ref<SvgNode> &child : node->children) {
				if (child->element) {
					parts.push_back(child);
				}
			}
		}
	}

	const float size = 4 * EDSCALE;
	const auto knob = [&](const Vector2 &p_at, bool p_round, bool p_chosen) {
		if (p_round) {
			canvas->draw_circle(p_at, size, p_chosen ? mark : Color(1, 1, 1));
			canvas->draw_circle(p_at, size, mark, false, 1.5);
		} else {
			canvas->draw_rect(Rect2(p_at - Vector2(size, size), Size2(size, size) * 2), p_chosen ? mark : Color(1, 1, 1));
			canvas->draw_rect(Rect2(p_at - Vector2(size, size), Size2(size, size) * 2), mark, false, 1.5);
		}
	};
	if (tool == TOOL_SELECT) {
		Vector2 points[8];
		_box_handles(points);
		canvas->draw_rect(Rect2(points[0], points[4] - points[0]).abs(), Color(mark, 0.6), false);
		for (const Vector2 &point : points) {
			knob(point, false, false);
		}
	} else if (tool == TOOL_NODES || tool == TOOL_PEN) {
		LocalVector<Vector2> points;
		LocalVector<SvgHandle> handles;
		_screen_handles(points, handles);
		const Transform2D place = _whole() * VectorDocument::local_transform(selected.ptr());
		for (uint32_t i = 0; i < points.size(); i++) {
			if (handles[i].control) {
				canvas->draw_line(place.xform(handles[i].anchor), points[i], Color(mark, 0.7));
			}
		}
		for (uint32_t i = 0; i < points.size(); i++) {
			knob(points[i], handles[i].control, (int)i == active_handle);
		}
	}
}

// ---- finding things ----

Ref<SvgNode> VectorEditor::_hit(const Vector2 &p_at) const {
	LocalVector<Ref<SvgNode>> shapes;
	document.list_shapes(shapes);
	for (int i = (int)shapes.size() - 1; i >= 0; i--) {
		const Ref<SvgNode> &node = shapes[i];
		const Transform2D place = _whole() * VectorDocument::local_transform(node.ptr());
		LocalVector<PackedVector2Array> lines;
		VectorDocument::outline(node, lines);
		const bool solid = node->name == "text" || node->name == "image" || node->name == "use";
		const bool filled = solid || _effective(node, "fill") != "none";
		const String width = _effective(node, "stroke-width");
		const float edge = REACH + (_effective(node, "stroke") == "none" ? 0.0f : (width.is_empty() ? 1.0f : width.to_float()) * place.columns[0].length() / 2);
		for (const PackedVector2Array &line : lines) {
			const PackedVector2Array on_screen = place.xform(line);
			if (filled && on_screen.size() > 2 && Geometry2D::is_point_in_polygon(p_at, on_screen)) {
				return node;
			}
			for (int j = 0; j + 1 < on_screen.size(); j++) {
				if (Geometry2D::get_closest_point_to_segment(p_at, on_screen[j], on_screen[j + 1]).distance_to(p_at) <= edge) {
					return node;
				}
			}
		}
	}
	return Ref<SvgNode>();
}

Rect2 VectorEditor::_box(const Ref<SvgNode> &p_node) const {
	Rect2 box;
	bool first = true;
	LocalVector<Ref<SvgNode>> parts;
	parts.push_back(p_node);
	for (uint32_t i = 0; i < parts.size(); i++) {
		const Ref<SvgNode> node = parts[i];
		if (!VectorDocument::is_shape(node)) {
			for (const Ref<SvgNode> &child : node->children) {
				if (child->element) {
					parts.push_back(child);
				}
			}
			continue;
		}
		const Transform2D place = VectorDocument::local_transform(node.ptr());
		LocalVector<PackedVector2Array> lines;
		VectorDocument::outline(node, lines);
		for (const PackedVector2Array &line : lines) {
			for (const Vector2 &point : line) {
				const Vector2 at = place.xform(point);
				if (first) {
					box = Rect2(at, Size2());
					first = false;
				} else {
					box.expand_to(at);
				}
			}
		}
	}
	return box;
}

// Clockwise from the top left: corners at even places, edges at odd ones.
void VectorEditor::_box_handles(Vector2 *r_points) const {
	const Rect2 box = _box(selected);
	const Transform2D place = _whole();
	const Vector2 a = box.position, b = box.get_end(), m = box.get_center();
	const Vector2 points[8] = { a, Vector2(m.x, a.y), Vector2(b.x, a.y), Vector2(b.x, m.y), b, Vector2(m.x, b.y), Vector2(a.x, b.y), Vector2(a.x, m.y) };
	for (int i = 0; i < 8; i++) {
		r_points[i] = place.xform(points[i]);
	}
}

void VectorEditor::_screen_handles(LocalVector<Vector2> &r_points, LocalVector<SvgHandle> &r_handles) const {
	r_points.clear();
	r_handles.clear();
	if (selected.is_null() || !VectorDocument::is_shape(selected)) {
		return;
	}
	VectorDocument::handles(selected, r_handles);
	const Transform2D place = _whole() * VectorDocument::local_transform(selected.ptr());
	for (const SvgHandle &handle : r_handles) {
		r_points.push_back(place.xform(handle.at));
	}
}

// ---- changing shapes ----

void VectorEditor::_remember_attributes() {
	drag_attributes = selected->attributes;
	drag_changed_before = selected->changed;
}

void VectorEditor::_restore_attributes() {
	selected->attributes = drag_attributes;
	selected->changed = drag_changed_before;
}

void VectorEditor::_transform(const Transform2D &p_change) {
	const Transform2D parent = VectorDocument::parent_transform(selected.ptr());
	if (Math::is_zero_approx(parent.determinant())) {
		return;
	}
	const Transform2D next = parent.affine_inverse() * p_change * parent * VectorDocument::parse_transform(selected->get("transform"));
	const String text = VectorDocument::transform_text(next);
	if (text.is_empty()) {
		selected->erase("transform");
	} else {
		selected->set("transform", text);
	}
}

Ref<SvgNode> VectorEditor::_add_shape(const String &p_name) {
	Ref<SvgNode> node;
	node.instantiate();
	node->element = true;
	node->name = p_name;
	node->changed = true;
	node->self_closing = true;

	const auto space = [](const String &p_text) {
		Ref<SvgNode> text;
		text.instantiate();
		text->raw = p_text;
		return text;
	};
	document.root->add_child(space("  "));
	document.root->add_child(node);
	document.root->add_child(space("\n"));

	_apply_style(node, p_name != "line", true, true);
	return node;
}

void VectorEditor::_pen_update() {
	selected->set("d", VectorDocument::path_text(pen));
	_edited();
}

void VectorEditor::_pen_finish(bool p_close) {
	if (pen.is_empty()) {
		return;
	}
	if (pen.size() < 2) {
		pen.clear();
		document.cancel();
		_select(Ref<SvgNode>());
		_edited();
		return;
	}
	if (p_close) {
		SvgSegment close;
		close.command = 'Z';
		close.to = pen[0].to;
		pen.push_back(close);
		selected->set("d", VectorDocument::path_text(pen));
	}
	pen.clear();
	drag = DRAG_NONE;
	document.commit();
	_edited();
}

// ---- the mouse and keys ----

void VectorEditor::_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		const Vector2 at = button->get_position();
		if (button->get_button_index() == MouseButton::WHEEL_UP || button->get_button_index() == MouseButton::WHEEL_DOWN) {
			if (button->is_pressed()) {
				_zoom_by(button->get_button_index() == MouseButton::WHEEL_UP ? 1.2 : 1.0 / 1.2, at);
			}
		} else if (button->get_button_index() == MouseButton::MIDDLE) {
			drag = button->is_pressed() ? DRAG_PAN : DRAG_NONE;
			drag_from = at;
		} else if (button->get_button_index() == MouseButton::LEFT) {
			if (button->is_pressed()) {
				canvas->grab_focus();
				_press(at, button->is_double_click());
			} else {
				_release(at);
			}
		} else {
			return;
		}
		canvas->accept_event();
		return;
	}

	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		_motion(motion->get_position(), motion->is_shift_pressed());
		return;
	}

	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed()) {
		return;
	}
	const bool command = key->is_command_or_control_pressed();
	const Key code = key->get_keycode();
	if (command && code == Key::Z) {
		_undo(key->is_shift_pressed());
	} else if (command && code == Key::Y) {
		_undo(true);
	} else if (command && code == Key::S) {
		_save();
	} else if (command && code == Key::D) {
		_menu(VMENU_DUPLICATE);
	} else if (command) {
		return;
	} else if (code == Key::KEY_DELETE || code == Key::BACKSPACE) {
		_menu(VMENU_DELETE);
	} else if (code == Key::ENTER || code == Key::KP_ENTER) {
		_pen_finish(false);
	} else if (code == Key::ESCAPE) {
		if (!pen.is_empty()) {
			pen.clear();
			drag = DRAG_NONE;
			document.cancel();
			_edited();
		}
		_select(Ref<SvgNode>());
	} else if (code == Key::HOME) {
		_menu(VMENU_FIT);
	} else if (code == Key::S) {
		_set_tool(TOOL_SELECT);
	} else if (code == Key::N) {
		_set_tool(TOOL_NODES);
	} else if (code == Key::R) {
		_set_tool(TOOL_RECT);
	} else if (code == Key::E) {
		_set_tool(TOOL_ELLIPSE);
	} else if (code == Key::L) {
		_set_tool(TOOL_LINE);
	} else if (code == Key::P) {
		_set_tool(TOOL_PEN);
	} else {
		return;
	}
	canvas->accept_event();
}

void VectorEditor::_press(const Vector2 &p_at, bool p_double) {
	const Transform2D back = _whole().affine_inverse();
	const Vector2 point = back.xform(p_at);
	drag_from = point;

	if (tool == TOOL_SELECT) {
		if (selected.is_valid()) {
			Vector2 knobs[8];
			_box_handles(knobs);
			for (int i = 0; i < 8; i++) {
				if (knobs[i].distance_to(p_at) <= REACH * 1.5) {
					document.begin();
					_remember_attributes();
					drag = DRAG_SCALE;
					drag_part = i;
					drag_box = _box(selected);
					return;
				}
			}
		}
		// Keep a selected group when one of its shapes is pressed.
		const Ref<SvgNode> hit = _hit(p_at);
		bool inside = false;
		for (const SvgNode *node = hit.ptr(); node && selected.is_valid(); node = node->parent) {
			inside = inside || node == selected.ptr();
		}
		if (!inside) {
			_select(hit);
		}
		if (selected.is_valid() && hit.is_valid()) {
			document.begin();
			_remember_attributes();
			drag = DRAG_MOVE;
		}
	} else if (tool == TOOL_NODES) {
		LocalVector<Vector2> points;
		LocalVector<SvgHandle> handles;
		_screen_handles(points, handles);
		// The later ones are drawn on top.
		for (int i = (int)points.size() - 1; i >= 0; i--) {
			if (points[i].distance_to(p_at) <= REACH * 1.5) {
				document.begin();
				_remember_attributes();
				active_handle = drag_part = i;
				drag = DRAG_HANDLE;
				canvas->queue_redraw();
				return;
			}
		}
		_select(_hit(p_at));
	} else if (tool == TOOL_PEN) {
		if (pen.is_empty()) {
			document.begin();
			_select(_add_shape("path"));
			SvgSegment first;
			first.command = 'M';
			first.to = point;
			pen.push_back(first);
			pen_out = point;
		} else {
			if (p_double) {
				_pen_finish(false);
				return;
			}
			if (pen.size() > 1 && _whole().xform(pen[0].to).distance_to(p_at) <= REACH * 1.5) {
				_pen_finish(true);
				return;
			}
			SvgSegment next;
			next.to = point;
			// A curve leaves the last point if that one was dragged.
			if (pen_out.is_equal_approx(pen[pen.size() - 1].to)) {
				next.command = 'L';
			} else {
				next.command = 'C';
				next.control[0] = pen_out;
				next.control[1] = point;
			}
			pen.push_back(next);
			pen_out = point;
		}
		drag = DRAG_PEN;
		_pen_update();
	} else {
		document.begin();
		_select(_add_shape(tool == TOOL_RECT ? "rect" : (tool == TOOL_ELLIPSE ? "ellipse" : "line")));
		drag = DRAG_CREATE;
		_motion(p_at, false);
	}
}

void VectorEditor::_motion(const Vector2 &p_at, bool p_keep) {
	if (drag == DRAG_NONE) {
		return;
	}
	if (drag == DRAG_PAN) {
		pan += p_at - drag_from;
		drag_from = p_at;
		canvas->queue_redraw();
		return;
	}
	const Vector2 point = _whole().affine_inverse().xform(p_at);

	if (drag == DRAG_MOVE) {
		_restore_attributes();
		if (_whole().xform(point).distance_to(_whole().xform(drag_from)) > 2) {
			_transform(Transform2D(0, point - drag_from));
		}
	} else if (drag == DRAG_SCALE) {
		_restore_attributes();
		// The handle moves and the one across from it stays.
		const Vector2 a = drag_box.position, b = drag_box.get_end(), m = drag_box.get_center();
		const Vector2 places[8] = { a, Vector2(m.x, a.y), Vector2(b.x, a.y), Vector2(b.x, m.y), b, Vector2(m.x, b.y), Vector2(a.x, b.y), Vector2(a.x, m.y) };
		const Vector2 held = places[drag_part];
		const Vector2 fixed = places[(drag_part + 4) % 8];
		Vector2 factor(1, 1);
		for (int axis = 0; axis < 2; axis++) {
			if (!Math::is_zero_approx(held[axis] - fixed[axis])) {
				factor[axis] = (point[axis] - fixed[axis]) / (held[axis] - fixed[axis]);
				if (Math::abs(factor[axis]) < 0.01) {
					factor[axis] = 0.01;
				}
			}
		}
		if (p_keep && drag_part % 2 == 0) {
			factor.x = factor.y = MAX(Math::abs(factor.x), Math::abs(factor.y));
		}
		_transform(Transform2D(factor.x, 0, 0, factor.y, fixed.x * (1 - factor.x), fixed.y * (1 - factor.y)));
	} else if (drag == DRAG_HANDLE) {
		_restore_attributes();
		const Transform2D local = VectorDocument::local_transform(selected.ptr());
		if (!Math::is_zero_approx(local.determinant())) {
			VectorDocument::move_handle(selected, drag_part, local.affine_inverse().xform(point));
		}
	} else if (drag == DRAG_CREATE) {
		Vector2 size = point - drag_from;
		if (p_keep && tool != TOOL_LINE) {
			const float side = MAX(Math::abs(size.x), Math::abs(size.y));
			size = Vector2(size.x < 0 ? -side : side, size.y < 0 ? -side : side);
		}
		if (tool == TOOL_LINE) {
			selected->set_number("x1", drag_from.x);
			selected->set_number("y1", drag_from.y);
			selected->set_number("x2", point.x);
			selected->set_number("y2", point.y);
		} else if (tool == TOOL_RECT) {
			selected->set_number("x", MIN(drag_from.x, drag_from.x + size.x));
			selected->set_number("y", MIN(drag_from.y, drag_from.y + size.y));
			selected->set_number("width", Math::abs(size.x));
			selected->set_number("height", Math::abs(size.y));
		} else {
			selected->set_number("cx", drag_from.x + size.x / 2);
			selected->set_number("cy", drag_from.y + size.y / 2);
			selected->set_number("rx", Math::abs(size.x) / 2);
			selected->set_number("ry", Math::abs(size.y) / 2);
		}
	} else if (drag == DRAG_PEN) {
		// Dragging from a new point bends the curve on both sides of it.
		SvgSegment &last = pen.write[pen.size() - 1];
		if (_whole().xform(last.to).distance_to(p_at) <= 4) {
			return;
		}
		pen_out = point;
		if (last.command != 'M') {
			if (last.command == 'L') {
				last.command = 'C';
				last.control[0] = pen[pen.size() - 2].to;
			}
			last.control[1] = last.to * 2 - point;
		}
		_pen_update();
		return;
	}
	_edited();
}

void VectorEditor::_release(const Vector2 &p_at) {
	const Drag was = drag;
	drag = DRAG_NONE;
	if (was == DRAG_CREATE) {
		if (_whole().xform(drag_from).distance_to(p_at) < 3) {
			document.cancel();
			_select(Ref<SvgNode>());
		} else {
			document.commit();
		}
		_edited();
	} else if (was == DRAG_MOVE || was == DRAG_SCALE || was == DRAG_HANDLE) {
		document.commit();
		_edited();
	}
}

// ---- selection and style ----

void VectorEditor::_set_tool(int p_tool) {
	if (p_tool != TOOL_PEN) {
		_pen_finish(false);
	}
	tool = Tool(p_tool);
	tool_buttons[p_tool]->set_pressed(true);
	active_handle = -1;
	canvas->queue_redraw();
}

String VectorEditor::_effective(const Ref<SvgNode> &p_node, const String &p_name) const {
	for (const SvgNode *node = p_node.ptr(); node; node = node->parent) {
		const String value = VectorDocument::property(node, p_name);
		if (!value.is_empty() && value != "inherit") {
			return value;
		}
	}
	// What SVG draws when nothing says.
	return p_name == "fill" ? String("black") : (p_name == "stroke" ? String("none") : String());
}

void VectorEditor::_select(const Ref<SvgNode> &p_node) {
	selected = p_node;
	active_handle = -1;
	canvas->queue_redraw();
	if (selected.is_null() || !VectorDocument::is_shape(selected)) {
		return;
	}
	// Show the style of what is selected.
	updating = true;
	const auto show = [&](const String &p_name, CheckBox *p_check, ColorPickerButton *p_picker) {
		const String value = _effective(selected, p_name);
		p_check->set_pressed(value != "none");
		Color colour;
		if (VectorDocument::parse_colour(value, colour)) {
			const String opacity = _effective(selected, p_name + "-opacity");
			colour.a = opacity.is_empty() ? 1.0f : opacity.to_float();
			p_picker->set_pick_color(colour);
		}
	};
	show("fill", fill_on, fill_colour);
	show("stroke", stroke_on, stroke_colour);
	const String width = _effective(selected, "stroke-width");
	stroke_width->set_value(width.is_empty() ? 1.0 : width.to_float());
	updating = false;
}

void VectorEditor::_apply_style(const Ref<SvgNode> &p_node, bool p_fill, bool p_stroke, bool p_width) {
	const auto apply = [&](const String &p_name, bool p_on, const Color &p_colour) {
		document.set_property(p_node, p_name, p_on ? "#" + p_colour.to_html(false) : String("none"));
		const String opacity = p_name + "-opacity";
		if (p_on && p_colour.a < 1) {
			document.set_property(p_node, opacity, String::num(p_colour.a, 3));
		} else if (!VectorDocument::property(p_node.ptr(), opacity).is_empty()) {
			document.set_property(p_node, opacity, "1");
		}
	};
	if (p_node->name == "line") {
		document.set_property(p_node, "fill", "none");
	} else if (p_fill) {
		apply("fill", fill_on->is_pressed(), fill_colour->get_pick_color());
	}
	if (p_stroke) {
		apply("stroke", stroke_on->is_pressed(), stroke_colour->get_pick_color());
	}
	if (p_width) {
		document.set_property(p_node, "stroke-width", String::num(stroke_width->get_value(), 3));
	}
}

void VectorEditor::_colour_changed(const Color &p_colour, bool p_stroke) {
	if (updating || selected.is_null() || !VectorDocument::is_shape(selected) || drag != DRAG_NONE || !pen.is_empty()) {
		return;
	}
	if (!styling) {
		document.begin();
		styling = true;
	}
	(p_stroke ? stroke_on : fill_on)->set_pressed_no_signal(true);
	_apply_style(selected, !p_stroke, p_stroke, false);
	_edited();
}

void VectorEditor::_colour_done() {
	if (styling) {
		styling = false;
		document.commit();
		_edited();
	}
}

void VectorEditor::_style_toggled(bool p_stroke) {
	if (updating || selected.is_null() || !VectorDocument::is_shape(selected) || drag != DRAG_NONE || !pen.is_empty()) {
		return;
	}
	document.begin();
	_apply_style(selected, !p_stroke, p_stroke, false);
	document.commit();
	_edited();
}

void VectorEditor::_width_changed(double p_width) {
	if (updating || selected.is_null() || !VectorDocument::is_shape(selected) || drag != DRAG_NONE || !pen.is_empty()) {
		return;
	}
	document.begin();
	_apply_style(selected, false, false, true);
	document.commit();
	_edited();
}

// ---- commands ----

void VectorEditor::_edited() {
	stale = true;
	canvas->queue_redraw();
	_update_title();
}

void VectorEditor::_undo(bool p_redo) {
	if (drag != DRAG_NONE || !pen.is_empty()) {
		return;
	}
	_colour_done();
	const Vector<int> where = selected.is_valid() ? document.path_of(selected) : Vector<int>();
	if (!(p_redo ? document.redo() : document.undo())) {
		return;
	}
	// The tree was read anew: find the same shape in it, if it is still there.
	const Ref<SvgNode> again = where.is_empty() ? Ref<SvgNode>() : document.node_at(where);
	_select(again.is_valid() && again->element ? again : Ref<SvgNode>());
	_measure();
	_edited();
}

void VectorEditor::_menu(int p_id) {
	switch (p_id) {
		case VMENU_NEW:
			new_picture();
			return;
		case VMENU_OPEN:
			_ask_discard(callable_mp(this, &VectorEditor::_show_file_dialog).bind(false));
			return;
		case VMENU_SAVE:
			_save();
			return;
		case VMENU_SAVE_AS:
			_show_file_dialog(true);
			return;
		case VMENU_REVERT:
			if (!path.is_empty()) {
				_ask_discard(callable_mp(this, &VectorEditor::_load).bind(path));
			}
			return;
		case VMENU_AS_RASTER: {
			Ref<Image> image;
			image.instantiate();
			if (image->load_svg_from_string(document.text(), 1.0) == OK && !image->is_empty()) {
				as_raster.call(image, path.is_empty() ? String("Picture") : path.get_file().get_basename());
			}
			return;
		}
		case VMENU_NEW_RASTER:
			new_raster.call();
			return;
		case VMENU_UNDO:
			_undo(false);
			return;
		case VMENU_REDO:
			_undo(true);
			return;
		case VMENU_FIT:
			_fit();
			canvas->queue_redraw();
			return;
		case VMENU_ACTUAL_SIZE:
			_zoom_by(1.0 / zoom, canvas->get_size() / 2);
			return;
		case VMENU_ZOOM_IN:
			_zoom_by(1.5, canvas->get_size() / 2);
			return;
		case VMENU_ZOOM_OUT:
			_zoom_by(1.0 / 1.5, canvas->get_size() / 2);
			return;
	}

	// The rest work on the selection.
	if (selected.is_null() || drag != DRAG_NONE || !pen.is_empty()) {
		return;
	}
	_colour_done();
	if (p_id == VMENU_GROUP) {
		SvgNode *parent = selected->parent;
		if (parent && parent != document.root.ptr()) {
			_select(Ref<SvgNode>(parent));
		}
		return;
	}

	SvgNode *parent = selected->parent;
	ERR_FAIL_NULL(parent);
	document.begin();

	if (p_id == VMENU_DELETE) {
		if (tool == TOOL_NODES && active_handle >= 0 && VectorDocument::remove_handle(selected, active_handle)) {
			active_handle = -1;
		} else {
			parent->children.remove_at(selected->index());
			_select(Ref<SvgNode>());
		}
	} else if (p_id == VMENU_DUPLICATE) {
		// A copy of the tag and all inside it, without the name that must be unique.
		const auto copy = [](const auto &p_self, const Ref<SvgNode> &p_node) -> Ref<SvgNode> {
			Ref<SvgNode> node;
			node.instantiate();
			node->element = p_node->element;
			node->raw = p_node->raw;
			node->name = p_node->name;
			node->attributes = p_node->attributes;
			node->changed = p_node->changed;
			node->self_closing = p_node->self_closing;
			node->end_tag = p_node->end_tag;
			if (node->element) {
				node->erase("id");
			}
			for (const Ref<SvgNode> &child : p_node->children) {
				const Ref<SvgNode> inner = p_self(p_self, child);
				inner->parent = node.ptr();
				node->children.push_back(inner);
			}
			return node;
		};
		const Ref<SvgNode> twin = copy(copy, selected);
		parent->add_child(twin, selected->index() + 1);
		_select(twin);
		_transform(Transform2D(0, _view().affine_inverse().basis_xform(Vector2(8, 8))));
	} else if (p_id == VMENU_FORWARD || p_id == VMENU_BACKWARD || p_id == VMENU_FRONT || p_id == VMENU_BACK) {
		// Past the next drawn thing; text between the tags stays where it is.
		const bool up = p_id == VMENU_FORWARD || p_id == VMENU_FRONT;
		const bool all = p_id == VMENU_FRONT || p_id == VMENU_BACK;
		const Ref<SvgNode> moving = selected;
		int at = moving->index();
		int to = at;
		for (int i = at + (up ? 1 : -1); i >= 0 && i < parent->children.size(); i += up ? 1 : -1) {
			const Ref<SvgNode> &other = parent->children[i];
			if (other->element && other->name != "defs" && other->name != "style" && other->name != "title" && other->name != "desc" && other->name != "metadata") {
				to = i;
				if (!all) {
					break;
				}
			}
		}
		if (to != at) {
			parent->children.remove_at(at);
			parent->children.insert(to, moving);
		}
	} else {
		const Vector2 centre = _box(selected).get_center();
		Transform2D change;
		if (p_id == VMENU_ROTATE_CW) {
			change = Transform2D(0, 1, -1, 0, 0, 0);
		} else if (p_id == VMENU_ROTATE_CCW) {
			change = Transform2D(0, -1, 1, 0, 0, 0);
		} else if (p_id == VMENU_FLIP_H) {
			change = Transform2D(-1, 0, 0, 1, 0, 0);
		} else {
			change = Transform2D(1, 0, 0, -1, 0, 0);
		}
		_transform(Transform2D(0, centre) * change * Transform2D(0, -centre));
	}
	document.commit();
	_edited();
}

// ---- files ----

void VectorEditor::_ask_discard(const Callable &p_then) {
	_pen_finish(false);
	_colour_done();
	if (!document.is_modified()) {
		p_then.call();
		return;
	}
	after_discard = p_then;
	discard_dialog->popup_centered();
}

void VectorEditor::_discard_confirmed() {
	after_discard.call();
}

void VectorEditor::new_picture() {
	_ask_discard(callable_mp(this, &VectorEditor::_show_new_dialog));
}

void VectorEditor::_show_new_dialog() {
	new_dialog->popup_centered();
}

void VectorEditor::_new_confirmed() {
	const Size2i size(new_width->get_value(), new_height->get_value());
	document.load_text(VectorDocument::blank_text(size.x, size.y));
	path = String();
	page = size;
	fit_pending = true;
	_select(Ref<SvgNode>());
	_edited();
}

void VectorEditor::_show_file_dialog(bool p_save) {
	file_dialog_saves = p_save;
	file_dialog->set_file_mode(p_save ? FileDialog::FILE_MODE_SAVE_FILE : FileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->set_title(p_save ? "Save Vector Picture" : "Open Vector Picture");
	file_dialog->clear_filters();
	file_dialog->add_filter("*.svg", "SVG");
	file_dialog->add_filter("*.tres, *.res", "Vector texture resource (DPITexture)");
	if (p_save) {
		file_dialog->set_current_path(path.is_empty() ? String("res://picture.svg") : path);
	}
	file_dialog->popup_file_dialog();
}

void VectorEditor::_file_chosen(const String &p_path) {
	if (file_dialog_saves) {
		_save_to(p_path);
	} else {
		_load(p_path);
	}
}

void VectorEditor::_load(const String &p_path) {
	VectorDocument loaded;
	if (loaded.load(p_path) != OK) {
		_show_message(vformat("Could not open %s as a vector picture.", p_path));
		return;
	}
	document = loaded;
	path = p_path;
	pen.clear();
	drag = DRAG_NONE;
	styling = false;
	_select(Ref<SvgNode>());
	_measure();
	fit_pending = true;
	_edited();
}

void VectorEditor::open(const String &p_path) {
	// The same picture again only brings it to the front.
	if (p_path != path) {
		_ask_discard(callable_mp(this, &VectorEditor::_load).bind(p_path));
	}
}

bool VectorEditor::_save_to(const String &p_path) {
	const Error err = document.save(p_path);
	if (err != OK) {
		_show_message(err == ERR_ALREADY_EXISTS ? vformat("%s holds something other than a vector texture, so it was left alone.", p_path) : vformat("Could not save %s.", p_path));
		return false;
	}
	path = p_path;
	_update_title();
	// So the project notices and imports the picture again.
	EditorFileSystem::get_singleton()->scan_changes();
	return true;
}

void VectorEditor::_save() {
	if (drag != DRAG_NONE) {
		return;
	}
	_pen_finish(false);
	_colour_done();
	if (path.is_empty()) {
		_show_file_dialog(true);
	} else {
		_save_to(path);
	}
}

String VectorEditor::unsaved_message() const {
	return document.is_modified() && !path.is_empty() ? vformat("Save changes to the picture %s?", path) : String();
}

void VectorEditor::save_if_possible() {
	if (document.is_modified() && !path.is_empty() && drag == DRAG_NONE && pen.is_empty()) {
		_save_to(path);
	}
}

void VectorEditor::_show_message(const String &p_text) {
	message->set_text(p_text);
	message->popup_centered();
}
