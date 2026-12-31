#include "vrm_import.h"

#include "scene/3d/bone_attachment_3d.h"
#include "scene/resources/3d/skin.h"
#include "scene/resources/skeleton_profile.h"

static const Basis ROTATE_180 = Basis(Vector3(-1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, -1));

static void _turn_mesh(const Ref<ImporterMesh> &p_mesh) {
	struct Surface {
		Mesh::PrimitiveType primitive;
		Array arrays;
		TypedArray<Array> shapes;
		Ref<Material> material;
		String name;
		uint64_t format;
	};
	const Vector3 flip(-1, 1, -1);

	const auto turn = [&](Array &r_arrays) {
		for (const int slot : { (int)Mesh::ARRAY_VERTEX, (int)Mesh::ARRAY_NORMAL }) {
			if (r_arrays[slot].get_type() == Variant::PACKED_VECTOR3_ARRAY) {
				Vector<Vector3> values = r_arrays[slot];
				Vector3 *w = values.ptrw();
				for (int i = 0; i < values.size(); i++) {
					w[i] *= flip;
				}
				r_arrays[slot] = values;
			}
		}
		if (r_arrays[Mesh::ARRAY_TANGENT].get_type() == Variant::PACKED_FLOAT32_ARRAY) {
			Vector<float> tangents = r_arrays[Mesh::ARRAY_TANGENT];
			float *w = tangents.ptrw();
			for (int i = 0; i + 3 < tangents.size(); i += 4) {
				w[i] = -w[i];
				w[i + 2] = -w[i + 2];
			}
			r_arrays[Mesh::ARRAY_TANGENT] = tangents;
		}
	};

	Vector<String> shape_names;
	for (int i = 0; i < p_mesh->get_blend_shape_count(); i++) {
		shape_names.push_back(p_mesh->get_blend_shape_name(i));
	}
	const Mesh::BlendShapeMode mode = p_mesh->get_blend_shape_mode();

	Vector<Surface> surfaces;
	for (int i = 0; i < p_mesh->get_surface_count(); i++) {
		Surface surface;
		surface.primitive = p_mesh->get_surface_primitive_type(i);
		surface.format = p_mesh->get_surface_format(i);
		surface.arrays = p_mesh->get_surface_arrays(i);
		surface.name = p_mesh->get_surface_name(i);
		surface.material = p_mesh->get_surface_material(i);
		turn(surface.arrays);
		for (int j = 0; j < shape_names.size(); j++) {
			Array shape = p_mesh->get_surface_blend_shape_arrays(i, j);
			turn(shape);
			shape.resize(Mesh::ARRAY_MAX);
			surface.shapes.push_back(shape);
		}
		surfaces.push_back(surface);
	}

	p_mesh->clear();
	for (const String &name : shape_names) {
		p_mesh->add_blend_shape(name);
	}
	p_mesh->set_blend_shape_mode(mode);
	for (const Surface &surface : surfaces) {
		p_mesh->add_surface(surface.primitive, surface.arrays, surface.shapes, Dictionary(), surface.material, surface.name, surface.format);
	}
}

static void _turn_node(Node3D *p_node, HashSet<Ref<ImporterMesh>> &r_meshes, HashSet<Ref<Skin>> &r_skins) {
	const Transform3D turn(ROTATE_180, Vector3());
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(p_node);
	if (skeleton) {
		const Quaternion q = ROTATE_180.get_rotation_quaternion();
		for (int i = 0; i < skeleton->get_bone_count(); i++) {
			const Transform3D rest = turn * skeleton->get_bone_rest(i) * turn;
			skeleton->set_bone_rest(i, rest);
			skeleton->set_bone_pose_rotation(i, q * skeleton->get_bone_pose_rotation(i) * q);
			skeleton->set_bone_pose_scale(i, Vector3(1, 1, 1));
			skeleton->set_bone_pose_position(i, rest.origin);
		}
	}
	p_node->set_transform(turn * p_node->get_transform() * turn);
	ImporterMeshInstance3D *instance = Object::cast_to<ImporterMeshInstance3D>(p_node);
	if (instance) {
		if (instance->get_mesh().is_valid()) {
			r_meshes.insert(instance->get_mesh());
		}
		if (instance->get_skin().is_valid()) {
			r_skins.insert(instance->get_skin());
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		Node3D *child = Object::cast_to<Node3D>(p_node->get_child(i));
		if (child) {
			_turn_node(child, r_meshes, r_skins);
		}
	}
}

// VRM 0.x models face backwards (the specification flipped Z instead of X).
void vrm_rotate_180(Node3D *p_root) {
	HashSet<Ref<ImporterMesh>> meshes;
	HashSet<Ref<Skin>> skins;
	_turn_node(p_root, meshes, skins);
	for (const Ref<ImporterMesh> &mesh : meshes) {
		_turn_mesh(mesh);
	}
	const Transform3D turn(ROTATE_180, Vector3());
	for (const Ref<Skin> &skin : skins) {
		for (int i = 0; i < skin->get_bind_count(); i++) {
			skin->set_bind_pose(i, turn * skin->get_bind_pose(i) * turn);
		}
	}
}

// Moves the transforms above the skeleton into its bones.
static Vector3 _apply_node_transforms(Skeleton3D *p_skeleton) {
	Transform3D global;
	for (Node3D *node = p_skeleton; node; node = Object::cast_to<Node3D>(node->get_parent())) {
		global = node->get_transform() * global;
		node->set_transform(Transform3D());
	}
	global.origin = Vector3();
	const Vector3 scale = global.basis.get_scale();

	Vector<int> queue = p_skeleton->get_parentless_bones();
	const Transform3D turn(global.basis.orthonormalized(), Vector3());
	for (const int bone : queue) {
		p_skeleton->set_bone_rest(bone, turn * p_skeleton->get_bone_rest(bone));
	}
	for (int i = 0; i < queue.size(); i++) {
		const int bone = queue[i];
		queue.append_array(p_skeleton->get_bone_children(bone));
		const Transform3D rest = p_skeleton->get_bone_rest(bone);
		p_skeleton->set_bone_rest(bone, Transform3D(rest.basis, rest.origin * scale));
		p_skeleton->set_bone_pose_position(bone, rest.origin * scale);
		p_skeleton->set_bone_pose_rotation(bone, rest.basis.get_rotation_quaternion());
		p_skeleton->set_bone_pose_scale(bone, rest.basis.get_scale());
	}
	return scale;
}

// Renames the bones to the humanoid profile's names, and adds a Root bone.
static void _rename_bones(VRMImport &p_import) {
	Skeleton3D *skeleton = p_import.skeleton;
	const Ref<BoneMap> &map = p_import.bone_map;
	const Ref<SkeletonProfile> profile = map->get_profile();
	const Vector<Ref<GLTFNode>> nodes = p_import.state->get_nodes();

	// A bone outside the mapping may already use a profile name.
	for (int i = 0; i < skeleton->get_bone_count(); i++) {
		const String name = skeleton->get_bone_name(i);
		if (profile->find_bone(name) < 0 || map->find_profile_bone_name(name) != StringName()) {
			continue;
		}
		const StringName wanted_by = map->get_skeleton_bone_name(name);
		if (wanted_by == StringName()) {
			continue;
		}
		String free = name + "_";
		while (skeleton->find_bone(free) >= 0) {
			free += "_";
		}
		skeleton->set_bone_name(i, free);
		for (const Ref<GLTFNode> &node : nodes) {
			if (node->get_name() == name) {
				node->set_name(free);
			}
		}
	}

	for (int i = 0; i < skeleton->get_bone_count(); i++) {
		const StringName name = map->find_profile_bone_name(skeleton->get_bone_name(i));
		if (name != StringName()) {
			skeleton->set_bone_name(i, name);
		}
	}

	if (skeleton->find_bone("Root") < 0) {
		const Vector<int> roots = skeleton->get_parentless_bones();
		skeleton->add_bone("Root");
		const int root = skeleton->find_bone("Root");
		for (const int bone : roots) {
			skeleton->set_bone_parent(bone, root);
		}
	}

	for (const Ref<GLTFNode> &node : nodes) {
		const StringName name = map->find_profile_bone_name(node->get_name());
		if (name != StringName()) {
			node->set_name(name);
		}
	}

	HashSet<Ref<Skin>> renamed;
	const TypedArray<Node> instances = p_import.root->find_children("*", "ImporterMeshInstance3D");
	for (int i = 0; i < instances.size(); i++) {
		ImporterMeshInstance3D *instance = Object::cast_to<ImporterMeshInstance3D>(instances[i]);
		const Ref<Skin> skin = instance->get_skin();
		if (skin.is_null() || renamed.has(skin) || instance->get_node_or_null(instance->get_skeleton_path()) != skeleton) {
			continue;
		}
		renamed.insert(skin);
		for (int j = 0; j < skin->get_bind_count(); j++) {
			const StringName bind = skin->get_bind_name(j);
			if (bind == StringName()) {
				if (skin->get_bind_bone(j) >= 0) {
					break; // Bound by index: nothing to rename.
				}
				continue;
			}
			const StringName name = map->find_profile_bone_name(bind);
			if (name != StringName()) {
				skin->set_bind_name(j, name);
			}
		}
	}

	skeleton->set_name("GeneralSkeleton");
	skeleton->set_unique_name_in_owner(true);
}

// Gives the humanoid bones the profile's rest orientations.
static void _orient_bones(VRMImport &p_import, Vector<Transform3D> &r_old_rests) {
	Skeleton3D *skeleton = p_import.skeleton;
	const Ref<SkeletonProfile> profile = p_import.bone_map->get_profile();

	Vector<Basis> reference;
	reference.resize(profile->get_bone_size());
	Vector<bool> known;
	known.resize_initialized(profile->get_bone_size());
	for (int pass = 0; pass < profile->get_bone_size(); pass++) {
		bool changed = false;
		for (int i = 0; i < profile->get_bone_size(); i++) {
			if (known[i]) {
				continue;
			}
			const int parent = profile->find_bone(profile->get_bone_parent(i));
			if (parent >= 0 && !known[parent]) {
				continue;
			}
			reference.write[i] = (parent < 0 ? Basis() : reference[parent]) * profile->get_reference_pose(i).basis;
			known.write[i] = true;
			changed = true;
		}
		if (!changed) {
			break;
		}
	}

	r_old_rests.clear();
	p_import.file_rests.clear();
	for (int i = 0; i < skeleton->get_bone_count(); i++) {
		p_import.file_rests.push_back(skeleton->get_bone_rest(i).basis);
		r_old_rests.push_back(skeleton->get_bone_global_rest(i));
	}

	Vector<Basis> &diffs = p_import.pose_diffs;
	diffs.clear();
	diffs.resize(skeleton->get_bone_count());

	Vector<int> queue = skeleton->get_parentless_bones();
	for (int i = 0; i < queue.size(); i++) {
		const int bone = queue[i];
		queue.append_array(skeleton->get_bone_children(bone));
		const int parent = skeleton->get_bone_parent(bone);

		Basis target;
		const int profile_bone = profile->find_bone(skeleton->get_bone_name(bone));
		if (profile_bone >= 0) {
			const Basis parent_global = parent >= 0 ? skeleton->get_bone_global_rest(parent).basis : Basis();
			target = parent_global.inverse() * reference[profile_bone];
		}

		const Transform3D rest = skeleton->get_bone_rest(bone);
		const Basis parent_diff = parent >= 0 ? diffs[parent] : Basis();
		diffs.write[bone] = target.inverse() * parent_diff * rest.basis;
		skeleton->set_bone_rest(bone, Transform3D(target, parent_diff.xform(rest.origin)));
	}
}

// Rebinds skins and attached nodes to the new bone axes.
static void _rebind(VRMImport &p_import, const Vector<Transform3D> &p_old_rests) {
	Skeleton3D *skeleton = p_import.skeleton;
	const Transform3D scale(Basis::from_scale(p_import.scale), Vector3());

	const auto adjustment = [&](int p_bone) {
		return (skeleton->get_bone_global_rest(p_bone).affine_inverse() * p_old_rests[p_bone]).scaled(p_import.scale);
	};

	HashSet<Ref<Skin>> done;
	const TypedArray<Node> instances = p_import.root->find_children("*", "ImporterMeshInstance3D");
	for (int i = 0; i < instances.size(); i++) {
		ImporterMeshInstance3D *instance = Object::cast_to<ImporterMeshInstance3D>(instances[i]);
		const Ref<Skin> skin = instance->get_skin();
		if (skin.is_null() || done.has(skin) || instance->get_node_or_null(instance->get_skeleton_path()) != skeleton) {
			continue;
		}
		done.insert(skin);
		for (int j = 0; j < skin->get_bind_count(); j++) {
			StringName name = skin->get_bind_name(j);
			if (name == StringName()) {
				name = skeleton->get_bone_name(skin->get_bind_bone(j));
			}
			const int bone = skeleton->find_bone(name);
			if (bone >= 0 && bone < p_old_rests.size()) {
				skin->set_bind_pose(j, adjustment(bone) * skin->get_bind_pose(j));
			}
		}
	}

	for (int i = 0; i < skeleton->get_child_count(); i++) {
		BoneAttachment3D *attachment = Object::cast_to<BoneAttachment3D>(skeleton->get_child(i));
		if (!attachment) {
			continue;
		}
		int bone = attachment->get_bone_idx();
		if (bone < 0) {
			bone = skeleton->find_bone(attachment->get_bone_name());
		}
		if (bone < 0 || bone >= p_old_rests.size()) {
			continue;
		}
		const Transform3D adjust = adjustment(bone);
		for (int j = 0; j < attachment->get_child_count(); j++) {
			Node3D *child = Object::cast_to<Node3D>(attachment->get_child(j));
			if (child) {
				child->set_transform(adjust * child->get_transform());
			}
		}
	}

	for (int i = 0; i < skeleton->get_bone_count(); i++) {
		const Transform3D rest = skeleton->get_bone_rest(i);
		skeleton->set_bone_pose_position(i, rest.origin);
		skeleton->set_bone_pose_rotation(i, rest.basis.get_rotation_quaternion());
		skeleton->set_bone_pose_scale(i, rest.basis.get_scale());
	}
}

void vrm_retarget(VRMImport &p_import) {
	p_import.scale = _apply_node_transforms(p_import.skeleton);
	_rename_bones(p_import);
	Vector<Transform3D> old_rests;
	_orient_bones(p_import, old_rests);
	_rebind(p_import, old_rests);

	const int hips = p_import.skeleton->find_bone("Hips");
	if (hips >= 0) {
		const real_t height = Math::abs(p_import.skeleton->get_bone_global_rest(hips).origin.y);
		p_import.skeleton->set_motion_scale(height < 0.0001 ? 1.0 : height);
	}
}
