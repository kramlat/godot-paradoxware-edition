#include "weight_paint_plugin.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/gui/editor_spin_slider.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/tree.h"
#include "scene/resources/material.h"

static EditorSpinSlider *_slider(VBoxContainer *p_parent, const String &p_label, double p_min, double p_max, double p_step, double p_value) {
	EditorSpinSlider *slider = memnew(EditorSpinSlider);
	slider->set_label(p_label);
	slider->set_min(p_min);
	slider->set_max(p_max);
	slider->set_step(p_step);
	slider->set_value(p_value);
	p_parent->add_child(slider);
	return slider;
}

MeshInstance3D *WeightPaintPlugin::_target() const {
	MeshInstance3D *target = ObjectDB::get_instance<MeshInstance3D>(target_id);
	return target && target->is_inside_tree() ? target : nullptr;
}

Skeleton3D *WeightPaintPlugin::_skeleton() const {
	Skeleton3D *skeleton = ObjectDB::get_instance<Skeleton3D>(skeleton_id);
	return skeleton && skeleton->is_inside_tree() ? skeleton : nullptr;
}

bool WeightPaintPlugin::handles(Object *p_object) const {
	return Object::cast_to<MeshInstance3D>(p_object) != nullptr;
}

void WeightPaintPlugin::edit(Object *p_object) {
	MeshInstance3D *target = Object::cast_to<MeshInstance3D>(p_object);
	const ObjectID id = target ? target->get_instance_id() : ObjectID();
	if (id == target_id) {
		return;
	}
	toggle->set_pressed(false);
	target_id = id;
}

void WeightPaintPlugin::make_visible(bool p_visible) {
	if (!p_visible) {
		toggle->set_pressed(false);
	}
	toggle->set_visible(p_visible);
}

void WeightPaintPlugin::_toggled(bool p_on) {
	if (p_on) {
		_start();
	} else {
		_stop();
	}
}

void WeightPaintPlugin::_start() {
	MeshInstance3D *target = _target();
	if (!target) {
		return;
	}
	panel->show();
	skeletons->clear();
	skeleton_id = ObjectID();

	Node *root = EditorNode::get_singleton()->get_edited_scene();
	TypedArray<Node> found = root->find_children("*", "Skeleton3D", true, false);
	if (Object::cast_to<Skeleton3D>(root)) {
		found.push_front(root);
	}
	// The one the mesh already names, else one above it, else the first.
	Node *preferred = target->get_skeleton_path().is_empty() ? nullptr : Object::cast_to<Skeleton3D>(target->get_node_or_null(target->get_skeleton_path()));
	for (Node *up = target->get_parent(); !preferred && up; up = up->get_parent()) {
		preferred = Object::cast_to<Skeleton3D>(up);
	}
	for (int i = 0; i < found.size(); i++) {
		Node *skeleton = Object::cast_to<Node>(found[i]);
		skeletons->add_item(String(skeleton->get_name()));
		skeletons->set_item_metadata(i, skeleton->get_instance_id());
		if (skeleton == preferred) {
			skeletons->select(i);
		}
	}
	if (found.is_empty()) {
		status->set_text(TTR("This scene has no Skeleton3D to bind to."));
		bind->set_disabled(true);
		bones->clear();
		return;
	}
	radius->set_value(0.0); // Sized to the mesh by _load().
	_skeleton_chosen(MAX(skeletons->get_selected(), 0));
	set_process_internal(true);
}

void WeightPaintPlugin::_skeleton_chosen(int p_index) {
	skeletons->select(p_index);
	skeleton_id = ObjectID(uint64_t(skeletons->get_item_metadata(p_index)));
	_load();
	_fill_bones();
	_refresh_overlay();
}

void WeightPaintPlugin::_load() {
	_end_stroke();
	MeshInstance3D *target = _target();
	Skeleton3D *skeleton = _skeleton();
	painter = Ref<WeightPainter>();
	painted_mesh = Ref<ArrayMesh>();
	seen_mesh = target ? target->get_mesh() : Ref<Mesh>();
	if (!target || !skeleton) {
		return;
	}
	Ref<WeightPainter> loaded;
	loaded.instantiate();
	if (loaded->setup(target, skeleton) != OK) {
		status->set_text(TTR("This mesh or skeleton has nothing to work with."));
		bind->set_disabled(true);
		return;
	}
	painter = loaded;
	bind->set_disabled(false);
	if (painter->is_bound()) {
		status->set_text(TTR("Drag on the mesh to paint.\nCtrl takes weight away, Shift smooths, [ and ] size the brush, Alt+click picks the bone under the mouse."));
		bind->set_text(TTR("Redo Automatic Weights"));
	} else {
		status->set_text(TTR("This mesh does not follow any bones yet."));
		bind->set_text(TTR("Bind with Automatic Weights"));
	}
	// An unbound mesh is still at its own scale; size the brush once it is bound.
	if (painter->is_bound() && radius->get_value() <= 0.0) {
		const Vector3 scale = target->get_global_transform().basis.get_scale().abs();
		radius->set_value(painter->get_size() * scale.x * 0.07);
	}
}

void WeightPaintPlugin::_fill_bones() {
	bones->clear();
	Skeleton3D *skeleton = _skeleton();
	if (!skeleton) {
		return;
	}
	TreeItem *root = bones->create_item();
	LocalVector<TreeItem *> items;
	items.resize(skeleton->get_bone_count());
	for (int i = 0; i < skeleton->get_bone_count(); i++) {
		items[i] = nullptr;
	}
	// Parents first, whatever order the bones were made in.
	LocalVector<int> waiting;
	for (const int top : skeleton->get_parentless_bones()) {
		waiting.push_back(top);
	}
	for (uint32_t at = 0; at < waiting.size(); at++) {
		const int i = waiting[at];
		const int parent = skeleton->get_bone_parent(i);
		items[i] = bones->create_item(parent >= 0 ? items[parent] : root);
		items[i]->set_text(0, skeleton->get_bone_name(i));
		items[i]->set_metadata(0, i);
		for (const int child : skeleton->get_bone_children(i)) {
			waiting.push_back(child);
		}
	}
	_select_bone(bone < skeleton->get_bone_count() ? bone : 0);
}

void WeightPaintPlugin::_select_bone(int p_bone) {
	for (TreeItem *item = bones->get_root(); item; item = item->get_next_in_tree()) {
		if (item != bones->get_root() && int(item->get_metadata(0)) == p_bone) {
			item->uncollapse_tree();
			item->select(0);
			bones->scroll_to_item(item);
			break;
		}
	}
	bone = p_bone;
}

void WeightPaintPlugin::_bone_chosen() {
	if (TreeItem *item = bones->get_selected()) {
		bone = item->get_metadata(0);
		if (painter.is_valid() && overlay_mesh.is_valid()) {
			painter->color_overlay(overlay_mesh, bone);
		}
	}
}

// The weights are shown on a copy of the mesh laid over it, which is not part
// of the scene and follows the skeleton as the real one does.
void WeightPaintPlugin::_refresh_overlay() {
	_remove_overlay();
	MeshInstance3D *target = _target();
	Skeleton3D *skeleton = _skeleton();
	if (!target || !skeleton || painter.is_null() || !painter->is_bound()) {
		return;
	}
	overlay_mesh = painter->build_overlay(bone);

	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	material->set_flag(BaseMaterial3D::FLAG_SRGB_VERTEX_COLOR, true);
	material->set_roughness(1.0);
	material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	// Lifted a hair off the mesh so that the two do not fight.
	material->set_grow_enabled(true);
	material->set_grow(painter->get_size() * 0.001);

	MeshInstance3D *overlay = memnew(MeshInstance3D);
	overlay->set_mesh(overlay_mesh);
	overlay->set_material_override(material);
	target->add_child(overlay, false, Node::INTERNAL_MODE_FRONT);
	overlay->set_skin(painter->get_skin());
	overlay->set_skeleton_path(overlay->get_path_to(skeleton));
	overlay_id = overlay->get_instance_id();
}

void WeightPaintPlugin::_remove_overlay() {
	if (MeshInstance3D *overlay = ObjectDB::get_instance<MeshInstance3D>(overlay_id)) {
		overlay->get_parent()->remove_child(overlay);
		overlay->queue_free();
	}
	overlay_id = ObjectID();
	overlay_mesh = Ref<ArrayMesh>();
}

void WeightPaintPlugin::_stop() {
	_end_stroke();
	set_process_internal(false);
	_remove_overlay();
	painter = Ref<WeightPainter>();
	painted_mesh = Ref<ArrayMesh>();
	seen_mesh = Ref<Mesh>();
	panel->hide();
	cursor_shown = false;
	update_overlays();
}

// Puts what the painter holds onto the node, as one step that can be undone.
void WeightPaintPlugin::_commit(const String &p_name) {
	MeshInstance3D *target = _target();
	Skeleton3D *skeleton = _skeleton();
	ERR_FAIL_COND(!target || !skeleton || painter.is_null());
	const Ref<ArrayMesh> mesh = painter->build_mesh();
	ERR_FAIL_COND(mesh.is_null());

	const bool was_bound = target->get_mesh() == painted_mesh && painted_mesh.is_valid();
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_name);
	undo_redo->add_do_property(target, "mesh", mesh);
	undo_redo->add_undo_property(target, "mesh", target->get_mesh());
	undo_redo->add_do_property(target, "skin", painter->get_skin());
	undo_redo->add_undo_property(target, "skin", target->get_skin());
	undo_redo->add_do_property(target, "skeleton", target->get_path_to(skeleton));
	undo_redo->add_undo_property(target, "skeleton", target->get_skeleton_path());
	if (!was_bound && !target->get_transform().is_equal_approx(painter->get_bound_transform())) {
		undo_redo->add_do_property(target, "transform", painter->get_bound_transform());
		undo_redo->add_undo_property(target, "transform", target->get_transform());
	}
	// Set these first: the step is not a change to read back.
	painted_mesh = mesh;
	seen_mesh = mesh;
	undo_redo->commit_action();
	_refresh_overlay();
}

void WeightPaintPlugin::_bind_pressed() {
	if (painter.is_null() || painter->auto_weights() != OK) {
		return;
	}
	_commit(TTR("Bind Mesh to Skeleton"));
	_load();
	_refresh_overlay();
}

bool WeightPaintPlugin::_pick(Camera3D *p_camera, const Point2 &p_at, Vector3 &r_point) const {
	const MeshInstance3D *target = _target();
	if (!target || painter.is_null()) {
		return false;
	}
	const Transform3D to_mesh = target->get_global_transform().affine_inverse();
	const Variant hit = painter->pick(to_mesh.xform(p_camera->project_ray_origin(p_at)), to_mesh.basis.xform(p_camera->project_ray_normal(p_at)));
	if (hit.get_type() != Variant::VECTOR3) {
		return false;
	}
	r_point = hit;
	return true;
}

float WeightPaintPlugin::_local_radius() const {
	const MeshInstance3D *target = _target();
	const float scale = target ? Math::abs(target->get_global_transform().basis.get_scale().x) : 1.0f;
	return radius->get_value() / MAX(scale, 0.0001f);
}

void WeightPaintPlugin::_dab(const Vector3 &p_point, const Ref<InputEventWithModifiers> &p_event) {
	WeightPainter::Mode how = WeightPainter::Mode(mode->get_selected());
	if (p_event->is_shift_pressed()) {
		how = WeightPainter::MODE_SMOOTH;
	} else if (p_event->is_command_or_control_pressed()) {
		how = how == WeightPainter::MODE_SUBTRACT ? WeightPainter::MODE_ADD : WeightPainter::MODE_SUBTRACT;
	}
	last_dab = p_point;
	if (painter->dab(p_point, _local_radius(), strength->get_value(), how, bone, target_weight->get_value(), mirror->is_pressed()) > 0) {
		stroke_changed = true;
		if (overlay_mesh.is_valid()) {
			painter->color_overlay(overlay_mesh, bone);
		}
	}
}

void WeightPaintPlugin::_end_stroke() {
	if (!stroking) {
		return;
	}
	stroking = false;
	if (stroke_changed && painter.is_valid() && _target() && _skeleton()) {
		_commit(TTR("Paint Weights"));
	}
}

EditorPlugin::AfterGUIInput WeightPaintPlugin::forward_3d_gui_input(Camera3D *p_camera, const Ref<InputEvent> &p_event) {
	if (!toggle->is_pressed() || painter.is_null() || !painter->is_bound()) {
		return AFTER_GUI_INPUT_PASS;
	}

	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && (key->get_keycode() == Key::BRACKETLEFT || key->get_keycode() == Key::BRACKETRIGHT)) {
		radius->set_value(radius->get_value() * (key->get_keycode() == Key::BRACKETLEFT ? 0.85 : 1.18));
		update_overlays();
		return AFTER_GUI_INPUT_STOP;
	}

	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT) {
		if (!button->is_pressed()) {
			_end_stroke();
			return AFTER_GUI_INPUT_STOP;
		}
		painter->update_pose();
		Vector3 point;
		if (_pick(p_camera, button->get_position(), point)) {
			if (button->is_alt_pressed()) {
				const int strongest = painter->get_strongest_bone(point);
				if (strongest >= 0) {
					_select_bone(strongest);
					painter->color_overlay(overlay_mesh, bone);
				}
			} else {
				stroking = true;
				stroke_changed = false;
				_dab(point, button);
			}
		}
		return AFTER_GUI_INPUT_STOP;
	}

	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		if (stroking && !motion->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
			_end_stroke(); // Released outside the viewport.
		}
		Vector3 point;
		if (!stroking) {
			painter->update_pose();
		}
		cursor_shown = _pick(p_camera, motion->get_position(), point);
		if (cursor_shown) {
			cursor_camera = p_camera;
			cursor = point;
			// Dabs are spaced along the stroke, not one to a mouse event.
			if (stroking && point.distance_to(last_dab) >= _local_radius() * 0.25f) {
				_dab(point, motion);
			}
		}
		update_overlays();
		return stroking ? AFTER_GUI_INPUT_STOP : AFTER_GUI_INPUT_PASS;
	}
	return AFTER_GUI_INPUT_PASS;
}

void WeightPaintPlugin::forward_3d_draw_over_viewport(Control *p_overlay) {
	const MeshInstance3D *target = _target();
	if (!cursor_shown || !target || !toggle->is_pressed() || !p_overlay->get_global_rect().has_point(p_overlay->get_global_mouse_position())) {
		return;
	}
	const Vector3 centre = target->get_global_transform().xform(cursor);
	if (cursor_camera->is_position_behind(centre)) {
		return;
	}
	const Point2 at = cursor_camera->unproject_position(centre);
	const Point2 rim = cursor_camera->unproject_position(centre + cursor_camera->get_global_transform().basis.get_column(0).normalized() * radius->get_value());
	p_overlay->draw_arc(at, at.distance_to(rim), 0, Math::TAU, 64, Color(0, 0, 0, 0.6), 3.0 * EDSCALE, true);
	p_overlay->draw_arc(at, at.distance_to(rim), 0, Math::TAU, 64, Color(1, 1, 1, 0.9), 1.0 * EDSCALE, true);
}

void WeightPaintPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_INTERNAL_PROCESS: {
			MeshInstance3D *target = _target();
			if (!target || !_skeleton()) {
				toggle->set_pressed(false);
			} else if (target->get_mesh() != seen_mesh) {
				// Undone, redone or replaced: read it again.
				stroking = false;
				_load();
				_refresh_overlay();
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			toggle->set_pressed(false);
		} break;
	}
}

WeightPaintPlugin::WeightPaintPlugin() {
	toggle = memnew(Button);
	toggle->set_text(TTRC("Weight Paint"));
	toggle->set_theme_type_variation(SceneStringName(FlatButton));
	toggle->set_toggle_mode(true);
	toggle->set_focus_mode(Control::FOCUS_NONE);
	toggle->connect(SceneStringName(toggled), callable_mp(this, &WeightPaintPlugin::_toggled));
	add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU, toggle);
	toggle->hide();

	panel = memnew(VBoxContainer);
	panel->set_custom_minimum_size(Size2(230, 0) * EDSCALE);

	status = memnew(Label);
	status->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	status->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
	panel->add_child(status);

	skeletons = memnew(OptionButton);
	skeletons->set_tooltip_text(TTRC("The skeleton the mesh follows."));
	skeletons->connect(SceneStringName(item_selected), callable_mp(this, &WeightPaintPlugin::_skeleton_chosen));
	panel->add_child(skeletons);

	bind = memnew(Button);
	bind->connect(SceneStringName(pressed), callable_mp(this, &WeightPaintPlugin::_bind_pressed));
	panel->add_child(bind);

	mode = memnew(OptionButton);
	mode->add_item(TTRC("Add"), WeightPainter::MODE_ADD);
	mode->add_item(TTRC("Subtract"), WeightPainter::MODE_SUBTRACT);
	mode->add_item(TTRC("Set to Weight"), WeightPainter::MODE_REPLACE);
	mode->add_item(TTRC("Smooth"), WeightPainter::MODE_SMOOTH);
	panel->add_child(mode);

	radius = _slider(panel, TTRC("Brush Size"), 0.0, 100.0, 0.001, 0.1);
	radius->set_allow_greater(true);
	radius->set_exp_ratio(true);
	strength = _slider(panel, TTRC("Strength"), 0.01, 1.0, 0.01, 0.25);
	target_weight = _slider(panel, TTRC("Weight"), 0.0, 1.0, 0.01, 1.0);
	target_weight->set_tooltip_text(TTRC("What \"Set to Weight\" paints toward."));

	mirror = memnew(CheckBox);
	mirror->set_text(TTRC("Mirror left and right"));
	panel->add_child(mirror);

	bones = memnew(Tree);
	bones->set_hide_root(true);
	bones->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	bones->set_custom_minimum_size(Size2(0, 160) * EDSCALE);
	bones->set_auto_translate_mode(Node::AUTO_TRANSLATE_MODE_DISABLED);
	bones->connect(SceneStringName(item_selected), callable_mp(this, &WeightPaintPlugin::_bone_chosen));
	panel->add_child(bones);

	add_control_to_container(CONTAINER_SPATIAL_EDITOR_SIDE_LEFT, panel);
	panel->hide();
}
