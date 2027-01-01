#include "vrm_import.h"

#include "../vrm_constraints_3d.h"
#include "../vrm_spring_bones_3d.h"

#include "modules/gltf/structures/gltf_node.h"
#include "scene/3d/bone_attachment_3d.h"
#include "scene/resources/3d/skin.h"

static Vector3 _vector(const Variant &p_value) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_value;
		return Vector3(d.get("x", 0.0), d.get("y", 0.0), d.get("z", 0.0));
	}
	const Array a = p_value;
	return a.size() < 3 ? Vector3() : Vector3(a[0], a[1], a[2]);
}

static String _bone_name(const VRMImport &p_import, int p_node) {
	const int bone = p_import.bone_of(p_node);
	return bone < 0 ? String() : String(p_import.skeleton->get_bone_name(bone));
}

// First person view.

// The mesh without the triangles that the given bones move. Returns the mesh
// itself when there are none, and nothing when every triangle goes.
static Ref<ImporterMesh> _without_head(const Ref<ImporterMesh> &p_mesh, const Ref<Skin> &p_skin, const HashSet<String> &p_names, const HashSet<int> &p_bones) {
	HashSet<int> hidden_binds;
	for (int i = 0; i < p_skin->get_bind_count(); i++) {
		const StringName name = p_skin->get_bind_name(i);
		if (name != StringName() ? p_names.has(name) : p_bones.has(p_skin->get_bind_bone(i))) {
			hidden_binds.insert(i);
		}
	}

	Ref<ImporterMesh> result;
	result.instantiate();
	result->set_blend_shape_mode(p_mesh->get_blend_shape_mode());
	result->set_lightmap_size_hint(p_mesh->get_lightmap_size_hint());
	result->set_name(p_mesh->get_name() + "_HeadHidden");
	for (int i = 0; i < p_mesh->get_blend_shape_count(); i++) {
		result->add_blend_shape(p_mesh->get_blend_shape_name(i));
	}

	bool hid_something = false;
	for (int i = 0; i < p_mesh->get_surface_count(); i++) {
		Array arrays = p_mesh->get_surface_arrays(i).duplicate();
		const Vector<Vector3> vertices = arrays[Mesh::ARRAY_VERTEX];
		if (!vertices.is_empty() && arrays[Mesh::ARRAY_BONES].get_type() == Variant::PACKED_INT32_ARRAY &&
				arrays[Mesh::ARRAY_WEIGHTS].get_type() == Variant::PACKED_FLOAT32_ARRAY) {
			const Vector<int> bones = arrays[Mesh::ARRAY_BONES];
			const Vector<float> weights = arrays[Mesh::ARRAY_WEIGHTS];
			const int per_vertex = bones.size() / vertices.size();
			Vector<bool> hidden;
			hidden.resize_initialized(vertices.size());
			bool any = false;
			for (int v = 0; v < vertices.size(); v++) {
				for (int j = 0; j < per_vertex; j++) {
					if (!Math::is_zero_approx(weights[v * per_vertex + j]) && hidden_binds.has(bones[v * per_vertex + j])) {
						hidden.write[v] = true;
						any = true;
						break;
					}
				}
			}
			if (any && p_mesh->get_surface_primitive_type(i) == Mesh::PRIMITIVE_TRIANGLES) {
				hid_something = true;
				const Vector<int> indices = arrays[Mesh::ARRAY_INDEX];
				Vector<int> kept;
				for (int t = 0; t + 2 < indices.size(); t += 3) {
					if (!hidden[indices[t]] && !hidden[indices[t + 1]] && !hidden[indices[t + 2]]) {
						kept.push_back(indices[t]);
						kept.push_back(indices[t + 1]);
						kept.push_back(indices[t + 2]);
					}
				}
				if (kept.is_empty()) {
					continue;
				}
				arrays[Mesh::ARRAY_INDEX] = kept;
			}
		}
		TypedArray<Array> shapes;
		for (int j = 0; j < p_mesh->get_blend_shape_count(); j++) {
			shapes.push_back(p_mesh->get_surface_blend_shape_arrays(i, j));
		}
		result->add_surface(p_mesh->get_surface_primitive_type(i), arrays, shapes, Dictionary(), p_mesh->get_surface_material(i), p_mesh->get_surface_name(i), p_mesh->get_surface_format(i));
	}

	if (!hid_something) {
		return p_mesh;
	}
	return result->get_surface_count() ? result : Ref<ImporterMesh>();
}

static ImporterMeshInstance3D *_add_copy(ImporterMeshInstance3D *p_of, const String &p_suffix, const Ref<ImporterMesh> &p_mesh) {
	ImporterMeshInstance3D *copy = memnew(ImporterMeshInstance3D);
	copy->set_name(String(p_of->get_name()) + p_suffix);
	copy->set_skin(p_of->get_skin());
	copy->set_mesh(p_mesh);
	copy->set_skeleton_path(p_of->get_skeleton_path());
	copy->set_transform(p_of->get_transform());
	copy->set_layer_mask(p_of->get_layer_mask());
	copy->set_meta("vrm_first_person_flag", "head_removed");
	p_of->add_sibling(copy);
	copy->set_owner(p_of->get_owner());
	return copy;
}

static void _hide_head(VRMImport &p_import, const HashMap<int, String> &p_flags, int p_head) {
	// The head and everything on it.
	HashSet<String> names;
	HashSet<int> bones;
	Vector<int> queue;
	if (p_head >= 0) {
		queue.push_back(p_head);
	}
	for (int i = 0; i < queue.size(); i++) {
		queue.append_array(p_import.skeleton->get_bone_children(queue[i]));
		bones.insert(queue[i]);
		names.insert(p_import.skeleton->get_bone_name(queue[i]));
	}

	const int method = p_import.head_hiding;
	if (method == VRM_HIDE_NOTHING) {
		return;
	}
	const int first = p_import.first_person_layers;
	const int third = p_import.third_person_layers;

	const int count = p_import.state->get_nodes().size();
	for (int i = 0; i < count; i++) {
		ImporterMeshInstance3D *instance = p_import.mesh_instance_of_node(i);
		if (!instance || instance->get_mesh().is_null()) {
			continue;
		}
		String flag = p_flags.has(i) ? p_flags[i] : String("auto");
		const Ref<ImporterMesh> mesh = instance->get_mesh();
		Ref<ImporterMesh> headless = mesh;

		if (flag == "auto" && method != VRM_HIDE_THIRD_PERSON_ONLY) {
			if (instance->get_skin().is_null()) {
				BoneAttachment3D *attachment = Object::cast_to<BoneAttachment3D>(instance->get_parent());
				if (attachment && names.has(attachment->get_bone_name())) {
					flag = "thirdPersonOnly";
				}
			} else {
				headless = _without_head(mesh, instance->get_skin(), names, bones);
				if (headless.is_null()) {
					flag = "thirdPersonOnly";
					headless = mesh;
				} else if (headless == mesh) {
					flag = "both";
				}
			}
		}

		int mask = first | third;
		if (flag == "thirdPersonOnly") {
			mask = third;
			if (method == VRM_HIDE_FIRST_PERSON_ONLY) {
				instance->set_mesh(Ref<ImporterMesh>());
				continue;
			}
		} else if (flag == "firstPersonOnly") {
			mask = first;
			if (method == VRM_HIDE_THIRD_PERSON_ONLY) {
				instance->set_mesh(Ref<ImporterMesh>());
				continue;
			}
		}
		instance->set_meta("vrm_first_person_flag", flag);

		if (method == VRM_HIDE_FIRST_PERSON_ONLY_WITH_SHADOW) {
			if (flag == "firstPersonOnly") {
				instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
			} else if (flag == "thirdPersonOnly") {
				instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_SHADOWS_ONLY);
			}
		}

		ImporterMeshInstance3D *without = nullptr;
		if (flag == "auto" && headless != mesh) {
			if (method == VRM_HIDE_FIRST_PERSON_ONLY) {
				instance->set_mesh(headless);
			} else {
				without = _add_copy(instance, " (Headless)", headless);
				p_import.head_hidden.insert(instance, without);
				mask = third;
				if (method == VRM_HIDE_FIRST_PERSON_ONLY_WITH_SHADOW) {
					instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_SHADOWS_ONLY);
				}
			}
		}

		ImporterMeshInstance3D *shadow = nullptr;
		if (method == VRM_HIDE_BOTH_LAYERS_WITH_SHADOW && (flag == "thirdPersonOnly" || without)) {
			shadow = _add_copy(instance, " (Shadow)", mesh);
			shadow->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_SHADOWS_ONLY);
			if (without) {
				p_import.head_hidden.insert(shadow, without);
			}
			p_import.head_hidden.insert(instance, shadow);
		}

		if (first != 0 && mask != 0 && (method == VRM_HIDE_BOTH_LAYERS || method == VRM_HIDE_BOTH_LAYERS_WITH_SHADOW)) {
			const int layers = instance->get_layer_mask();
			const bool unset = !(layers & first) || !(layers & third);
			for (ImporterMeshInstance3D *copy : { without, shadow }) {
				if (copy) {
					copy->set_layer_mask(unset ? first : layers & first);
				}
			}
			instance->set_layer_mask(unset ? mask : layers & mask);
		}
	}
}

void vrm_setup_first_person(VRMImport &p_import) {
	const Dictionary first_person = p_import.vrm.get("firstPerson", Dictionary());
	const int head = p_import.bone_of(p_import.human_bones.has("head") ? p_import.human_bones["head"] : -1);
	if (head < 0) {
		return;
	}

	// Where the eyes look from, as a node on the head.
	Vector3 offset;
	bool has_offset = false;
	if (p_import.is_vrm_0) {
		if (first_person.has("firstPersonBoneOffset")) {
			offset = Vector3(-1, 1, 1) * _vector(first_person["firstPersonBoneOffset"]);
			has_offset = true;
		}
	} else {
		const Dictionary look_at = p_import.vrm.get("lookAt", Dictionary());
		if (look_at.has("offsetFromHeadBone")) {
			offset = _vector(look_at["offsetFromHeadBone"]);
			has_offset = true;
		}
	}
	if (has_offset) {
		offset = p_import.pose_diffs[head].xform(offset * p_import.scale.abs());
	} else {
		const int left = p_import.bone_of(p_import.human_bones.has("leftEye") ? p_import.human_bones["leftEye"] : -1);
		const int right = p_import.bone_of(p_import.human_bones.has("rightEye") ? p_import.human_bones["rightEye"] : -1);
		if (left >= 0 && right >= 0) {
			offset = p_import.skeleton->get_bone_rest(left).origin.lerp(p_import.skeleton->get_bone_rest(right).origin, 0.5);
		}
	}
	p_import.look_offset = offset;

	BoneAttachment3D *attachment = nullptr;
	for (int i = 0; i < p_import.skeleton->get_child_count(); i++) {
		BoneAttachment3D *child = Object::cast_to<BoneAttachment3D>(p_import.skeleton->get_child(i));
		if (child && child->get_bone_name() == "Head") {
			attachment = child;
			break;
		}
	}
	if (!attachment) {
		attachment = memnew(BoneAttachment3D);
		attachment->set_name("Head");
		p_import.skeleton->add_child(attachment, true);
		attachment->set_owner(p_import.root);
		attachment->set_bone_name("Head");
	}
	Node3D *eyes = memnew(Node3D);
	eyes->set_name("LookOffset");
	attachment->add_child(eyes, true);
	eyes->set_owner(p_import.root);
	eyes->set_position(offset);
	eyes->set_unique_name_in_owner(true);

	// Which meshes the file marks for one view or the other.
	HashMap<int, String> flags;
	const Array annotations = first_person.get("meshAnnotations", Array());
	const Vector<Ref<GLTFNode>> nodes = p_import.state->get_nodes();
	for (int i = 0; i < annotations.size(); i++) {
		const Dictionary annotation = annotations[i];
		if (p_import.is_vrm_0) {
			String flag = annotation.get("firstPersonFlag", "Auto");
			flag = flag.left(1).to_lower() + flag.substr(1);
			const int mesh = annotation.get("mesh", -1);
			for (int j = 0; j < nodes.size(); j++) {
				if (mesh >= 0 && nodes[j]->get_mesh() == mesh) {
					flags[j] = flag;
				}
			}
		} else {
			flags[int(annotation.get("node", -1))] = annotation.get("type", "auto");
		}
	}
	int hidden_from = head;
	if (p_import.is_vrm_0) {
		const int chosen = p_import.bone_of(first_person.get("firstPersonBone", -1));
		if (chosen >= 0) {
			hidden_from = chosen;
		}
	}
	_hide_head(p_import, flags, hidden_from);
}

// VRM 1.0 node constraints.

static Vector3 _named_axis(const String &p_name) {
	Vector3 axis;
	const int index = p_name.ends_with("X") ? 0 : (p_name.ends_with("Y") ? 1 : 2);
	axis[index] = p_name.begins_with("Negative") ? -1 : 1;
	return axis;
}

struct PendingConstraint {
	Ref<VRMConstraint> constraint;
	int bone = -1;
	int source = -1;
};

// Whether p_constraint reads something a constraint still waiting will move:
// its source, anything above the source, or for aim anything above the bone.
static bool _must_wait(const Skeleton3D *p_skeleton, const PendingConstraint &p_constraint, const LocalVector<PendingConstraint> &p_pending) {
	LocalVector<int> read;
	for (int bone = p_constraint.source; bone >= 0; bone = p_skeleton->get_bone_parent(bone)) {
		read.push_back(bone);
	}
	if (p_constraint.constraint->get_type() == VRMConstraint::TYPE_AIM) {
		for (int bone = p_skeleton->get_bone_parent(p_constraint.bone); bone >= 0; bone = p_skeleton->get_bone_parent(bone)) {
			read.push_back(bone);
		}
	}
	for (const PendingConstraint &other : p_pending) {
		if (other.bone != p_constraint.bone && read.has(other.bone)) {
			return true;
		}
	}
	return false;
}

void vrm_setup_constraints(VRMImport &p_import) {
	const Array nodes = p_import.json.get("nodes", Array());
	LocalVector<PendingConstraint> pending;

	for (int i = 0; i < nodes.size(); i++) {
		const Dictionary node = nodes[i];
		const Dictionary extensions = node.get("extensions", Dictionary());
		const Dictionary extension = extensions.get("VRMC_node_constraint", Dictionary());
		const Dictionary constraint = extension.get("constraint", Dictionary());
		if (constraint.is_empty()) {
			continue;
		}
		const String kind = constraint.has("roll") ? "roll" : (constraint.has("aim") ? "aim" : (constraint.has("rotation") ? "rotation" : ""));
		if (kind.is_empty()) {
			continue;
		}
		const Dictionary settings = constraint[kind];
		PendingConstraint entry;
		entry.bone = p_import.bone_of(i);
		entry.source = p_import.bone_of(settings.get("source", -1));
		if (entry.bone < 0 || entry.source < 0) {
			WARN_PRINT(vformat("VRM: the constraint on node %d needs two bones and was left out.", i));
			continue;
		}

		entry.constraint.instantiate();
		const String bone_name = p_import.skeleton->get_bone_name(entry.bone);
		entry.constraint->set_name(bone_name);
		entry.constraint->set_bone_name(bone_name);
		entry.constraint->set_source_bone_name(p_import.skeleton->get_bone_name(entry.source));
		entry.constraint->set_weight(settings.get("weight", 1.0));

		// From the file's bone axes to the retargeted ones.
		const Basis bone_diff = p_import.pose_diffs[entry.bone];
		const Basis source_diff = p_import.pose_diffs[entry.source];
		if (kind == "roll") {
			entry.constraint->set_type(VRMConstraint::TYPE_ROLL);
			entry.constraint->set_axis(bone_diff.xform(_named_axis(settings.get("rollAxis", "X"))));
			// A roll compares the two bones through their parents' space.
			const Basis between = p_import.file_rests[entry.bone].inverse() * p_import.file_rests[entry.source];
			entry.constraint->set_source_frame((bone_diff * between * source_diff.inverse()).get_rotation_quaternion());
		} else if (kind == "aim") {
			entry.constraint->set_type(VRMConstraint::TYPE_AIM);
			entry.constraint->set_axis(bone_diff.xform(_named_axis(settings.get("aimAxis", "PositiveX"))));
		} else {
			entry.constraint->set_type(VRMConstraint::TYPE_ROTATION);
			entry.constraint->set_source_frame((bone_diff * source_diff.inverse()).get_rotation_quaternion());
		}
		pending.push_back(entry);
	}
	if (pending.is_empty()) {
		return;
	}

	TypedArray<VRMConstraint> ordered;
	while (!pending.is_empty()) {
		uint32_t next = 0;
		while (next < pending.size() && _must_wait(p_import.skeleton, pending[next], pending)) {
			next++;
		}
		if (next == pending.size()) {
			next = 0; // The file's constraints form a loop: keep its order.
		}
		ordered.push_back(pending[next].constraint);
		pending.remove_at(next);
	}

	VRMConstraints3D *modifier = memnew(VRMConstraints3D);
	modifier->set_name("NodeConstraints");
	p_import.skeleton->add_child(modifier, true);
	modifier->set_owner(p_import.root);
	modifier->set_constraints(ordered);
}

// Spring bones.

static Ref<VRMSpringCollider> _collider(const VRMImport &p_import, int p_bone) {
	Ref<VRMSpringCollider> collider;
	collider.instantiate();
	const String name = p_import.skeleton->get_bone_name(p_bone);
	collider->set_bone_name(name);
	collider->set_name(name);
	return collider;
}

// A point the file gives in a node's space, in the space of its bone.
static Vector3 _bone_point(const VRMImport &p_import, int p_bone, const Vector3 &p_point) {
	return p_import.pose_diffs[p_bone].xform(p_point * p_import.scale.abs());
}

static real_t _length_scale(const VRMImport &p_import) {
	const Vector3 scale = p_import.scale.abs();
	return MAX(scale.x, MAX(scale.y, scale.z));
}

static void _springs_1(const VRMImport &p_import, TypedArray<VRMSpring> &r_springs) {
	const Dictionary extensions = p_import.json.get("extensions", Dictionary());
	const Dictionary data = extensions.get("VRMC_springBone", Dictionary());

	Vector<Ref<VRMSpringCollider>> colliders;
	const Array collider_list = data.get("colliders", Array());
	for (int i = 0; i < collider_list.size(); i++) {
		const Dictionary entry = collider_list[i];
		const int bone = p_import.bone_of(entry.get("node", -1));
		if (bone < 0) {
			colliders.push_back(Ref<VRMSpringCollider>());
			continue;
		}
		const Ref<VRMSpringCollider> collider = _collider(p_import, bone);
		// The extended collider extension replaces the plain shape.
		Dictionary shape = entry.get("shape", Dictionary());
		const Dictionary more = entry.get("extensions", Dictionary());
		if (more.has("VRMC_springBone_extended_collider")) {
			shape = Dictionary(more["VRMC_springBone_extended_collider"]).get("shape", shape);
		}
		const String type = shape.has("capsule") ? "capsule" : (shape.has("plane") ? "plane" : "sphere");
		const Dictionary values = shape.get(type, Dictionary());
		collider->set_offset(_bone_point(p_import, bone, _vector(values.get("offset", Array()))));
		collider->set_radius(double(values.get("radius", 0.0)) * _length_scale(p_import));
		collider->set_inside(values.get("inside", false));
		if (type == "capsule") {
			collider->set_shape(VRMSpringCollider::SHAPE_CAPSULE);
			collider->set_tail(_bone_point(p_import, bone, _vector(values.get("tail", Array()))));
		} else if (type == "plane") {
			collider->set_shape(VRMSpringCollider::SHAPE_PLANE);
			collider->set_normal(p_import.pose_diffs[bone].xform(_vector(values.get("normal", Array({ 0, 0, 1 })))));
		}
		colliders.push_back(collider);
	}

	Vector<Ref<VRMSpringColliderGroup>> groups;
	const Array group_list = data.get("colliderGroups", Array());
	for (int i = 0; i < group_list.size(); i++) {
		const Dictionary entry = group_list[i];
		Ref<VRMSpringColliderGroup> group;
		group.instantiate();
		group->set_name(entry.get("name", ""));
		TypedArray<VRMSpringCollider> members;
		const Array indices = entry.get("colliders", Array());
		for (int j = 0; j < indices.size(); j++) {
			const int index = indices[j];
			if (index >= 0 && index < colliders.size() && colliders[index].is_valid()) {
				members.push_back(colliders[index]);
			}
		}
		group->set_colliders(members);
		groups.push_back(group);
	}

	const Array spring_list = data.get("springs", Array());
	for (int i = 0; i < spring_list.size(); i++) {
		const Dictionary entry = spring_list[i];
		const Array joint_list = entry.get("joints", Array());
		TypedArray<VRMSpringJoint> joints;
		for (int j = 0; j < joint_list.size(); j++) {
			const Dictionary values = joint_list[j];
			const String name = _bone_name(p_import, values.get("node", -1));
			if (name.is_empty()) {
				WARN_PRINT(vformat("VRM: spring %d has a joint that is not a bone.", i));
				continue;
			}
			Ref<VRMSpringJoint> joint;
			joint.instantiate();
			joint->set_bone_name(name);
			joint->set_hit_radius(double(values.get("hitRadius", 0.0)) * _length_scale(p_import));
			joint->set_stiffness(values.get("stiffness", 1.0));
			joint->set_gravity_power(values.get("gravityPower", 0.0));
			joint->set_gravity_direction(_vector(values.get("gravityDir", Array({ 0.0, -1.0, 0.0 }))));
			joint->set_drag(values.get("dragForce", 0.5));
			// Not part of VRM: written by our exporter.
			joint->set_stretch(Dictionary(values.get("extras", Dictionary())).get("paradoxware_stretch", 0.0));
			joints.push_back(joint);
		}
		if (joints.size() < 2) {
			continue;
		}
		Ref<VRMSpring> spring;
		spring.instantiate();
		spring->set_name(entry.get("name", Ref<VRMSpringJoint>(joints[0])->get_bone_name()));
		spring->set_joints(joints);
		spring->set_center_bone_name(_bone_name(p_import, entry.get("center", -1)));
		TypedArray<VRMSpringColliderGroup> used;
		const Array indices = entry.get("colliderGroups", Array());
		for (int j = 0; j < indices.size(); j++) {
			const int index = indices[j];
			if (index >= 0 && index < groups.size()) {
				used.push_back(groups[index]);
			}
		}
		spring->set_collider_groups(used);
		r_springs.push_back(spring);
	}
}

// VRM 0.x names the roots of chains; each branch becomes a chain of its own.
static void _chains(const Skeleton3D *p_skeleton, int p_bone, Vector<Vector<String>> &r_chains, int p_chain) {
	if (p_chain < 0) {
		p_chain = r_chains.size();
		r_chains.push_back(Vector<String>());
	}
	r_chains.write[p_chain].push_back(p_skeleton->get_bone_name(p_bone));
	const Vector<int> children = p_skeleton->get_bone_children(p_bone);
	if (children.is_empty()) {
		r_chains.write[p_chain].push_back(String()); // The 7 cm tail.
		return;
	}
	for (int i = 0; i < children.size(); i++) {
		_chains(p_skeleton, children[i], r_chains, i == 0 ? p_chain : -1);
	}
}

static void _springs_0(const VRMImport &p_import, TypedArray<VRMSpring> &r_springs) {
	const Dictionary data = p_import.vrm.get("secondaryAnimation", Dictionary());
	// VRM 0.x vectors are in Unity's space, on a model that has been turned.
	const Vector3 flip(-1, 1, 1);

	Vector<Ref<VRMSpringColliderGroup>> groups;
	const Array group_list = data.get("colliderGroups", Array());
	for (int i = 0; i < group_list.size(); i++) {
		const Dictionary entry = group_list[i];
		Ref<VRMSpringColliderGroup> group;
		group.instantiate();
		const int bone = p_import.bone_of(entry.get("node", -1));
		TypedArray<VRMSpringCollider> members;
		const Array list = entry.get("colliders", Array());
		for (int j = 0; bone >= 0 && j < list.size(); j++) {
			const Dictionary values = list[j];
			const Ref<VRMSpringCollider> collider = _collider(p_import, bone);
			collider->set_offset(_bone_point(p_import, bone, flip * _vector(values.get("offset", Dictionary()))));
			collider->set_radius(double(values.get("radius", 0.0)) * _length_scale(p_import));
			members.push_back(collider);
		}
		if (bone >= 0) {
			group->set_name(p_import.skeleton->get_bone_name(bone));
		}
		group->set_colliders(members);
		groups.push_back(group);
	}

	const Array bone_groups = data.get("boneGroups", Array());
	for (int i = 0; i < bone_groups.size(); i++) {
		const Dictionary entry = bone_groups[i];
		const Array roots = entry.get("bones", Array());
		Vector<Vector<String>> chains;
		for (int j = 0; j < roots.size(); j++) {
			const int bone = p_import.bone_of(roots[j]);
			if (bone >= 0) {
				_chains(p_import.skeleton, bone, chains, -1);
			}
		}

		TypedArray<VRMSpringColliderGroup> used;
		const Array indices = entry.get("colliderGroups", Array());
		for (int j = 0; j < indices.size(); j++) {
			const int index = indices[j];
			if (index >= 0 && index < groups.size()) {
				used.push_back(groups[index]);
			}
		}
		const String comment = entry.get("comment", "");
		const String center = _bone_name(p_import, entry.get("center", -1));
		const Vector3 gravity = flip * _vector(entry.get("gravityDir", Array({ 0.0, -1.0, 0.0 })));

		for (const Vector<String> &chain : chains) {
			TypedArray<VRMSpringJoint> joints;
			for (const String &name : chain) {
				Ref<VRMSpringJoint> joint;
				joint.instantiate();
				joint->set_bone_name(name);
				joint->set_hit_radius(double(entry.get("hitRadius", 0.02)) * _length_scale(p_import));
				// "stiffiness" is how VRM 0.x spells it.
				joint->set_stiffness(entry.get("stiffiness", 1.0));
				joint->set_gravity_power(entry.get("gravityPower", 0.0));
				joint->set_gravity_direction(gravity);
				joint->set_drag(entry.get("dragForce", 0.4));
				joints.push_back(joint);
			}
			Ref<VRMSpring> spring;
			spring.instantiate();
			spring->set_name(comment.is_empty() ? chain[0] : comment.get_slicec('\n', 0));
			spring->set_joints(joints);
			spring->set_center_bone_name(center);
			spring->set_collider_groups(used);
			r_springs.push_back(spring);
		}
	}
}

void vrm_setup_spring_bones(VRMImport &p_import) {
	TypedArray<VRMSpring> springs;
	if (p_import.is_vrm_0) {
		_springs_0(p_import, springs);
	} else {
		_springs_1(p_import, springs);
	}
	if (springs.is_empty()) {
		return;
	}
	VRMSpringBones3D *node = memnew(VRMSpringBones3D);
	node->set_name("SpringBones");
	p_import.skeleton->add_child(node, true);
	node->set_owner(p_import.root);
	node->set_springs(springs);
}
