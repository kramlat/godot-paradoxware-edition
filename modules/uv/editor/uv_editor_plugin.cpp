#include "uv_editor_plugin.h"

#include "core/input/input_event.h"
#include "core/io/image.h"
#include "core/math/geometry_2d.h"
#include "core/math/geometry_3d.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/docks/editor_dock.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/scene/3d/node_3d_editor_plugin.h"
#include "editor/scene/3d/node_3d_editor_viewport.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "servers/rendering/rendering_server.h"

static const Color PICKED(1.0, 0.6, 0.1);

static Camera3D *_editor_camera() {
	Node3DEditorViewport *viewport = Node3DEditor::get_singleton()->get_last_used_viewport();
	return viewport ? viewport->get_camera_3d() : nullptr;
}

void UVCanvas::_bind_methods() {
	ADD_SIGNAL(MethodInfo("edited"));
	ADD_SIGNAL(MethodInfo("selection_changed"));
}

void UVCanvas::set_uvs(const Ref<MeshUVs> &p_uvs) {
	uvs = p_uvs;
	action = ACTION_NONE;
	queue_redraw();
}

void UVCanvas::set_background(const Ref<Texture2D> &p_texture) {
	background = p_texture;
	queue_redraw();
}

void UVCanvas::set_mode(MeshUVs::SelectMode p_mode) {
	mode = p_mode;
	queue_redraw();
}

void UVCanvas::frame() {
	framed = false;
	own_view = false;
	queue_redraw();
}

void UVCanvas::_draw() {
	draw_rect(Rect2(Point2(), get_size()), Color(0.12, 0.13, 0.15));
	if (!framed && get_size().x > 1 && get_size().y > 1) {
		zoom = MIN(get_size().x, get_size().y) * 0.9f;
		offset = (get_size() - Vector2(zoom, zoom)) * 0.5f;
		framed = true;
	}
	const Rect2 square(_to_screen(Vector2()), Vector2(zoom, zoom));
	if (background.is_valid()) {
		draw_texture_rect(background, square, false);
	}
	for (int i = 0; i <= 8; i++) {
		const Color line(1, 1, 1, i == 0 || i == 8 ? 0.45 : 0.12);
		draw_line(_to_screen(Vector2(i / 8.0f, 0)), _to_screen(Vector2(i / 8.0f, 1)), line);
		draw_line(_to_screen(Vector2(0, i / 8.0f)), _to_screen(Vector2(1, i / 8.0f)), line);
	}
	if (uvs.is_null()) {
		return;
	}

	Vector<Point2> lines;
	Vector<Point2> picked_lines;
	Vector<Point2> fill;
	Vector<int> fill_indices;
	for (int face = 0; face < uvs->get_face_count(); face++) {
		Point2 at[3];
		for (int j = 0; j < 3; j++) {
			at[j] = _to_screen(uvs->get_uv(face * 3 + j));
		}
		for (int j = 0; j < 3; j++) {
			const bool on = uvs->is_selected(face * 3 + j) && uvs->is_selected(face * 3 + (j + 1) % 3);
			Vector<Point2> &into = on ? picked_lines : lines;
			into.push_back(at[j]);
			into.push_back(at[(j + 1) % 3]);
		}
		if (uvs->is_face_selected(face)) {
			for (int j = 0; j < 3; j++) {
				fill_indices.push_back(fill.size());
				fill.push_back(at[j]);
			}
		}
	}
	if (!fill.is_empty()) {
		Vector<Color> colors;
		colors.push_back(Color(PICKED, 0.25));
		RenderingServer::get_singleton()->canvas_item_add_triangle_array(get_canvas_item(), fill_indices, fill, colors);
	}
	if (!lines.is_empty()) {
		draw_multiline(lines, Color(0.85, 0.88, 0.95, 0.75));
	}
	if (!picked_lines.is_empty()) {
		draw_multiline(picked_lines, PICKED, 2.0 * EDSCALE);
	}
	if (mode == MeshUVs::SELECT_VERTEX) {
		const Vector2 dot(5 * EDSCALE, 5 * EDSCALE);
		const bool few = uvs->get_face_count() < 2000;
		for (int i = 0; i < uvs->get_face_count() * 3; i++) {
			const bool on = uvs->is_selected(i);
			if (on || few) {
				draw_rect(Rect2(_to_screen(uvs->get_uv(i)) - dot * 0.5, dot), on ? PICKED : Color(0.85, 0.88, 0.95));
			}
		}
	}
	if (action == ACTION_BOX) {
		const Rect2 box = Rect2(from, to - from).abs();
		draw_rect(box, Color(1, 1, 1, 0.08));
		draw_rect(box, Color(1, 1, 1, 0.7), false);
	}
}

bool UVCanvas::_on_selection(const Point2 &p_at) const {
	const float reach = 8 * EDSCALE / zoom;
	const Vector2 at = _to_uv(p_at);
	for (int face = 0; face < uvs->get_face_count(); face++) {
		if (uvs->is_face_selected(face) && Geometry2D::is_point_in_triangle(at, uvs->get_uv(face * 3), uvs->get_uv(face * 3 + 1), uvs->get_uv(face * 3 + 2))) {
			return true;
		}
		for (int j = 0; j < 3; j++) {
			const int a = face * 3 + j;
			const int b = face * 3 + (j + 1) % 3;
			if (uvs->is_selected(a) && (uvs->get_uv(a).distance_to(at) <= reach || (uvs->is_selected(b) && Geometry2D::get_closest_point_to_segment(at, uvs->get_uv(a), uvs->get_uv(b)).distance_to(at) <= reach))) {
				return true;
			}
		}
	}
	return false;
}

// Starts moving, turning or sizing what is selected.
void UVCanvas::_begin(Action p_action, const Point2 &p_at) {
	if (uvs.is_null() || uvs->get_selected_count() == 0) {
		return;
	}
	action = p_action;
	axis = -1;
	from = to = p_at;
	before.resize(uvs->get_face_count() * 3);
	Rect2 bounds;
	bool started = false;
	for (uint32_t i = 0; i < before.size(); i++) {
		before[i] = uvs->get_uv(i);
		if (uvs->is_selected(i)) {
			if (started) {
				bounds.expand_to(before[i]);
			} else {
				bounds = Rect2(before[i], Vector2());
				started = true;
			}
		}
	}
	pivot = bounds.get_center();
}

void UVCanvas::_apply(const Point2 &p_at) {
	to = p_at;
	Transform2D by;
	if (action == ACTION_MOVE) {
		Vector2 moved = (to - from) / zoom;
		if (axis >= 0) {
			moved[1 - axis] = 0;
		}
		by.set_origin(moved);
	} else {
		const Vector2 centre = _to_screen(pivot);
		Vector2 factor(1, 1);
		float turn = 0.0f;
		if (action == ACTION_ROTATE) {
			turn = (to - centre).angle() - (from - centre).angle();
		} else {
			const float size = from.distance_to(centre) > 1.0f ? to.distance_to(centre) / from.distance_to(centre) : 1.0f;
			factor = Vector2(size, size);
			if (axis >= 0) {
				factor[1 - axis] = 1;
			}
		}
		by = Transform2D(0, pivot) * Transform2D(turn, factor, 0.0f, Vector2()) * Transform2D(0, -pivot);
	}
	for (uint32_t i = 0; i < before.size(); i++) {
		if (uvs->is_selected(i)) {
			uvs->set_uv(i, by.xform(before[i]));
		}
	}
	queue_redraw();
}

void UVCanvas::_finish(bool p_keep) {
	const bool moved = !to.is_equal_approx(from);
	if (!p_keep) {
		for (uint32_t i = 0; i < before.size(); i++) {
			uvs->set_uv(i, before[i]);
		}
	}
	action = ACTION_NONE;
	dragging = false;
	queue_redraw();
	if (p_keep && moved) {
		emit_signal(SNAME("edited"));
	}
}

void UVCanvas::gui_input(const Ref<InputEvent> &p_event) {
	if (uvs.is_null()) {
		return;
	}
	const bool transforming = action == ACTION_MOVE || action == ACTION_ROTATE || action == ACTION_SCALE;

	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		const MouseButton which = button->get_button_index();
		pointer = button->get_position();
		if ((which == MouseButton::WHEEL_UP || which == MouseButton::WHEEL_DOWN) && button->is_pressed()) {
			const Vector2 under = _to_uv(button->get_position());
			zoom = CLAMP(zoom * (which == MouseButton::WHEEL_UP ? 1.2f : 1.0f / 1.2f), 16.0f, 100000.0f);
			offset = button->get_position() - under * zoom;
			own_view = true;
			queue_redraw();
		} else if (which == MouseButton::MIDDLE && !transforming) {
			action = button->is_pressed() ? ACTION_PAN : ACTION_NONE;
		} else if (which == MouseButton::RIGHT && button->is_pressed() && transforming) {
			_finish(false);
		} else if (which == MouseButton::LEFT && button->is_pressed()) {
			grab_focus();
			if (transforming) {
				_finish(true); // Ends a G, R or S.
			} else {
				action = ACTION_PRESSED;
				from = to = button->get_position();
			}
		} else if (which == MouseButton::LEFT) {
			if (transforming && dragging) {
				_finish(true);
			} else if (action == ACTION_PRESSED) {
				uvs->select_at(_to_uv(from), 8 * EDSCALE / zoom, mode, button->is_shift_pressed());
				action = ACTION_NONE;
				emit_signal(SNAME("selection_changed"));
				queue_redraw();
			} else if (action == ACTION_BOX) {
				uvs->select_rect(Rect2(_to_uv(from), _to_uv(to) - _to_uv(from)), mode, button->is_shift_pressed());
				action = ACTION_NONE;
				emit_signal(SNAME("selection_changed"));
				queue_redraw();
			}
		}
		accept_event();
		return;
	}

	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		pointer = motion->get_position();
		if (action == ACTION_PAN) {
			offset += motion->get_relative();
			own_view = true;
			queue_redraw();
		} else if (action == ACTION_PRESSED && motion->get_position().distance_to(from) > 4 * EDSCALE) {
			// A drag from the selection moves it; from elsewhere, draws a box.
			if (_on_selection(from)) {
				_begin(ACTION_MOVE, from);
				dragging = true;
			} else {
				action = ACTION_BOX;
			}
		} else if (action == ACTION_BOX) {
			to = motion->get_position();
			queue_redraw();
		} else if (transforming) {
			_apply(motion->get_position());
		}
		accept_event();
		return;
	}

	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && !key->is_command_or_control_pressed()) {
		bool used = true;
		const Key code = key->get_keycode();
		if (transforming && code == Key::ESCAPE) {
			_finish(false);
		} else if (transforming && (code == Key::ENTER || code == Key::KP_ENTER)) {
			_finish(true);
		} else if (transforming && (code == Key::X || code == Key::Y)) {
			axis = code == Key::X ? 0 : 1;
			_apply(to);
		} else if (!transforming && (code == Key::G || code == Key::R || code == Key::S)) {
			_begin(code == Key::G ? ACTION_MOVE : (code == Key::R ? ACTION_ROTATE : ACTION_SCALE), pointer);
		} else if (!transforming && (code == Key::A || code == Key::L || code == Key::F)) {
			if (code == Key::F) {
				frame();
			} else if (code == Key::L) {
				uvs->select_linked();
				emit_signal(SNAME("selection_changed"));
			} else {
				if (key->is_alt_pressed()) {
					uvs->clear_selection();
				} else {
					uvs->select_all();
				}
				emit_signal(SNAME("selection_changed"));
			}
			queue_redraw();
		} else {
			used = false;
		}
		if (used) {
			accept_event();
		}
	}
}

void UVCanvas::_notification(int p_what) {
	if (p_what == NOTIFICATION_DRAW) {
		_draw();
	} else if (p_what == NOTIFICATION_RESIZED && !own_view) {
		framed = false; // Keep the whole square in sight.
		queue_redraw();
	}
}

UVCanvas::UVCanvas() {
	set_focus_mode(FOCUS_ALL);
	set_clip_contents(true);
	set_texture_filter(TEXTURE_FILTER_NEAREST);
}

//

static Ref<ImageTexture> _checker_texture() {
	Ref<Image> image = Image::create_empty(512, 512, false, Image::FORMAT_RGB8);
	for (int y = 0; y < 512; y++) {
		for (int x = 0; x < 512; x++) {
			const bool dark = ((x / 32) + (y / 32)) % 2;
			// Each eighth has its own hue, to show which way round a face lies.
			const Color hue = Color::from_hsv(((x / 64) + (y / 64) * 8) / 64.0f, 0.55f, dark ? 0.45f : 0.9f);
			image->set_pixel(x, y, hue);
		}
	}
	image->generate_mipmaps();
	return ImageTexture::create_from_image(image);
}

// The picture a material lays over the mesh, if it can be told.
static Ref<Texture2D> _texture_of(const Ref<Material> &p_material) {
	const Ref<BaseMaterial3D> base = p_material;
	if (base.is_valid()) {
		return base->get_texture(BaseMaterial3D::TEXTURE_ALBEDO);
	}
	const Ref<ShaderMaterial> shader = p_material;
	if (shader.is_valid()) {
		for (const char *name : { "_MainTex", "albedo_texture", "texture_albedo", "albedo" }) {
			const Ref<Texture2D> texture = shader->get_shader_parameter(name);
			if (texture.is_valid()) {
				return texture;
			}
		}
	}
	return Ref<Texture2D>();
}

MeshInstance3D *UVEditorPlugin::_target() const {
	MeshInstance3D *target = ObjectDB::get_instance<MeshInstance3D>(target_id);
	return target && target->is_inside_tree() ? target : nullptr;
}

bool UVEditorPlugin::handles(Object *p_object) const {
	return Object::cast_to<MeshInstance3D>(p_object) != nullptr;
}

void UVEditorPlugin::edit(Object *p_object) {
	MeshInstance3D *target = Object::cast_to<MeshInstance3D>(p_object);
	const ObjectID id = target ? target->get_instance_id() : ObjectID();
	if (id == target_id) {
		return;
	}
	_remove_overlay();
	target_id = id;
	if (toggle->is_pressed()) {
		_load(true);
	}
}

void UVEditorPlugin::make_visible(bool p_visible) {
	toggle->set_visible(p_visible);
	if (!p_visible) {
		toggle->set_pressed(false);
	}
}

void UVEditorPlugin::_toggled(bool p_on) {
	if (p_on) {
		dock->open();
		dock->make_visible();
		_load(true);
		set_process_internal(true);
	} else {
		set_process_internal(false);
		_remove_overlay();
		uvs = Ref<MeshUVs>();
		canvas->set_uvs(uvs);
		dock->close();
	}
	update_overlays();
}

void UVEditorPlugin::_load(bool p_frame) {
	MeshInstance3D *target = _target();
	const Ref<Mesh> mesh = target ? target->get_mesh() : Ref<Mesh>();
	seen_mesh = mesh;
	uvs = Ref<MeshUVs>();
	canvas->set_uvs(uvs);
	const int chosen = MAX(surfaces->get_selected(), 0);
	surfaces->clear();
	if (mesh.is_null()) {
		status->set_text(TTR("Select a MeshInstance3D with a mesh."));
		return;
	}
	const ArrayMesh *array_mesh = Object::cast_to<ArrayMesh>(mesh.ptr());
	for (int i = 0; i < mesh->get_surface_count(); i++) {
		String name = array_mesh ? array_mesh->surface_get_name(i) : String();
		surfaces->add_item(name.is_empty() ? vformat(TTR("Surface %d"), i) : name);
	}
	const int surface = CLAMP(chosen, 0, mesh->get_surface_count() - 1);
	surfaces->select(surface);

	Ref<MeshUVs> opened;
	opened.instantiate();
	if (opened->open(mesh, surface, channel->get_selected()) != OK) {
		status->set_text(TTR("This surface has no triangles to edit."));
		return;
	}
	uvs = opened;
	canvas->set_uvs(uvs);
	canvas->set_background(channel->get_selected() == 0 ? _texture_of(target->get_active_material(surface)) : Ref<Texture2D>());
	if (p_frame) {
		canvas->frame();
	}
	_changed_selection();
	if (checker->is_pressed()) {
		_checker_toggled(true);
	}
}

void UVEditorPlugin::_surface_chosen(int p_index) {
	_load(true);
	update_overlays();
}

void UVEditorPlugin::_mode_chosen(int p_index) {
	canvas->set_mode(MeshUVs::SelectMode(p_index));
}

void UVEditorPlugin::_changed_selection() {
	if (uvs.is_valid()) {
		status->set_text(vformat(TTR("%d triangles, %d points selected. G moves, R turns, S sizes, X or Y holds to one axis. A selects all, L the linked, F frames."), uvs->get_face_count(), uvs->get_selected_count()));
	}
	canvas->queue_redraw();
	update_overlays();
}

// Puts the edited mesh on the node, as one step that can be undone.
void UVEditorPlugin::_commit(const String &p_name) {
	MeshInstance3D *target = _target();
	ERR_FAIL_COND(!target || uvs.is_null());
	const Ref<ArrayMesh> mesh = uvs->build_mesh();
	ERR_FAIL_COND(mesh.is_null());
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_name);
	undo_redo->add_do_property(target, "mesh", mesh);
	undo_redo->add_undo_property(target, "mesh", target->get_mesh());
	seen_mesh = mesh;
	undo_redo->commit_action();
	if (checker->is_pressed()) {
		_checker_toggled(true);
	}
	_changed_selection();
}

void UVEditorPlugin::_edited() {
	_commit(TTR("Edit UVs"));
}

void UVEditorPlugin::_unwrap_chosen(int p_id) {
	if (uvs.is_null()) {
		return;
	}
	if (p_id == 100) {
		uvs->smart_unwrap();
	} else if (p_id == 101) {
		const int cut = uvs->unwrap();
		_commit(TTR("Unwrap UVs"));
		if (cut > 0) {
			status->set_text(vformat(TTR("%d closed piece(s) had no seam to open along, and were cut by angle. Mark seams for a better result."), cut));
		}
		return;
	} else if (p_id == 102) {
		uvs->pack_islands();
	} else {
		Transform3D view;
		MeshInstance3D *target = _target();
		if (p_id == MeshUVs::PROJECT_VIEW && target) {
			const Camera3D *camera = _editor_camera();
			if (camera) {
				view = target->get_global_transform().affine_inverse() * camera->get_global_transform();
			}
		}
		uvs->project(MeshUVs::Projection(p_id), view);
	}
	_commit(TTR("Unwrap UVs"));
}

void UVEditorPlugin::_edit_chosen(int p_id) {
	if (uvs.is_null()) {
		return;
	}
	const bool all = uvs->get_selected_count() == 0;
	Vector2 centre;
	int count = 0;
	for (int i = 0; i < uvs->get_face_count() * 3; i++) {
		if (all || uvs->is_selected(i)) {
			centre += uvs->get_uv(i);
			count++;
		}
	}
	centre /= MAX(count, 1);
	const Transform2D there(0, centre);
	const Transform2D back(0, -centre);
	switch (p_id) {
		case 0:
			uvs->transform_selected(there * Transform2D(Math::PI / 2.0, Vector2()) * back);
			break;
		case 1:
			uvs->transform_selected(there * Transform2D(Vector2(-1, 0), Vector2(0, 1), Vector2()) * back);
			break;
		case 2:
			uvs->transform_selected(there * Transform2D(Vector2(1, 0), Vector2(0, -1), Vector2()) * back);
			break;
		case 3:
			uvs->weld_selected();
			break;
		case 4:
			uvs->split_selected();
			break;
		case 5: {
			const MeshInstance3D *target = _target();
			const Ref<Texture2D> texture = target ? _texture_of(target->get_active_material(surfaces->get_selected())) : Ref<Texture2D>();
			uvs->snap_selected(texture.is_valid() ? Vector2i(texture->get_width(), texture->get_height()) : Vector2i(256, 256));
		} break;
		case 6:
			uvs->seams_from_islands();
			break;
		case 7:
			uvs->clear_seams();
			break;
	}
	_commit(TTR("Edit UVs"));
}

// A coloured chequer on the model shows where the texture stretches.
void UVEditorPlugin::_checker_toggled(bool p_on) {
	_remove_overlay();
	MeshInstance3D *target = _target();
	if (!p_on || !target || target->get_mesh().is_null()) {
		return;
	}
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, _checker_texture());
	material->set_flag(BaseMaterial3D::FLAG_UV1_USE_TRIPLANAR, false);
	material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	material->set_grow_enabled(true);
	material->set_grow(target->get_aabb().size.length() * 0.001);

	MeshInstance3D *overlay = memnew(MeshInstance3D);
	overlay->set_mesh(target->get_mesh());
	overlay->set_material_override(material);
	target->add_child(overlay, false, Node::INTERNAL_MODE_FRONT);
	overlay->set_skin(target->get_skin());
	if (Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(target->get_node_or_null(target->get_skeleton_path()))) {
		overlay->set_skeleton_path(overlay->get_path_to(skeleton));
	}
	overlay_id = overlay->get_instance_id();
}

void UVEditorPlugin::_remove_overlay() {
	if (MeshInstance3D *overlay = ObjectDB::get_instance<MeshInstance3D>(overlay_id)) {
		overlay->get_parent()->remove_child(overlay);
		overlay->queue_free();
	}
	overlay_id = ObjectID();
}

void UVEditorPlugin::_save_pressed() {
	if (uvs.is_valid()) {
		save_dialog->set_current_file("uv_layout.png");
		save_dialog->popup_file_dialog();
	}
}

void UVEditorPlugin::_save_layout(const String &p_path) {
	ERR_FAIL_COND(uvs.is_null());
	const MeshInstance3D *target = _target();
	const Ref<Texture2D> texture = target ? _texture_of(target->get_active_material(surfaces->get_selected())) : Ref<Texture2D>();
	const Ref<Image> image = uvs->draw_layout(texture.is_valid() ? MAX(texture->get_width(), texture->get_height()) : 1024);
	ERR_FAIL_COND(image.is_null());
	ERR_FAIL_COND_MSG(image->save_png(p_path) != OK, "Could not save " + p_path);
	EditorFileSystem::get_singleton()->update_file(p_path);
	status->set_text(vformat(TTR("Saved %s"), p_path));
}

// In the 3D view, a click picks a face or marks an edge as a seam.
EditorPlugin::AfterGUIInput UVEditorPlugin::forward_3d_gui_input(Camera3D *p_camera, const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	MeshInstance3D *target = _target();
	if (!toggle->is_pressed() || uvs.is_null() || !target || click_3d->get_selected() == CLICK_NOTHING || button.is_null() || button->get_button_index() != MouseButton::LEFT) {
		return AFTER_GUI_INPUT_PASS;
	}
	if (!button->is_pressed()) {
		return AFTER_GUI_INPUT_STOP;
	}
	const Transform3D to_mesh = target->get_global_transform().affine_inverse();
	const Vector3 origin = to_mesh.xform(p_camera->project_ray_origin(button->get_position()));
	const Vector3 direction = to_mesh.basis.xform(p_camera->project_ray_normal(button->get_position())).normalized();
	int hit = -1;
	float best = Math::INF;
	for (int face = 0; face < uvs->get_face_count(); face++) {
		Vector3 at;
		if (Geometry3D::ray_intersects_triangle(origin, direction, uvs->get_position(face * 3), uvs->get_position(face * 3 + 1), uvs->get_position(face * 3 + 2), &at) && origin.distance_squared_to(at) < best) {
			best = origin.distance_squared_to(at);
			hit = face;
		}
	}
	if (hit < 0) {
		return AFTER_GUI_INPUT_STOP;
	}
	if (click_3d->get_selected() == CLICK_FACES) {
		uvs->select_face(hit, button->is_shift_pressed());
		_changed_selection();
		return AFTER_GUI_INPUT_STOP;
	}
	int nearest = 0;
	float distance = Math::INF;
	for (int j = 0; j < 3; j++) {
		const Point2 a = p_camera->unproject_position(target->get_global_transform().xform(uvs->get_position(hit * 3 + j)));
		const Point2 b = p_camera->unproject_position(target->get_global_transform().xform(uvs->get_position(hit * 3 + (j + 1) % 3)));
		const float to_edge = Geometry2D::get_closest_point_to_segment(button->get_position(), a, b).distance_to(button->get_position());
		if (to_edge < distance) {
			distance = to_edge;
			nearest = j;
		}
	}
	const int a = hit * 3 + nearest;
	const int b = hit * 3 + (nearest + 1) % 3;
	uvs->set_seam(a, b, !uvs->is_seam(a, b));
	_commit(TTR("Mark UV Seam"));
	return AFTER_GUI_INPUT_STOP;
}

void UVEditorPlugin::forward_3d_draw_over_viewport(Control *p_overlay) {
	const MeshInstance3D *target = _target();
	if (!toggle->is_pressed() || uvs.is_null() || !target) {
		return;
	}
	const Camera3D *camera = _editor_camera();
	if (!camera) {
		return;
	}
	const Transform3D to_world = target->get_global_transform();
	Vector<Point2> picked;
	Vector<Point2> seams;
	for (int face = 0; face < uvs->get_face_count(); face++) {
		for (int j = 0; j < 3; j++) {
			const int a = face * 3 + j;
			const int b = face * 3 + (j + 1) % 3;
			const bool seam = uvs->is_seam(a, b);
			const bool chosen = uvs->is_face_selected(face);
			if (!seam && !chosen) {
				continue;
			}
			const Vector3 from = to_world.xform(uvs->get_position(a));
			const Vector3 to = to_world.xform(uvs->get_position(b));
			if (camera->is_position_behind(from) || camera->is_position_behind(to)) {
				continue;
			}
			Vector<Point2> &into = seam ? seams : picked;
			if (into.size() < 20000) {
				into.push_back(camera->unproject_position(from));
				into.push_back(camera->unproject_position(to));
			}
		}
	}
	if (!picked.is_empty()) {
		p_overlay->draw_multiline(picked, PICKED, 1.5 * EDSCALE);
	}
	if (!seams.is_empty()) {
		p_overlay->draw_multiline(seams, Color(1.0, 0.15, 0.15), 2.5 * EDSCALE);
	}
}

void UVEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_INTERNAL_PROCESS: {
			const MeshInstance3D *target = _target();
			// The dock's own close button ends it too.
			if (!dock->is_dock_open()) {
				toggle->set_pressed(false);
			} else if ((target ? target->get_mesh() : Ref<Mesh>()) != seen_mesh) {
				_load(false); // Undone, redone or replaced.
				update_overlays();
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			toggle->set_pressed(false);
			remove_dock(dock);
			dock->queue_free();
		} break;
	}
}

UVEditorPlugin::UVEditorPlugin() {
	toggle = memnew(Button);
	toggle->set_text(TTRC("UV Editor"));
	toggle->set_theme_type_variation(SceneStringName(FlatButton));
	toggle->set_toggle_mode(true);
	toggle->set_focus_mode(Control::FOCUS_NONE);
	toggle->connect(SceneStringName(toggled), callable_mp(this, &UVEditorPlugin::_toggled));
	add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU, toggle);
	toggle->hide();

	dock = memnew(EditorDock);
	dock->set_name(TTRC("UV Editor"));
	dock->set_title(TTRC("UV Editor"));
	dock->set_icon_name("MeshTexture");
	dock->set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	dock->set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	dock->set_global(false);
	dock->set_transient(true);
	dock->set_closable(true);
	dock->set_custom_minimum_size(Size2(0, 320) * EDSCALE);

	VBoxContainer *column = memnew(VBoxContainer);
	dock->add_child(column);
	HFlowContainer *bar = memnew(HFlowContainer);
	column->add_child(bar);

	surfaces = memnew(OptionButton);
	surfaces->set_tooltip_text(TTRC("Which surface of the mesh."));
	surfaces->set_auto_translate_mode(Node::AUTO_TRANSLATE_MODE_DISABLED);
	surfaces->connect(SceneStringName(item_selected), callable_mp(this, &UVEditorPlugin::_surface_chosen));
	bar->add_child(surfaces);
	channel = memnew(OptionButton);
	channel->add_item("UV1");
	channel->add_item("UV2");
	channel->set_tooltip_text(TTRC("UV1 carries the textures; UV2 is for lightmaps."));
	channel->connect(SceneStringName(item_selected), callable_mp(this, &UVEditorPlugin::_surface_chosen));
	bar->add_child(channel);
	mode = memnew(OptionButton);
	mode->add_item(TTRC("Points"));
	mode->add_item(TTRC("Edges"));
	mode->add_item(TTRC("Faces"));
	mode->add_item(TTRC("Islands"));
	mode->connect(SceneStringName(item_selected), callable_mp(this, &UVEditorPlugin::_mode_chosen));
	bar->add_child(mode);

	MenuButton *unwrap = memnew(MenuButton);
	unwrap->set_text(TTRC("Unwrap"));
	unwrap->set_flat(false);
	PopupMenu *menu = unwrap->get_popup();
	menu->add_item(TTRC("Smart Unwrap"), 100);
	menu->add_item(TTRC("Unwrap Along Seams"), 101);
	menu->add_separator();
	menu->add_item(TTRC("Project From View"), MeshUVs::PROJECT_VIEW);
	menu->add_item(TTRC("Project Along X"), MeshUVs::PROJECT_X);
	menu->add_item(TTRC("Project Along Y"), MeshUVs::PROJECT_Y);
	menu->add_item(TTRC("Project Along Z"), MeshUVs::PROJECT_Z);
	menu->add_item(TTRC("Box"), MeshUVs::PROJECT_BOX);
	menu->add_item(TTRC("Cylinder"), MeshUVs::PROJECT_CYLINDER);
	menu->add_item(TTRC("Sphere"), MeshUVs::PROJECT_SPHERE);
	menu->add_separator();
	menu->add_item(TTRC("Pack Islands"), 102);
	menu->connect(SceneStringName(id_pressed), callable_mp(this, &UVEditorPlugin::_unwrap_chosen));
	bar->add_child(unwrap);

	MenuButton *edit_menu = memnew(MenuButton);
	edit_menu->set_text(TTRC("Edit"));
	edit_menu->set_flat(false);
	menu = edit_menu->get_popup();
	menu->add_item(TTRC("Rotate 90 Degrees"), 0);
	menu->add_item(TTRC("Flip Horizontally"), 1);
	menu->add_item(TTRC("Flip Vertically"), 2);
	menu->add_item(TTRC("Weld"), 3);
	menu->add_item(TTRC("Split Faces"), 4);
	menu->add_item(TTRC("Snap to Pixels"), 5);
	menu->add_separator();
	menu->add_item(TTRC("Seams From Islands"), 6);
	menu->add_item(TTRC("Clear Seams"), 7);
	menu->connect(SceneStringName(id_pressed), callable_mp(this, &UVEditorPlugin::_edit_chosen));
	bar->add_child(edit_menu);

	click_3d = memnew(OptionButton);
	click_3d->add_item(TTRC("3D Click: Nothing"));
	click_3d->add_item(TTRC("3D Click: Selects Faces"));
	click_3d->add_item(TTRC("3D Click: Marks Seams"));
	bar->add_child(click_3d);
	checker = memnew(CheckBox);
	checker->set_text(TTRC("Checker on Model"));
	checker->connect(SceneStringName(toggled), callable_mp(this, &UVEditorPlugin::_checker_toggled));
	bar->add_child(checker);
	Button *save = memnew(Button);
	save->set_text(TTRC("Save Layout..."));
	save->set_tooltip_text(TTRC("Save the lines as a PNG, to paint over."));
	save->connect(SceneStringName(pressed), callable_mp(this, &UVEditorPlugin::_save_pressed));
	bar->add_child(save);

	canvas = memnew(UVCanvas);
	canvas->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	canvas->connect("edited", callable_mp(this, &UVEditorPlugin::_edited));
	canvas->connect("selection_changed", callable_mp(this, &UVEditorPlugin::_changed_selection));
	column->add_child(canvas);

	status = memnew(Label);
	status->set_clip_text(true);
	column->add_child(status);

	add_dock(dock);
	dock->close();

	save_dialog = memnew(EditorFileDialog);
	save_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	save_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	save_dialog->add_filter("*.png", "PNG");
	save_dialog->connect("file_selected", callable_mp(this, &UVEditorPlugin::_save_layout));
	dock->add_child(save_dialog);
}
