#pragma once

#include "../weight_painter.h"

#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"

class Button;
class Camera3D;
class CheckBox;
class EditorSpinSlider;
class Label;
class MeshInstance3D;
class OptionButton;
class Skeleton3D;
class Tree;
class TreeItem;

// "Weight Paint" in the 3D editor's toolbar, for the selected MeshInstance3D:
// bind it to a skeleton, and brush each bone's hold on it.
class WeightPaintPlugin : public EditorPlugin {
	GDCLASS(WeightPaintPlugin, EditorPlugin);

	Button *toggle = nullptr;
	VBoxContainer *panel = nullptr;
	Label *status = nullptr;
	OptionButton *skeletons = nullptr;
	Button *bind = nullptr;
	OptionButton *mode = nullptr;
	EditorSpinSlider *radius = nullptr;
	EditorSpinSlider *strength = nullptr;
	EditorSpinSlider *target_weight = nullptr;
	CheckBox *mirror = nullptr;
	Tree *bones = nullptr;

	ObjectID target_id;
	ObjectID skeleton_id;
	ObjectID overlay_id;
	Ref<WeightPainter> painter;
	Ref<ArrayMesh> painted_mesh; // What the painter last read or made.
	Ref<ArrayMesh> overlay_mesh;
	Ref<Mesh> seen_mesh;
	int bone = 0;
	bool stroking = false;
	bool stroke_changed = false;
	Vector3 last_dab;

	Camera3D *cursor_camera = nullptr;
	Vector3 cursor;
	bool cursor_shown = false;

	MeshInstance3D *_target() const;
	Skeleton3D *_skeleton() const;
	void _toggled(bool p_on);
	void _start();
	void _stop();
	void _load();
	void _skeleton_chosen(int p_index);
	void _bone_chosen();
	void _fill_bones();
	void _select_bone(int p_bone);
	void _bind_pressed();
	void _refresh_overlay();
	void _remove_overlay();
	void _commit(const String &p_name);
	bool _pick(Camera3D *p_camera, const Point2 &p_at, Vector3 &r_point) const;
	float _local_radius() const;
	void _dab(const Vector3 &p_point, const Ref<InputEventWithModifiers> &p_event);
	void _end_stroke();

protected:
	void _notification(int p_what);

public:
	virtual String get_plugin_name() const override { return "WeightPaint"; }
	virtual bool handles(Object *p_object) const override;
	virtual void edit(Object *p_object) override;
	virtual void make_visible(bool p_visible) override;
	virtual EditorPlugin::AfterGUIInput forward_3d_gui_input(Camera3D *p_camera, const Ref<InputEvent> &p_event) override;
	virtual void forward_3d_draw_over_viewport(Control *p_overlay) override;

	WeightPaintPlugin();
};
