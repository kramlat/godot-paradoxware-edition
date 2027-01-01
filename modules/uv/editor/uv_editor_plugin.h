#pragma once

#include "../mesh_uvs.h"

#include "editor/plugins/editor_plugin.h"
#include "scene/gui/control.h"

class Button;
class Camera3D;
class CheckBox;
class EditorDock;
class EditorFileDialog;
class Label;
class MenuButton;
class MeshInstance3D;
class OptionButton;
class Texture2D;

// The UV square: pan and zoom, pick points, edges, faces or islands, and move,
// turn and size them. Emits "edited" when a change is finished.
class UVCanvas : public Control {
	GDCLASS(UVCanvas, Control);

	enum Action {
		ACTION_NONE,
		ACTION_PRESSED,
		ACTION_BOX,
		ACTION_PAN,
		ACTION_MOVE,
		ACTION_ROTATE,
		ACTION_SCALE,
	};

	Ref<MeshUVs> uvs;
	Ref<Texture2D> background;
	MeshUVs::SelectMode mode = MeshUVs::SELECT_VERTEX;
	Action action = ACTION_NONE;
	bool dragging = false; // A move by dragging, which ends on release.
	bool framed = false;
	bool own_view = false; // Zoomed or panned by hand.
	int axis = -1;
	float zoom = 256.0f;
	Vector2 offset;
	Point2 from;
	Point2 to;
	Point2 pointer; // Where the mouse was last seen.
	Vector2 pivot;
	LocalVector<Vector2> before;

	Vector2 _to_uv(const Point2 &p_at) const { return (p_at - offset) / zoom; }
	Point2 _to_screen(const Vector2 &p_uv) const { return p_uv * zoom + offset; }
	bool _on_selection(const Point2 &p_at) const;
	void _begin(Action p_action, const Point2 &p_at);
	void _apply(const Point2 &p_at);
	void _finish(bool p_keep);
	void _draw();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	void set_uvs(const Ref<MeshUVs> &p_uvs);
	void set_background(const Ref<Texture2D> &p_texture);
	void set_mode(MeshUVs::SelectMode p_mode);
	void frame();

	UVCanvas();
};

// "UV Editor" in the 3D editor's toolbar, for the selected MeshInstance3D.
class UVEditorPlugin : public EditorPlugin {
	GDCLASS(UVEditorPlugin, EditorPlugin);

	enum ClickIn3D {
		CLICK_NOTHING,
		CLICK_FACES,
		CLICK_SEAMS,
	};

	Button *toggle = nullptr;
	EditorDock *dock = nullptr;
	OptionButton *surfaces = nullptr;
	OptionButton *channel = nullptr;
	OptionButton *mode = nullptr;
	OptionButton *click_3d = nullptr;
	CheckBox *checker = nullptr;
	Label *status = nullptr;
	UVCanvas *canvas = nullptr;
	EditorFileDialog *save_dialog = nullptr;

	ObjectID target_id;
	ObjectID overlay_id;
	Ref<MeshUVs> uvs;
	Ref<Mesh> seen_mesh;

	MeshInstance3D *_target() const;
	void _toggled(bool p_on);
	void _load(bool p_frame);
	void _surface_chosen(int p_index);
	void _mode_chosen(int p_index);
	void _unwrap_chosen(int p_id);
	void _edit_chosen(int p_id);
	void _commit(const String &p_name);
	void _edited();
	void _changed_selection();
	void _checker_toggled(bool p_on);
	void _remove_overlay();
	void _save_layout(const String &p_path);
	void _save_pressed();

protected:
	void _notification(int p_what);

public:
	virtual String get_plugin_name() const override { return "UVEditor"; }
	virtual bool handles(Object *p_object) const override;
	virtual void edit(Object *p_object) override;
	virtual void make_visible(bool p_visible) override;
	virtual EditorPlugin::AfterGUIInput forward_3d_gui_input(Camera3D *p_camera, const Ref<InputEvent> &p_event) override;
	virtual void forward_3d_draw_over_viewport(Control *p_overlay) override;

	UVEditorPlugin();
};
