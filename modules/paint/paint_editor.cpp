#include "paint_editor.h"

#include "vector_editor.h"

#include "core/input/input.h"
#include "core/object/callable_mp.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/docks/inspector_dock.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/slider.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/resources/style_box_flat.h"
#include "servers/display/display_server.h"

enum PaintMenu {
	MENU_NEW,
	MENU_OPEN,
	MENU_SAVE,
	MENU_SAVE_AS,
	MENU_REVERT,
	MENU_NEW_VECTOR,

	MENU_UNDO,
	MENU_REDO,
	MENU_CUT,
	MENU_COPY,
	MENU_PASTE,
	MENU_PASTE_SYSTEM,
	MENU_DELETE,
	MENU_SELECT_ALL,
	MENU_DESELECT,
	MENU_SWAP_COLORS,

	MENU_RESIZE,
	MENU_CANVAS_SIZE,
	MENU_CROP,
	MENU_FLIP_H,
	MENU_FLIP_V,
	MENU_ROTATE_CW,
	MENU_ROTATE_CCW,
	MENU_PALETTE,

	MENU_LAYER_NEW,
	MENU_LAYER_DUPLICATE,
	MENU_LAYER_DELETE,
	MENU_LAYER_UP,
	MENU_LAYER_DOWN,
	MENU_LAYER_MERGE,
	MENU_LAYER_FLATTEN,

	MENU_INVERT,
	MENU_GREYSCALE,
	MENU_BRIGHTNESS,
	MENU_HSV,
	MENU_BLUR,
	MENU_OUTLINE,

	MENU_FIT,
	MENU_ACTUAL_SIZE,
	MENU_ZOOM_IN,
	MENU_ZOOM_OUT,
};

static const int MAX_SIDE = 16384;

// ---- adjustments ----

// Writes the adjusted pixels of p_source inside p_rect into p_into.
static void _adjust(int p_filter, const Ref<Image> &p_source, const Ref<Image> &p_into, const Rect2i &p_rect, const float *p_values, const Color &p_color) {
	const int width = p_source->get_width();
	const int height = p_source->get_height();
	const uint8_t *in = p_source->ptr();
	uint8_t *out = p_into->ptrw();

	if (p_filter == MENU_BLUR) {
		// A box blur, run across and then down, on colour weighted by alpha so
		// that transparent pixels do not darken their neighbours.
		const int radius = MAX(1, (int)p_values[0]);
		const Rect2i around = p_rect.grow(radius).intersection(Rect2i(0, 0, width, height));
		const int w = around.size.x;
		const int h = around.size.y;
		LocalVector<float> a, b;
		a.resize(w * h * 4);
		b.resize(w * h * 4);
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				const uint8_t *pixel = in + ((around.position.y + y) * width + around.position.x + x) * 4;
				float *to = a.ptr() + (y * w + x) * 4;
				const float alpha = pixel[3] / 255.0f;
				to[0] = pixel[0] * alpha;
				to[1] = pixel[1] * alpha;
				to[2] = pixel[2] * alpha;
				to[3] = pixel[3];
			}
		}
		const auto pass = [radius](const float *p_from, float *p_to, int p_lines, int p_length, int p_step, int p_line_step) {
			for (int line = 0; line < p_lines; line++) {
				const float *from = p_from + line * p_line_step;
				float *to = p_to + line * p_line_step;
				float sum[4] = {};
				for (int i = -radius; i <= radius; i++) {
					const float *pixel = from + CLAMP(i, 0, p_length - 1) * p_step;
					for (int c = 0; c < 4; c++) {
						sum[c] += pixel[c];
					}
				}
				for (int i = 0; i < p_length; i++) {
					for (int c = 0; c < 4; c++) {
						to[i * p_step + c] = sum[c] / (radius * 2 + 1);
						sum[c] += from[MIN(i + radius + 1, p_length - 1) * p_step + c] - from[MAX(i - radius, 0) * p_step + c];
					}
				}
			}
		};
		pass(a.ptr(), b.ptr(), h, w, 4, w * 4);
		pass(b.ptr(), a.ptr(), w, h, w * 4, 4);
		for (int y = p_rect.position.y; y < p_rect.get_end().y; y++) {
			for (int x = p_rect.position.x; x < p_rect.get_end().x; x++) {
				const float *from = a.ptr() + ((y - around.position.y) * w + x - around.position.x) * 4;
				uint8_t *to = out + (y * width + x) * 4;
				const float alpha = from[3] / 255.0f;
				for (int c = 0; c < 3; c++) {
					to[c] = alpha > 0 ? CLAMP(Math::round(from[c] / alpha), 0.0f, 255.0f) : 0;
				}
				to[3] = CLAMP(Math::round(from[3]), 0.0f, 255.0f);
			}
		}
		return;
	}

	for (int y = p_rect.position.y; y < p_rect.get_end().y; y++) {
		for (int x = p_rect.position.x; x < p_rect.get_end().x; x++) {
			const uint8_t *from = in + (y * width + x) * 4;
			uint8_t *to = out + (y * width + x) * 4;
			memcpy(to, from, 4);

			if (p_filter == MENU_OUTLINE) {
				// Colour the empty pixels that touch the drawing.
				if (from[3] == 0) {
					const bool touching = (x > 0 && from[-1] > 0) || (x < width - 1 && from[7] > 0) || (y > 0 && from[3 - width * 4] > 0) || (y < height - 1 && from[3 + width * 4] > 0);
					if (touching) {
						to[0] = p_color.get_r8();
						to[1] = p_color.get_g8();
						to[2] = p_color.get_b8();
						to[3] = p_color.get_a8();
					}
				}
				continue;
			}
			if (p_filter == MENU_INVERT) {
				for (int c = 0; c < 3; c++) {
					to[c] = 255 - from[c];
				}
			} else if (p_filter == MENU_GREYSCALE) {
				to[0] = to[1] = to[2] = Math::round(from[0] * 0.299f + from[1] * 0.587f + from[2] * 0.114f);
			} else if (p_filter == MENU_BRIGHTNESS) {
				const float contrast = 1.0f + p_values[1] / 100.0f;
				for (int c = 0; c < 3; c++) {
					to[c] = CLAMP(Math::round((from[c] - 128) * contrast + 128 + p_values[0] * 2.55f), 0.0f, 255.0f);
				}
			} else if (p_filter == MENU_HSV) {
				const Color colour = Color::from_rgba8(from[0], from[1], from[2], from[3]);
				const float hue = Math::fposmod(colour.get_h() + p_values[0] / 360.0f, 1.0f);
				const float saturation = CLAMP(colour.get_s() * (1.0f + p_values[1] / 100.0f), 0.0f, 1.0f);
				const float value = CLAMP(colour.get_v() * (1.0f + p_values[2] / 100.0f), 0.0f, 1.0f);
				const Color changed = Color::from_hsv(hue, saturation, value);
				to[0] = changed.get_r8();
				to[1] = changed.get_g8();
				to[2] = changed.get_b8();
			}
		}
	}
}

// ---- building the window ----

static void _make_icon_button(Button *p_button, const String &p_name, const String &p_tooltip) {
	p_button->set_tooltip_text(p_name + ": " + p_tooltip);
	p_button->set_accessibility_name(p_name);
	p_button->set_icon_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	// The theme tints the icon of a pressed button; the frame already shows that.
	for (const char *color : { "icon_normal_color", "icon_hover_color", "icon_pressed_color", "icon_hover_pressed_color", "icon_focus_color" }) {
		p_button->add_theme_color_override(color, Color(1, 1, 1));
	}
}

Button *PaintEditor::_add_tool(Node *p_parent, PaintTool p_tool, const String &p_text, const String &p_tooltip, const Ref<ButtonGroup> &p_group) {
	Button *button = memnew(Button);
	_make_icon_button(button, p_text, p_tooltip);
	button->set_toggle_mode(true);
	button->set_button_group(p_group);
	button->set_focus_mode(FOCUS_NONE);
	button->connect(SceneStringName(pressed), callable_mp(this, &PaintEditor::_tool_chosen).bind(int(p_tool)));
	p_parent->add_child(button);
	tool_buttons[p_tool] = button;
	return button;
}

SpinBox *PaintEditor::_add_number(Node *p_parent, const String &p_label, double p_min, double p_max, double p_value) {
	Label *label = memnew(Label(p_label));
	p_parent->add_child(label);
	SpinBox *box = memnew(SpinBox);
	box->set_min(p_min);
	box->set_max(p_max);
	box->set_step(1);
	box->set_value(p_value);
	p_parent->add_child(box);
	return box;
}

CheckBox *PaintEditor::_add_check(Node *p_parent, const String &p_label, bool p_pressed, const String &p_tooltip) {
	CheckBox *box = memnew(CheckBox);
	box->set_text(p_label);
	box->set_tooltip_text(p_tooltip);
	box->set_pressed(p_pressed);
	box->set_focus_mode(FOCUS_NONE);
	p_parent->add_child(box);
	return box;
}

MenuButton *PaintEditor::_add_menu(Node *p_parent, const String &p_text) {
	MenuButton *menu = memnew(MenuButton);
	menu->set_text(p_text);
	menu->set_switch_on_hover(true);
	menu->set_flat(false);
	menu->set_theme_type_variation("FlatMenuButton");
	menu->get_popup()->connect(SceneStringName(id_pressed), callable_mp(this, &PaintEditor::_menu));
	p_parent->add_child(menu);
	return menu;
}

void PaintEditor::_add_swatch(const Color &p_color) {
	Button *swatch = memnew(Button);
	swatch->set_custom_minimum_size(Size2(20, 20) * EDSCALE);
	swatch->set_h_size_flags(SIZE_EXPAND_FILL);
	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_bg_color(p_color);
	box->set_border_width_all(1);
	box->set_border_color(Color(0, 0, 0, 0.6));
	for (const char *state : { "normal", "hover", "pressed", "focus" }) {
		swatch->add_theme_style_override(state, box);
	}
	swatch->set_focus_mode(FOCUS_NONE);
	swatch->set_button_mask(MouseButtonMask::LEFT | MouseButtonMask::RIGHT);
	swatch->set_action_mode(BaseButton::ACTION_MODE_BUTTON_PRESS);
	swatch->set_tooltip_text(vformat("#%s\nClick: foreground. Right-click: background.", p_color.to_html(p_color.a < 1)));
	swatch->connect(SceneStringName(pressed), callable_mp(this, &PaintEditor::_swatch_pressed).bind(p_color));
	palette->add_child(swatch);
}

PaintEditor::PaintEditor() {
	set_name("Paint");
	set_v_size_flags(SIZE_EXPAND_FILL);

	// Menus.
	HBoxContainer *bar = memnew(HBoxContainer);
	add_child(bar);

	PopupMenu *menu = _add_menu(bar, "File")->get_popup();
	menu->add_item("New...", MENU_NEW);
	menu->add_item("New Vector Picture...", MENU_NEW_VECTOR);
	menu->add_item("Open...", MENU_OPEN);
	menu->add_item("Save", MENU_SAVE);
	menu->add_item("Save As...", MENU_SAVE_AS);
	menu->add_separator();
	menu->add_item("Revert", MENU_REVERT);

	menu = _add_menu(bar, "Edit")->get_popup();
	menu->add_item("Undo (Ctrl+Z)", MENU_UNDO);
	menu->add_item("Redo (Ctrl+Shift+Z)", MENU_REDO);
	menu->add_separator();
	menu->add_item("Cut (Ctrl+X)", MENU_CUT);
	menu->add_item("Copy (Ctrl+C)", MENU_COPY);
	menu->add_item("Paste (Ctrl+V)", MENU_PASTE);
	menu->add_item("Paste From the System Clipboard", MENU_PASTE_SYSTEM);
	menu->add_item("Delete (Del)", MENU_DELETE);
	menu->add_separator();
	menu->add_item("Select All (Ctrl+A)", MENU_SELECT_ALL);
	menu->add_item("Select Nothing (Esc)", MENU_DESELECT);
	menu->add_item("Swap Colours (X)", MENU_SWAP_COLORS);

	menu = _add_menu(bar, "Image")->get_popup();
	menu->add_item("Scale Picture...", MENU_RESIZE);
	menu->add_item("Canvas Size...", MENU_CANVAS_SIZE);
	menu->add_item("Crop to Selection", MENU_CROP);
	menu->add_separator();
	menu->add_item("Flip Horizontally", MENU_FLIP_H);
	menu->add_item("Flip Vertically", MENU_FLIP_V);
	menu->add_item("Rotate Clockwise", MENU_ROTATE_CW);
	menu->add_item("Rotate Anticlockwise", MENU_ROTATE_CCW);
	menu->add_separator();
	menu->add_item("Palette From This Picture", MENU_PALETTE);

	menu = _add_menu(bar, "Layer")->get_popup();
	menu->add_item("New Layer", MENU_LAYER_NEW);
	menu->add_item("Duplicate", MENU_LAYER_DUPLICATE);
	menu->add_item("Delete", MENU_LAYER_DELETE);
	menu->add_separator();
	menu->add_item("Move Up", MENU_LAYER_UP);
	menu->add_item("Move Down", MENU_LAYER_DOWN);
	menu->add_item("Merge Down", MENU_LAYER_MERGE);
	menu->add_item("Flatten All", MENU_LAYER_FLATTEN);

	menu = _add_menu(bar, "Adjust")->get_popup();
	menu->add_item("Invert", MENU_INVERT);
	menu->add_item("Greyscale", MENU_GREYSCALE);
	menu->add_item("Brightness and Contrast...", MENU_BRIGHTNESS);
	menu->add_item("Hue, Saturation and Value...", MENU_HSV);
	menu->add_item("Blur...", MENU_BLUR);
	menu->add_item("Outline in the Foreground Colour", MENU_OUTLINE);

	menu = _add_menu(bar, "View")->get_popup();
	menu->add_item("Fit (Home)", MENU_FIT);
	menu->add_item("Actual Size", MENU_ACTUAL_SIZE);
	menu->add_item("Zoom In", MENU_ZOOM_IN);
	menu->add_item("Zoom Out", MENU_ZOOM_OUT);

	bar->add_child(memnew(VSeparator));
	title = memnew(Label);
	title->set_h_size_flags(SIZE_EXPAND_FILL);
	title->set_clip_text(true);
	bar->add_child(title);
	zoom_label = memnew(Label);
	bar->add_child(zoom_label);

	// Tool options.
	HBoxContainer *options = memnew(HBoxContainer);
	add_child(options);
	size_box = _add_number(options, "Size", 1, 512, 1);
	size_box->set_tooltip_text("[ and ] make it smaller and larger.");
	opacity_box = _add_number(options, "Opacity", 1, 100, 100);
	hardness_box = _add_number(options, "Hardness", 0, 100, 70);
	tolerance_box = _add_number(options, "Tolerance", 0, 255, 0);
	filled_box = _add_check(options, "Filled", false, "Rectangles and ellipses are filled.");
	contiguous_box = _add_check(options, "Connected", true, "Fill stops at other colours. Off: every matching pixel.");

	// The things game art needs.
	HBoxContainer *aids = memnew(HBoxContainer);
	add_child(aids);
	CheckBox *check = _add_check(aids, "Pixel Grid", true, "Shown when zoomed in far enough.");
	check->set_name("PixelGrid");
	check->connect(SceneStringName(toggled), callable_mp((CanvasItem *)this, &CanvasItem::queue_redraw).unbind(1));
	CheckBox *mirror_x = _add_check(aids, "Mirror X", false, "Draw both halves at once, left and right.");
	CheckBox *mirror_y = _add_check(aids, "Mirror Y", false, "Draw both halves at once, top and bottom.");
	CheckBox *seamless = _add_check(aids, "Seamless", false, "For tiling textures: strokes wrap around the edges and the picture repeats around itself.");
	aids->add_child(memnew(VSeparator));
	cell_width = _add_number(aids, "Sprite Cell", 0, 4096, 0);
	cell_width->set_tooltip_text("Width of one frame of a sprite sheet. 0: no cells.");
	cell_height = _add_number(aids, "x", 0, 4096, 0);
	cell_height->set_tooltip_text("Height of one frame of a sprite sheet. 0: no cells.");

	// Tools and colours, canvas, layers.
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
	_add_tool(toolbox, PAINT_PENCIL, "Pencil", "Hard pixels (P)", group)->set_pressed(true);
	_add_tool(toolbox, PAINT_BRUSH, "Brush", "Soft edges (B)", group);
	_add_tool(toolbox, PAINT_ERASER, "Eraser", "E", group);
	_add_tool(toolbox, PAINT_FILL, "Fill", "G", group);
	_add_tool(toolbox, PAINT_PICKER, "Pick", "Take a colour from the picture (I)", group);
	_add_tool(toolbox, PAINT_LINE, "Line", "L. Shift keeps to 45 degree steps.", group);
	_add_tool(toolbox, PAINT_RECTANGLE, "Rectangle", "R. Shift makes a square.", group);
	_add_tool(toolbox, PAINT_ELLIPSE, "Ellipse", "O. Shift makes a circle.", group);
	_add_tool(toolbox, PAINT_SELECT, "Select", "M. Drawing stays inside the selection.", group);
	_add_tool(toolbox, PAINT_MOVE, "Move", "Move the selection, or the whole layer (V)", group);

	tools->add_child(memnew(HSeparator));
	HBoxContainer *colors = memnew(HBoxContainer);
	tools->add_child(colors);
	foreground = memnew(ColorPickerButton);
	background = memnew(ColorPickerButton);
	for (ColorPickerButton *picker : { foreground, background }) {
		picker->set_custom_minimum_size(Size2(40, 40) * EDSCALE);
		picker->set_focus_mode(FOCUS_NONE);
		picker->set_h_size_flags(SIZE_EXPAND_FILL);
		colors->add_child(picker);
	}
	foreground->set_tooltip_text("Foreground: the left button paints with it.");
	background->set_tooltip_text("Background: the right button paints with it.");
	palette = memnew(GridContainer);
	palette->set_columns(4);
	tools->add_child(palette);
	const char *starting[] = { "000000", "ffffff", "7f7f7f", "c3c3c3", "880015", "ed1c24", "ff7f27", "fff200",
		"22b14c", "b5e61d", "00a2e8", "99d9ea", "3f48cc", "a349a4", "b97a57", "ffaec9" };
	for (const char *color : starting) {
		_add_swatch(Color::html(color));
	}

	HSplitContainer *split = memnew(HSplitContainer);
	split->set_h_size_flags(SIZE_EXPAND_FILL);
	middle->add_child(split);
	canvas = memnew(PaintCanvas);
	canvas->set_document(&document);
	split->add_child(canvas);

	VBoxContainer *side = memnew(VBoxContainer);
	side->set_custom_minimum_size(Size2(220, 0) * EDSCALE);
	split->add_child(side);
	side->add_child(memnew(Label("Layers")));
	layer_list = memnew(ItemList);
	layer_list->set_v_size_flags(SIZE_EXPAND_FILL);
	layer_list->set_focus_mode(FOCUS_NONE);
	layer_list->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	side->add_child(layer_list);

	HBoxContainer *layer_buttons = memnew(HBoxContainer);
	side->add_child(layer_buttons);
	const struct {
		const char *icon;
		const char *tooltip;
		int id;
	} actions[] = { { "Add", "New layer", MENU_LAYER_NEW }, { "Duplicate", "Duplicate layer", MENU_LAYER_DUPLICATE }, { "Remove", "Delete layer", MENU_LAYER_DELETE },
		{ "MoveUp", "Move layer up", MENU_LAYER_UP }, { "MoveDown", "Move layer down", MENU_LAYER_DOWN } };
	for (const auto &action : actions) {
		Button *button = memnew(Button);
		button->set_tooltip_text(action.tooltip);
		button->set_accessibility_name(action.tooltip);
		button->set_focus_mode(FOCUS_NONE);
		layer_icons.push_back({ button, action.icon });
		button->connect(SceneStringName(pressed), callable_mp(this, &PaintEditor::_menu).bind(action.id));
		layer_buttons->add_child(button);
	}

	layer_visible = _add_check(side, "Visible", true);
	HBoxContainer *layer_options = memnew(HBoxContainer);
	side->add_child(layer_options);
	layer_opacity = _add_number(layer_options, "Opacity", 0, 100, 100);
	layer_blend = memnew(OptionButton);
	for (int i = 0; i < PAINT_BLEND_MAX; i++) {
		layer_blend->add_item(paint_blend_name(i), i);
	}
	layer_blend->set_focus_mode(FOCUS_NONE);
	side->add_child(layer_blend);

	side->add_child(memnew(HSeparator));
	side->add_child(memnew(Label("Preview")));
	preview = memnew(PaintPreview);
	preview->setup(&document, &canvas->settings);
	side->add_child(preview);
	HBoxContainer *speed = memnew(HBoxContainer);
	side->add_child(speed);
	SpinBox *fps = _add_number(speed, "Frames a second", 1, 60, 8);

	// Wiring.
	for (SpinBox *box : { size_box, opacity_box, hardness_box, tolerance_box, cell_width, cell_height, fps }) {
		box->connect(SceneStringName(value_changed), callable_mp(this, &PaintEditor::_options_changed));
	}
	for (CheckBox *box : { filled_box, contiguous_box, check, mirror_x, mirror_y, seamless }) {
		box->connect(SceneStringName(toggled), callable_mp(this, &PaintEditor::_options_changed).unbind(1).bind(0));
	}
	// The preview speed and the checks are read back by name of what they set.
	set_meta("_fps", fps);
	set_meta("_grid", check);
	set_meta("_mirror_x", mirror_x);
	set_meta("_mirror_y", mirror_y);
	set_meta("_seamless", seamless);

	foreground->connect("color_changed", callable_mp(this, &PaintEditor::_colors_changed));
	background->connect("color_changed", callable_mp(this, &PaintEditor::_colors_changed));
	layer_list->connect(SceneStringName(item_selected), callable_mp(this, &PaintEditor::_layer_selected));
	layer_visible->connect(SceneStringName(toggled), callable_mp(this, &PaintEditor::_layer_properties_changed).unbind(1).bind(0));
	layer_opacity->connect(SceneStringName(value_changed), callable_mp(this, &PaintEditor::_layer_properties_changed));
	layer_blend->connect(SceneStringName(item_selected), callable_mp(this, &PaintEditor::_layer_properties_changed));

	canvas->connect("picture_edited", callable_mp(this, &PaintEditor::_picture_edited));
	canvas->connect("color_picked", callable_mp(this, &PaintEditor::_color_picked));
	canvas->connect("view_changed", callable_mp(this, &PaintEditor::_view_changed));
	canvas->connect("tool_requested", callable_mp(this, &PaintEditor::_tool_chosen));
	canvas->connect("size_requested", callable_mp(this, &PaintEditor::_size_requested));
	canvas->connect("command_requested", callable_mp(this, &PaintEditor::_command));
	canvas->connect("file_dropped", callable_mp(this, &PaintEditor::open));

	_build_dialogs();

	document.create(Size2i(64, 64), Color(0, 0, 0, 0));
	canvas->picture_changed(true);
	_update_colors();
	_update_layers();
	_update_title();
}

void PaintEditor::_build_dialogs() {
	file_dialog = memnew(EditorFileDialog);
	file_dialog->connect("file_selected", callable_mp(this, &PaintEditor::_file_chosen));
	add_child(file_dialog);

	discard_dialog = memnew(ConfirmationDialog);
	discard_dialog->set_text("The picture has changes that are not saved. Throw them away?");
	discard_dialog->set_ok_button_text("Throw Away");
	discard_dialog->connect(SceneStringName(confirmed), callable_mp(this, &PaintEditor::_discard_confirmed));
	add_child(discard_dialog);

	new_dialog = memnew(ConfirmationDialog);
	new_dialog->set_title("New Picture");
	VBoxContainer *box = memnew(VBoxContainer);
	new_dialog->add_child(box);
	new_width = _add_number(box, "Width", 1, MAX_SIDE, 64);
	new_height = _add_number(box, "Height", 1, MAX_SIDE, 64);
	new_white = _add_check(box, "White background", false, "Off: transparent.");
	new_dialog->connect(SceneStringName(confirmed), callable_mp(this, &PaintEditor::_new_confirmed));
	add_child(new_dialog);

	size_dialog = memnew(ConfirmationDialog);
	box = memnew(VBoxContainer);
	size_dialog->add_child(box);
	size_width = _add_number(box, "Width", 1, MAX_SIDE, 64);
	size_height = _add_number(box, "Height", 1, MAX_SIDE, 64);
	size_option = _add_check(box, "", false);
	size_dialog->connect(SceneStringName(confirmed), callable_mp(this, &PaintEditor::_size_confirmed));
	add_child(size_dialog);

	filter_dialog = memnew(ConfirmationDialog);
	box = memnew(VBoxContainer);
	box->set_custom_minimum_size(Size2(320, 0) * EDSCALE);
	filter_dialog->add_child(box);
	for (int i = 0; i < 3; i++) {
		filter_labels[i] = memnew(Label);
		box->add_child(filter_labels[i]);
		filter_sliders[i] = memnew(HSlider);
		filter_sliders[i]->set_step(1);
		filter_sliders[i]->connect(SceneStringName(value_changed), callable_mp(this, &PaintEditor::_filter_changed));
		box->add_child(filter_sliders[i]);
	}
	filter_dialog->connect(SceneStringName(confirmed), callable_mp(this, &PaintEditor::_filter_confirmed));
	filter_dialog->connect("canceled", callable_mp(this, &PaintEditor::_filter_canceled));
	add_child(filter_dialog);

	message = memnew(AcceptDialog);
	add_child(message);
}

void PaintEditor::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		// In the order of PaintTool.
		static const char *tool_icons[PAINT_TOOL_MAX] = { "PaintPencil", "PaintBrush", "PaintEraser", "PaintFill", "PaintPick",
			"PaintLine", "PaintRectangle", "PaintEllipse", "PaintSelect", "PaintMove" };
		for (int i = 0; i < PAINT_TOOL_MAX; i++) {
			tool_buttons[i]->set_button_icon(get_editor_theme_icon(tool_icons[i]));
		}
		for (const Pair<Button *, const char *> &layer : layer_icons) {
			layer.first->set_button_icon(get_editor_theme_icon(layer.second));
		}
	}
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && is_visible_in_tree()) {
		callable_mp((Control *)canvas, &Control::grab_focus).call_deferred(false);
	}
}

// ---- keeping the window in step ----

void PaintEditor::_update_title() {
	const String name = path.is_empty() ? String("Untitled") : path;
	title->set_text(vformat("%s%s   %d x %d", name, document.is_modified() ? " (*)" : "", document.size.x, document.size.y));
	title->set_tooltip_text(name);
}

void PaintEditor::_view_changed() {
	zoom_label->set_text(vformat("%d%%", (int)Math::round(canvas->get_zoom() * 100)));
}

void PaintEditor::_update_layers() {
	updating = true;
	layer_list->clear();
	// The top layer first.
	for (int i = document.layers.size() - 1; i >= 0; i--) {
		const PaintLayer &layer = document.layers[i];
		layer_list->add_item(layer.visible ? layer.name : layer.name + " (hidden)");
	}
	if (document.has_layer()) {
		const PaintLayer &layer = document.layers[document.active];
		layer_list->select(document.layers.size() - 1 - document.active);
		layer_visible->set_pressed(layer.visible);
		layer_opacity->set_value(Math::round(layer.opacity * 100));
		layer_blend->select(layer.blend);
	}
	updating = false;
}

void PaintEditor::_update_colors() {
	foreground->set_pick_color(canvas->settings.foreground);
	background->set_pick_color(canvas->settings.background);
}

void PaintEditor::_picture_edited() {
	_update_title();
}

void PaintEditor::_structure_done(bool p_size_changed) {
	canvas->picture_changed(p_size_changed);
	_update_layers();
	_update_title();
}

// ---- tools and colours ----

void PaintEditor::_tool_chosen(int p_tool) {
	canvas->settings.tool = PaintTool(p_tool);
	tool_buttons[p_tool]->set_pressed(true);
	canvas->queue_redraw();
}

void PaintEditor::_options_changed(double p_unused) {
	PaintSettings &settings = canvas->settings;
	settings.size = size_box->get_value();
	settings.opacity = opacity_box->get_value() / 100.0;
	settings.hardness = hardness_box->get_value() / 100.0;
	settings.tolerance = tolerance_box->get_value();
	settings.filled = filled_box->is_pressed();
	settings.contiguous = contiguous_box->is_pressed();
	settings.cell = Size2i(cell_width->get_value(), cell_height->get_value());
	settings.pixel_grid = Object::cast_to<CheckBox>(get_meta("_grid"))->is_pressed();
	settings.mirror_x = Object::cast_to<CheckBox>(get_meta("_mirror_x"))->is_pressed();
	settings.mirror_y = Object::cast_to<CheckBox>(get_meta("_mirror_y"))->is_pressed();
	settings.seamless = Object::cast_to<CheckBox>(get_meta("_seamless"))->is_pressed();
	preview->frames_per_second = Object::cast_to<SpinBox>(get_meta("_fps"))->get_value();
	canvas->queue_redraw();
}

void PaintEditor::_size_requested(int p_change) {
	const int current = size_box->get_value();
	// Bigger steps once the brush is big.
	size_box->set_value(current + p_change * MAX(1, current / 8));
}

void PaintEditor::_colors_changed(const Color &p_unused) {
	canvas->settings.foreground = foreground->get_pick_color();
	canvas->settings.background = background->get_pick_color();
}

void PaintEditor::_color_picked() {
	_update_colors();
}

void PaintEditor::_swatch_pressed(const Color &p_color) {
	if (Input::get_singleton()->is_mouse_button_pressed(MouseButton::RIGHT)) {
		canvas->settings.background = p_color;
	} else {
		canvas->settings.foreground = p_color;
	}
	_update_colors();
}

void PaintEditor::_palette_from_picture() {
	const Ref<Image> flat = document.flatten();
	const uint8_t *pixels = flat->ptr();
	HashSet<uint32_t> seen;
	Vector<Color> colors;
	for (int i = 0; i < document.size.x * document.size.y && colors.size() < 64; i++) {
		const uint8_t *pixel = pixels + i * 4;
		const uint32_t key = (pixel[0] << 16) | (pixel[1] << 8) | pixel[2];
		if (pixel[3] == 255 && !seen.has(key)) {
			seen.insert(key);
			colors.push_back(Color::from_rgba8(pixel[0], pixel[1], pixel[2], 255));
		}
	}
	if (colors.is_empty()) {
		return;
	}
	while (palette->get_child_count() > 0) {
		Node *swatch = palette->get_child(0);
		palette->remove_child(swatch);
		swatch->queue_free();
	}
	for (const Color &color : colors) {
		_add_swatch(color);
	}
}

// ---- layers ----

void PaintEditor::_layer_selected(int p_index) {
	if (!updating) {
		document.active = document.layers.size() - 1 - p_index;
		_update_layers();
	}
}

void PaintEditor::_layer_properties_changed(double p_unused) {
	if (updating || !document.has_layer()) {
		return;
	}
	document.begin_structure();
	PaintLayer &layer = document.layers.write[document.active];
	layer.visible = layer_visible->is_pressed();
	layer.opacity = layer_opacity->get_value() / 100.0;
	layer.blend = PaintBlend(layer_blend->get_selected());
	document.end_structure(vformat("properties %d", document.active));
	_structure_done();
}

void PaintEditor::_layer_action(int p_id) {
	if (!document.has_layer()) {
		return;
	}
	const int active = document.active;
	if ((p_id == MENU_LAYER_DELETE && document.layers.size() < 2) || (p_id == MENU_LAYER_UP && active == document.layers.size() - 1) || ((p_id == MENU_LAYER_DOWN || p_id == MENU_LAYER_MERGE) && active == 0) || (p_id == MENU_LAYER_FLATTEN && document.layers.size() < 2)) {
		return;
	}

	document.begin_structure();
	if (p_id == MENU_LAYER_NEW) {
		PaintLayer layer;
		layer.name = document.unused_layer_name("Layer");
		layer.image = PaintDocument::blank(document.size);
		document.layers.insert(active + 1, layer);
		document.active++;
	} else if (p_id == MENU_LAYER_DUPLICATE) {
		PaintLayer layer = document.layers[active];
		layer.name = document.unused_layer_name(layer.name + " copy");
		layer.image = PaintDocument::copy_of(layer.image);
		document.layers.insert(active + 1, layer);
		document.active++;
	} else if (p_id == MENU_LAYER_DELETE) {
		document.layers.remove_at(active);
		document.active = MAX(0, active - 1);
	} else if (p_id == MENU_LAYER_UP || p_id == MENU_LAYER_DOWN) {
		const int other = p_id == MENU_LAYER_UP ? active + 1 : active - 1;
		SWAP(document.layers.write[active], document.layers.write[other]);
		document.active = other;
	} else if (p_id == MENU_LAYER_MERGE) {
		// The upper layer is blended onto the lower one, which keeps its mode.
		PaintDocument pair;
		pair.size = document.size;
		pair.layers.push_back(document.layers[active - 1]);
		pair.layers.push_back(document.layers[active]);
		const PaintBlend under = pair.layers[0].blend;
		pair.layers.write[0].blend = PAINT_NORMAL;
		PaintLayer merged = document.layers[active - 1];
		merged.image = pair.flatten();
		merged.blend = under;
		merged.opacity = 1.0;
		merged.visible = true;
		document.layers.write[active - 1] = merged;
		document.layers.remove_at(active);
		document.active = active - 1;
	} else if (p_id == MENU_LAYER_FLATTEN) {
		PaintLayer flat;
		flat.name = "Background";
		flat.image = document.flatten();
		document.layers.clear();
		document.layers.push_back(flat);
		document.active = 0;
	}
	document.end_structure();
	_structure_done();
}

// ---- the whole picture ----

void PaintEditor::_image_action(int p_id) {
	if (p_id == MENU_CROP && !canvas->has_selection()) {
		_show_message("Select the part to keep first (M).");
		return;
	}
	const Rect2i selection = canvas->get_selection();
	const bool rotates = p_id == MENU_ROTATE_CW || p_id == MENU_ROTATE_CCW;

	document.begin_structure();
	for (int i = 0; i < document.layers.size(); i++) {
		PaintLayer &layer = document.layers.write[i];
		Ref<Image> image;
		if (p_id == MENU_CROP) {
			image = layer.image->get_region(selection);
		} else {
			image = PaintDocument::copy_of(layer.image);
			if (p_id == MENU_FLIP_H) {
				image->flip_x();
			} else if (p_id == MENU_FLIP_V) {
				image->flip_y();
			} else if (rotates) {
				image->rotate_90(p_id == MENU_ROTATE_CW ? CLOCKWISE : COUNTERCLOCKWISE);
			}
		}
		layer.image = image;
	}
	document.size = document.layers[0].image->get_size();
	document.end_structure();
	_structure_done(rotates || p_id == MENU_CROP);
}

void PaintEditor::_ask_size(bool p_scale) {
	size_scales = p_scale;
	size_dialog->set_title(p_scale ? "Scale Picture" : "Canvas Size");
	size_option->set_text(p_scale ? "Smooth (off keeps hard pixels)" : "Keep the picture in the middle");
	size_option->set_pressed(false);
	size_width->set_value(document.size.x);
	size_height->set_value(document.size.y);
	size_dialog->popup_centered();
}

void PaintEditor::_size_confirmed() {
	const Size2i size(size_width->get_value(), size_height->get_value());
	if (size == document.size) {
		return;
	}
	const Point2i offset = size_option->is_pressed() ? (size - document.size) / 2 : Point2i();
	document.begin_structure();
	for (int i = 0; i < document.layers.size(); i++) {
		PaintLayer &layer = document.layers.write[i];
		if (size_scales) {
			Ref<Image> image = PaintDocument::copy_of(layer.image);
			image->resize(size.x, size.y, size_option->is_pressed() ? Image::INTERPOLATE_CUBIC : Image::INTERPOLATE_NEAREST);
			layer.image = image;
		} else {
			const Ref<Image> image = PaintDocument::blank(size);
			image->blit_rect(layer.image, Rect2i(Point2i(), layer.image->get_size()), offset);
			layer.image = image;
		}
	}
	document.size = size;
	document.end_structure();
	_structure_done(true);
}

void PaintEditor::_start_filter(int p_filter) {
	if (!document.has_layer()) {
		return;
	}
	filter = p_filter;
	filter_rect = canvas->target_rect();

	if (filter == MENU_INVERT || filter == MENU_GREYSCALE || filter == MENU_OUTLINE) {
		const float none[3] = {};
		document.begin_pixels();
		_adjust(filter, document.get_snapshot(), document.layer_image(), filter_rect, none, canvas->settings.foreground);
		document.end_pixels(filter_rect);
		canvas->invalidate(filter_rect);
		_update_title();
		return;
	}

	const char *names[3] = {};
	int low = -100;
	int high = 100;
	if (filter == MENU_BRIGHTNESS) {
		filter_dialog->set_title("Brightness and Contrast");
		names[0] = "Brightness";
		names[1] = "Contrast";
	} else if (filter == MENU_HSV) {
		filter_dialog->set_title("Hue, Saturation and Value");
		names[0] = "Hue";
		names[1] = "Saturation";
		names[2] = "Value";
	} else {
		filter_dialog->set_title("Blur");
		names[0] = "Radius";
		low = 1;
		high = 32;
	}
	document.begin_pixels();
	for (int i = 0; i < 3; i++) {
		filter_labels[i]->set_visible(names[i] != nullptr);
		filter_sliders[i]->set_visible(names[i] != nullptr);
		if (names[i]) {
			filter_labels[i]->set_text(names[i]);
			const int range = filter == MENU_HSV && i == 0 ? 180 : high;
			filter_sliders[i]->set_min(filter == MENU_HSV && i == 0 ? -180 : low);
			filter_sliders[i]->set_max(range);
			filter_sliders[i]->set_value_no_signal(filter == MENU_BLUR ? 2 : 0);
		}
	}
	filtering = true;
	_filter_changed();
	filter_dialog->popup_centered();
}

void PaintEditor::_filter_changed(double p_unused) {
	if (!filtering) {
		return;
	}
	const float values[3] = { (float)filter_sliders[0]->get_value(), (float)filter_sliders[1]->get_value(), (float)filter_sliders[2]->get_value() };
	_adjust(filter, document.get_snapshot(), document.layer_image(), filter_rect, values, canvas->settings.foreground);
	canvas->invalidate(filter_rect);
}

void PaintEditor::_filter_confirmed() {
	if (filtering) {
		filtering = false;
		document.end_pixels(filter_rect);
		_update_title();
	}
}

void PaintEditor::_filter_canceled() {
	if (filtering) {
		filtering = false;
		document.cancel_pixels();
		canvas->invalidate(filter_rect);
	}
}

// ---- editing ----

void PaintEditor::_undo(bool p_redo) {
	if (canvas->is_drawing()) {
		return;
	}
	const Size2i size = document.size;
	Rect2i changed;
	bool structural = false;
	if (!(p_redo ? document.redo(changed, structural) : document.undo(changed, structural))) {
		return;
	}
	if (structural) {
		_structure_done(size != document.size);
	} else {
		canvas->invalidate(changed);
		_update_title();
	}
}

// Pastes into a layer of its own, selected and ready to be moved.
void PaintEditor::_paste(const Ref<Image> &p_image, const Point2i &p_position) {
	if (p_image.is_null() || p_image->is_empty()) {
		return;
	}
	const Ref<Image> pasted = PaintDocument::copy_of(p_image);
	pasted->convert(Image::FORMAT_RGBA8);
	const Point2i position = p_position.clamp(Point2i(), (document.size - pasted->get_size()).maxi(0));

	document.begin_structure();
	PaintLayer layer;
	layer.name = document.unused_layer_name("Pasted");
	layer.image = PaintDocument::blank(document.size);
	layer.image->blit_rect(pasted, Rect2i(Point2i(), pasted->get_size()), position);
	document.layers.insert(document.active + 1, layer);
	document.active++;
	document.end_structure();
	_structure_done();
	canvas->set_selection(Rect2i(position, pasted->get_size()));
	_tool_chosen(PAINT_MOVE);
}

void PaintEditor::_command(int p_command) {
	static const int menu_for[] = { MENU_UNDO, MENU_REDO, MENU_SAVE, MENU_COPY, MENU_CUT, MENU_PASTE, MENU_DELETE, MENU_SELECT_ALL, MENU_DESELECT, MENU_SWAP_COLORS };
	ERR_FAIL_INDEX(p_command, int(sizeof(menu_for) / sizeof(menu_for[0])));
	_menu(menu_for[p_command]);
}

void PaintEditor::_menu(int p_id) {
	switch (p_id) {
		case MENU_NEW:
			new_picture();
			break;
		case MENU_NEW_VECTOR:
			new_vector.call();
			break;
		case MENU_OPEN:
			_ask_discard(callable_mp(this, &PaintEditor::_show_file_dialog).bind(false));
			break;
		case MENU_SAVE:
			_save();
			break;
		case MENU_SAVE_AS:
			_show_file_dialog(true);
			break;
		case MENU_REVERT:
			if (!path.is_empty()) {
				_ask_discard(callable_mp(this, &PaintEditor::_load).bind(path));
			}
			break;
		case MENU_UNDO:
			_undo(false);
			break;
		case MENU_REDO:
			_undo(true);
			break;
		case MENU_CUT:
			canvas->copy();
			canvas->delete_selected();
			break;
		case MENU_COPY:
			canvas->copy();
			break;
		case MENU_PASTE:
			if (canvas->get_clipboard().is_valid()) {
				_paste(canvas->get_clipboard(), canvas->get_clipboard_position());
			} else {
				_menu(MENU_PASTE_SYSTEM);
			}
			break;
		case MENU_PASTE_SYSTEM:
			if (DisplayServer::get_singleton()->clipboard_has_image()) {
				_paste(DisplayServer::get_singleton()->clipboard_get_image(), Point2i());
			}
			break;
		case MENU_DELETE:
			canvas->delete_selected();
			break;
		case MENU_SELECT_ALL:
			canvas->set_selection(document.bounds());
			break;
		case MENU_DESELECT:
			canvas->set_selection(Rect2i());
			break;
		case MENU_SWAP_COLORS:
			SWAP(canvas->settings.foreground, canvas->settings.background);
			_update_colors();
			break;
		case MENU_RESIZE:
			_ask_size(true);
			break;
		case MENU_CANVAS_SIZE:
			_ask_size(false);
			break;
		case MENU_CROP:
		case MENU_FLIP_H:
		case MENU_FLIP_V:
		case MENU_ROTATE_CW:
		case MENU_ROTATE_CCW:
			_image_action(p_id);
			break;
		case MENU_PALETTE:
			_palette_from_picture();
			break;
		case MENU_LAYER_NEW:
		case MENU_LAYER_DUPLICATE:
		case MENU_LAYER_DELETE:
		case MENU_LAYER_UP:
		case MENU_LAYER_DOWN:
		case MENU_LAYER_MERGE:
		case MENU_LAYER_FLATTEN:
			_layer_action(p_id);
			break;
		case MENU_INVERT:
		case MENU_GREYSCALE:
		case MENU_BRIGHTNESS:
		case MENU_HSV:
		case MENU_BLUR:
		case MENU_OUTLINE:
			_start_filter(p_id);
			break;
		case MENU_FIT:
			canvas->fit();
			break;
		case MENU_ACTUAL_SIZE:
			canvas->zoom_to(1.0);
			break;
		case MENU_ZOOM_IN:
			canvas->zoom_by(1.5, canvas->get_size() / 2);
			break;
		case MENU_ZOOM_OUT:
			canvas->zoom_by(1.0 / 1.5, canvas->get_size() / 2);
			break;
	}
}

// ---- files ----

void PaintEditor::_ask_discard(const Callable &p_then) {
	if (!document.is_modified()) {
		p_then.call();
		return;
	}
	after_discard = p_then;
	discard_dialog->popup_centered();
}

void PaintEditor::_discard_confirmed() {
	after_discard.call();
}

void PaintEditor::_show_new_dialog() {
	new_dialog->popup_centered();
}

void PaintEditor::_new_confirmed() {
	document.create(Size2i(new_width->get_value(), new_height->get_value()), new_white->is_pressed() ? Color(1, 1, 1) : Color(0, 0, 0, 0));
	path = String();
	_structure_done(true);
}

void PaintEditor::_show_file_dialog(bool p_save) {
	file_dialog_saves = p_save;
	file_dialog->set_file_mode(p_save ? FileDialog::FILE_MODE_SAVE_FILE : FileDialog::FILE_MODE_OPEN_FILE);
	file_dialog->set_title(p_save ? "Save Picture" : "Open Picture");
	file_dialog->clear_filters();
	if (p_save) {
		file_dialog->add_filter("*.png", "PNG");
		file_dialog->add_filter("*.ora", "OpenRaster, keeps layers");
		file_dialog->add_filter("*.jpg, *.jpeg", "JPEG");
		file_dialog->add_filter("*.webp", "WebP");
		file_dialog->add_filter("*.tres, *.res", "Texture or image resource");
		file_dialog->set_current_path(path.is_empty() ? String("res://picture.png") : path);
	} else {
		file_dialog->add_filter("*.png, *.jpg, *.jpeg, *.webp, *.bmp, *.tga, *.svg, *.ora", "Pictures, SVG opening as vectors");
		file_dialog->add_filter("*.tres, *.res", "Texture and image resources");
	}
	file_dialog->popup_file_dialog();
}

void PaintEditor::_file_chosen(const String &p_path) {
	if (file_dialog_saves) {
		_save_to(p_path);
	} else if (VectorDocument::is_vector_path(p_path)) {
		open_vector.call(p_path);
	} else {
		_load(p_path);
	}
}

void PaintEditor::_load(const String &p_path) {
	const Error err = document.load(p_path);
	if (err != OK) {
		_show_message(PaintDocument::is_resource_path(p_path) ? vformat("%s holds no picture that Paint can edit: it is another kind of resource, empty, or high dynamic range.", p_path) : vformat("Could not open %s.", p_path));
		return;
	}
	// Formats that can be read but not written are saved under a new name.
	const String extension = p_path.get_extension().to_lower();
	path = (extension == "bmp" || extension == "tga" || extension == "svg") ? String() : p_path;
	_structure_done(true);
	if (document.drops_compression) {
		_show_message("This picture is GPU-compressed. Saving it from Paint stores it uncompressed.");
	}
}

void PaintEditor::_adopt(const Ref<Image> &p_image, const String &p_name) {
	document.adopt(p_image, p_name);
	path = String();
	_structure_done(true);
}

void PaintEditor::open_picture(const Ref<Image> &p_image, const String &p_name) {
	ERR_FAIL_COND(p_image.is_null() || p_image->is_empty());
	_ask_discard(callable_mp(this, &PaintEditor::_adopt).bind(p_image, p_name));
}

void PaintEditor::set_vector_callbacks(const Callable &p_open, const Callable &p_new) {
	open_vector = p_open;
	new_vector = p_new;
}

void PaintEditor::new_picture() {
	_ask_discard(callable_mp(this, &PaintEditor::_show_new_dialog));
}

void PaintEditor::open(const String &p_path) {
	if (VectorDocument::is_vector_path(p_path)) {
		open_vector.call(p_path);
		return;
	}
	// The same picture again only brings it to the front.
	if (p_path != path) {
		_ask_discard(callable_mp(this, &PaintEditor::_load).bind(p_path));
	}
}

bool PaintEditor::_save_to(const String &p_path) {
	const Error err = document.save(p_path);
	if (err != OK) {
		_show_message(err == ERR_ALREADY_EXISTS && PaintDocument::is_resource_path(p_path) ? vformat("%s holds something other than a picture, so it was left alone.", p_path) : vformat("Could not save %s.", p_path));
		return false;
	}
	path = p_path;
	_update_title();
	// So the project notices and imports the picture again.
	EditorFileSystem::get_singleton()->scan_changes();
	return true;
}

void PaintEditor::_save() {
	if (canvas->is_drawing()) {
		return;
	}
	if (path.is_empty()) {
		_show_file_dialog(true);
	} else {
		_save_to(path);
	}
}

String PaintEditor::unsaved_message() const {
	if (!document.is_modified() || path.is_empty()) {
		return String();
	}
	String text = vformat("Save changes to the picture %s?", path);
	if (document.layers.size() > 1 && !PaintDocument::keeps_layers(path)) {
		text += vformat(" Its layers are kept in %s.", PaintDocument::layers_path(path).get_file());
	}
	return text;
}

void PaintEditor::save_if_possible() {
	if (document.is_modified() && !path.is_empty() && !canvas->is_drawing() && !filtering) {
		_save_to(path);
	}
}

void PaintEditor::_show_message(const String &p_text) {
	message->set_text(p_text);
	message->popup_centered();
}

// ---- FileSystem dock ----

void PaintContextMenu::get_options(const OptionsData &p_data) {
	// The base remembers the data that the callback is later handed.
	EditorContextMenuPlugin::get_options(p_data);
	const PackedStringArray files = p_data.get("selected_files", PackedStringArray());
	if (files.size() != 1) {
		return;
	}
	const String extension = files[0].get_extension().to_lower();
	if (extension == "png" || extension == "jpg" || extension == "jpeg" || extension == "webp" || extension == "bmp" || extension == "tga" || extension == "svg" || extension == "ora" || (PaintDocument::is_resource_path(files[0]) && PaintDocument::is_artwork_class(ResourceLoader::get_resource_type(files[0]))) || VectorDocument::is_vector_path(files[0])) {
		add_context_menu_item("Edit in Paint", callable_mp(this, &PaintContextMenu::_chosen), Ref<Texture2D>());
	}
}

void PaintContextMenu::_chosen(const Variant &p_data) {
	const Dictionary data = p_data;
	const PackedStringArray files = data.get("selected_files", PackedStringArray());
	if (files.size() == 1) {
		open.call(files[0]);
	}
}

// ---- the plugin ----

PaintEditorPlugin::PaintEditorPlugin() {
	dock = memnew(EditorDock);
	dock->set_title("Paint");
	dock->set_icon_name("Paint");
	dock->set_default_slot(EditorDock::DOCK_SLOT_MAIN_SCREEN);
	dock->set_available_layouts(EditorDock::DOCK_LAYOUT_MAIN_SCREEN);
	editor = memnew(PaintEditor);
	dock->add_child(editor);
	vector_editor = memnew(VectorEditor);
	vector_editor->hide();
	dock->add_child(vector_editor);
	editor->set_vector_callbacks(callable_mp(this, &PaintEditorPlugin::_open_vector), callable_mp(this, &PaintEditorPlugin::_new_vector));
	vector_editor->set_raster_callbacks(callable_mp(this, &PaintEditorPlugin::_new_raster), callable_mp(this, &PaintEditorPlugin::_open_picture));
	// As the built-in editors do: the dock stays for the life of the editor,
	// which frees it. Taking it out on exit would leave it to nobody.
	EditorDockManager::get_singleton()->add_dock(dock);
}

// The tab holds a raster and a vector editor, each keeping its own picture.
void PaintEditorPlugin::_show_vector(bool p_vector) {
	editor->set_visible(!p_vector);
	vector_editor->set_visible(p_vector);
}

void PaintEditorPlugin::_open_vector(const String &p_path) {
	_show_vector(true);
	vector_editor->open(p_path);
}

void PaintEditorPlugin::_new_vector() {
	_show_vector(true);
	vector_editor->new_picture();
}

void PaintEditorPlugin::_new_raster() {
	_show_vector(false);
}

void PaintEditorPlugin::_open(const String &p_path) {
	// Forced, because the script editor refuses other requests to leave it, and
	// this one is the user's own.
	EditorDockManager::get_singleton()->force_focus_dock(dock);
	if (VectorDocument::is_vector_path(p_path)) {
		_open_vector(p_path);
	} else {
		_show_vector(false);
		editor->open(p_path);
	}
}

void PaintEditorPlugin::_ask_shader(const Ref<NoiseTexture2D> &p_texture) {
	shader_source = p_texture;
	if (!shader_dialog) {
		shader_dialog = memnew(EditorFileDialog);
		shader_dialog->set_file_mode(FileDialog::FILE_MODE_SAVE_FILE);
		shader_dialog->set_title("Noise to Shader");
		shader_dialog->add_filter("*.gdshader", "Shader");
		shader_dialog->connect("file_selected", callable_mp(this, &PaintEditorPlugin::_shader_chosen));
		EditorNode::get_singleton()->get_gui_base()->add_child(shader_dialog);
	}
	// Beside the texture, or beside the scene that holds it.
	const String source = p_texture->get_path().get_slice("::", 0);
	const String folder = source.begins_with("res://") ? source.get_base_dir() : String("res://");
	const String name = p_texture->get_path().is_resource_file() ? source.get_file().get_basename() : String("noise");
	shader_dialog->set_current_path(folder.path_join(name + ".gdshader"));
	shader_dialog->popup_file_dialog();
}

void PaintEditorPlugin::_shader_chosen(const String &p_path) {
	String result;
	paint_noise_to_shader(shader_source, p_path, result);
	shader_source.unref();
	EditorNode::get_singleton()->show_warning(result, "Noise to Shader");
}

void PaintEditorPlugin::_open_picture(const Ref<Image> &p_image, const String &p_name) {
	EditorDockManager::get_singleton()->force_focus_dock(dock);
	_show_vector(false);
	editor->open_picture(p_image, p_name);
}

// Artwork opens here when it is what the inspector has been given. A texture
// unfolded among a node's properties is left to the inspector.
bool PaintEditorPlugin::handles(Object *p_object) const {
	Resource *resource = Object::cast_to<Resource>(p_object);
	if (!resource || InspectorDock::get_inspector_singleton()->get_edited_object() != p_object) {
		return false;
	}
	const String path = resource->get_path();
	if (!path.is_resource_file()) {
		return false; // Saved inside a scene or another resource.
	}
	if (path.has_extension("svg") || resource->is_class("DPITexture")) {
		return true;
	}
	if (PaintDocument::is_resource_path(path)) {
		return PaintDocument::is_artwork_class(resource->get_class()) && PaintDocument::artwork_image(Ref<Resource>(resource)).is_valid();
	}
	// Pictures the project imports.
	const String extension = path.get_extension().to_lower();
	return (extension == "png" || extension == "jpg" || extension == "jpeg" || extension == "webp") && (resource->is_class("CompressedTexture2D") || resource->is_class("Image"));
}

void PaintEditorPlugin::edit(Object *p_object) {
	const Resource *resource = Object::cast_to<Resource>(p_object);
	if (resource) {
		_open(resource->get_path());
	}
}

void PaintEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			context_menu.instantiate();
			context_menu->set_open_callback(callable_mp(this, &PaintEditorPlugin::_open));
			add_context_menu_plugin(EditorContextMenuPlugin::CONTEXT_SLOT_FILESYSTEM, context_menu);
			noise_inspector.instantiate();
			noise_inspector->set_callbacks(callable_mp(this, &PaintEditorPlugin::_open_picture), callable_mp(this, &PaintEditorPlugin::_ask_shader));
			add_inspector_plugin(noise_inspector);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			remove_context_menu_plugin(context_menu);
			context_menu.unref();
			remove_inspector_plugin(noise_inspector);
			noise_inspector.unref();
		} break;
	}
}

String PaintEditorPlugin::get_unsaved_status(const String &p_for_scene) const {
	if (!p_for_scene.is_empty()) {
		return String();
	}
	const String raster = editor->unsaved_message();
	const String vector = vector_editor->unsaved_message();
	return raster.is_empty() || vector.is_empty() ? raster + vector : raster + "\n" + vector;
}

void PaintEditorPlugin::save_external_data() {
	editor->save_if_possible();
	vector_editor->save_if_possible();
}
