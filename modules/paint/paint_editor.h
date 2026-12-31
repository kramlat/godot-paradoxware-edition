// The Paint tab: tools, layers, menus and dialogs around the canvas.
#pragma once

#include "paint_canvas.h"
#include "paint_noise.h"

#include "editor/docks/editor_dock.h"
#include "editor/inspector/editor_context_menu_plugin.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/base_button.h"
#include "scene/gui/box_container.h"

class AcceptDialog;
class Button;
class CheckBox;
class ColorPickerButton;
class ConfirmationDialog;
class EditorFileDialog;
class GridContainer;
class HSlider;
class ItemList;
class Label;
class MenuButton;
class OptionButton;
class PopupMenu;
class SpinBox;

class PaintEditor : public VBoxContainer {
	GDCLASS(PaintEditor, VBoxContainer);

	PaintDocument document;
	String path; // Empty until the picture has a file.
	PaintCanvas *canvas = nullptr;
	PaintPreview *preview = nullptr;

	Button *tool_buttons[PAINT_TOOL_MAX] = {};
	LocalVector<Pair<Button *, const char *>> layer_icons; // Button and editor icon name.
	ColorPickerButton *foreground = nullptr;
	ColorPickerButton *background = nullptr;
	GridContainer *palette = nullptr;

	SpinBox *size_box = nullptr;
	SpinBox *opacity_box = nullptr;
	SpinBox *hardness_box = nullptr;
	SpinBox *tolerance_box = nullptr;
	CheckBox *filled_box = nullptr;
	CheckBox *contiguous_box = nullptr;
	SpinBox *cell_width = nullptr;
	SpinBox *cell_height = nullptr;

	ItemList *layer_list = nullptr;
	CheckBox *layer_visible = nullptr;
	SpinBox *layer_opacity = nullptr;
	OptionButton *layer_blend = nullptr;
	Label *title = nullptr;
	Label *zoom_label = nullptr;
	bool updating = false; // Controls are being set from the document.

	EditorFileDialog *file_dialog = nullptr;
	bool file_dialog_saves = false;
	ConfirmationDialog *discard_dialog = nullptr;
	Callable after_discard;
	ConfirmationDialog *new_dialog = nullptr;
	SpinBox *new_width = nullptr;
	SpinBox *new_height = nullptr;
	CheckBox *new_white = nullptr;
	ConfirmationDialog *size_dialog = nullptr;
	SpinBox *size_width = nullptr;
	SpinBox *size_height = nullptr;
	CheckBox *size_option = nullptr;
	bool size_scales = false;
	ConfirmationDialog *filter_dialog = nullptr;
	Label *filter_labels[3] = {};
	HSlider *filter_sliders[3] = {};
	int filter = 0;
	Rect2i filter_rect;
	bool filtering = false;
	AcceptDialog *message = nullptr;

	Button *_add_tool(Node *p_parent, PaintTool p_tool, const String &p_text, const String &p_tooltip, const Ref<ButtonGroup> &p_group);
	SpinBox *_add_number(Node *p_parent, const String &p_label, double p_min, double p_max, double p_value);
	CheckBox *_add_check(Node *p_parent, const String &p_label, bool p_pressed, const String &p_tooltip = String());
	MenuButton *_add_menu(Node *p_parent, const String &p_text);
	void _add_swatch(const Color &p_color);
	void _build_dialogs();

	void _menu(int p_id);
	void _tool_chosen(int p_tool);
	void _options_changed(double p_unused = 0);
	void _colors_changed(const Color &p_unused = Color());
	void _color_picked();
	void _swatch_pressed(const Color &p_color);
	void _command(int p_command);
	void _size_requested(int p_change);
	void _picture_edited();
	void _view_changed();

	void _update_layers();
	void _update_title();
	void _update_colors();
	void _layer_selected(int p_index);
	void _layer_properties_changed(double p_unused = 0);
	void _layer_action(int p_id);
	void _structure_done(bool p_size_changed = false);

	void _undo(bool p_redo);
	void _paste(const Ref<Image> &p_image, const Point2i &p_position);
	void _image_action(int p_id);
	void _palette_from_picture();

	void _new_confirmed();
	void _size_confirmed();
	void _ask_size(bool p_scale);
	void _start_filter(int p_filter);
	void _filter_changed(double p_unused = 0);
	void _filter_confirmed();
	void _filter_canceled();

	void _ask_discard(const Callable &p_then);
	void _discard_confirmed();
	void _show_new_dialog();
	void _show_file_dialog(bool p_save);
	void _file_chosen(const String &p_path);
	void _load(const String &p_path);
	void _adopt(const Ref<Image> &p_image, const String &p_name);
	bool _save_to(const String &p_path);
	void _save();
	void _show_message(const String &p_text);

	Callable open_vector;
	Callable new_vector;

protected:
	static void _bind_methods() {}
	void _notification(int p_what);

public:
	// Opens a picture, asking first if the current one has unsaved changes.
	void open(const String &p_path);
	// The same for a picture made elsewhere, which has no file yet.
	void open_picture(const Ref<Image> &p_image, const String &p_name);
	// Vector pictures are handed to the other editor.
	void set_vector_callbacks(const Callable &p_open, const Callable &p_new);
	void new_picture();
	String unsaved_message() const;
	void save_if_possible();

	PaintEditor();
};

// "Edit in Paint" on pictures in the FileSystem dock.
class PaintContextMenu : public EditorContextMenuPlugin {
	GDCLASS(PaintContextMenu, EditorContextMenuPlugin);

	Callable open;

	void _chosen(const Variant &p_data);

protected:
	static void _bind_methods() {}

public:
	virtual void get_options(const OptionsData &p_data) override;
	void set_open_callback(const Callable &p_open) { open = p_open; }
};

class VectorEditor;

class PaintEditorPlugin : public EditorPlugin {
	GDCLASS(PaintEditorPlugin, EditorPlugin);

	EditorDock *dock = nullptr;
	PaintEditor *editor = nullptr;
	VectorEditor *vector_editor = nullptr;
	Ref<PaintContextMenu> context_menu;

	void _show_vector(bool p_vector);
	void _open_vector(const String &p_path);
	void _new_vector();
	void _new_raster();
	Ref<PaintNoiseInspector> noise_inspector;
	EditorFileDialog *shader_dialog = nullptr;
	Ref<NoiseTexture2D> shader_source;

	void _open(const String &p_path);
	void _open_picture(const Ref<Image> &p_image, const String &p_name);
	void _ask_shader(const Ref<NoiseTexture2D> &p_texture);
	void _shader_chosen(const String &p_path);

protected:
	void _notification(int p_what);

public:
	virtual String get_plugin_name() const override { return "Paint"; }
	virtual bool handles(Object *p_object) const override;
	virtual void edit(Object *p_object) override;
	virtual String get_unsaved_status(const String &p_for_scene = "") const override;
	virtual void save_external_data() override;

	PaintEditorPlugin();
};
