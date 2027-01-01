#include "vrm_look_at_3d.h"

#include "vrm_expressions_node.h"

#include "core/object/class_db.h"
#include "scene/3d/skeleton_3d.h"

void VRMLookAt3D::set_type(Type p_type) {
	type = p_type;
	notify_property_list_changed();
}

void VRMLookAt3D::set_range(Range p_range, const Vector2 &p_value) {
	ERR_FAIL_INDEX(p_range, RANGE_MAX);
	ranges[p_range] = p_value;
}

Vector2 VRMLookAt3D::get_range(Range p_range) const {
	ERR_FAIL_INDEX_V(p_range, RANGE_MAX, Vector2());
	return ranges[p_range];
}

Vector2 VRMLookAt3D::angles_to(const Vector3 &p_global_position) const {
	const Skeleton3D *skeleton = get_skeleton();
	ERR_FAIL_NULL_V(skeleton, Vector2());
	const int head = skeleton->find_bone("Head");
	ERR_FAIL_COND_V(head < 0, Vector2());

	// Look-at space: between the eyes, turning with the head, and lined up with
	// the model when the head is at rest.
	const Transform3D posed = skeleton->get_bone_global_pose(head);
	const Basis turned = posed.basis.orthonormalized() * skeleton->get_bone_global_rest(head).basis.orthonormalized().inverse();
	const Transform3D space = skeleton->get_global_transform() * Transform3D(turned, posed.xform(offset_from_head));
	const Vector3 local = space.affine_inverse().xform(p_global_position);
	// The model faces +Z, with +X to its left.
	return Vector2(Math::rad_to_deg(Math::atan2(local.x, local.z)), Math::rad_to_deg(Math::atan2(-local.y, Math::sqrt(local.x * local.x + local.z * local.z))));
}

real_t VRMLookAt3D::_mapped(Range p_range, real_t p_angle) const {
	const real_t input = MAX(ranges[p_range].x, (real_t)0.001);
	return MIN(Math::abs(p_angle), input) / input * ranges[p_range].y;
}

void VRMLookAt3D::_turn_eye(Skeleton3D *p_skeleton, const StringName &p_bone, real_t p_yaw, real_t p_pitch) const {
	const int bone = p_skeleton->find_bone(p_bone);
	if (bone < 0) {
		return;
	}
	// The turn is stated in the model's axes; carry it into the bone's.
	const Quaternion axes = p_skeleton->get_bone_global_rest(bone).basis.get_rotation_quaternion();
	const Quaternion turn = Quaternion(Vector3(0, 1, 0), Math::deg_to_rad(p_yaw)) * Quaternion(Vector3(1, 0, 0), Math::deg_to_rad(p_pitch));
	const Quaternion rest = p_skeleton->get_bone_rest(bone).basis.get_rotation_quaternion();
	p_skeleton->set_bone_pose_rotation(bone, (rest * (axes.inverse() * turn * axes)).normalized());
}

void VRMLookAt3D::_weigh_expressions(real_t p_yaw, real_t p_pitch) {
	VRMExpressions *node = Object::cast_to<VRMExpressions>(get_node_or_null(expressions));
	if (!node) {
		return;
	}
	const real_t horizontal = _mapped(RANGE_HORIZONTAL_OUTER, p_yaw);
	node->set_weight("lookLeft", p_yaw > 0 ? horizontal : 0.0);
	node->set_weight("lookRight", p_yaw < 0 ? horizontal : 0.0);
	node->set_weight("lookDown", p_pitch > 0 ? _mapped(RANGE_VERTICAL_DOWN, p_pitch) : 0.0);
	node->set_weight("lookUp", p_pitch < 0 ? _mapped(RANGE_VERTICAL_UP, p_pitch) : 0.0);
}

void VRMLookAt3D::_process_modification(double p_delta) {
	Skeleton3D *skeleton = get_skeleton();
	if (!skeleton) {
		return;
	}
	const Node3D *watched = target.is_empty() ? nullptr : Object::cast_to<Node3D>(get_node_or_null(target));
	real_t to_yaw = yaw;
	real_t to_pitch = pitch;
	if (watched) {
		const Vector2 angles = angles_to(watched->get_global_position());
		to_yaw = angles.x;
		to_pitch = angles.y;
	}

	// With nothing to look at, the eyes are left to animations; once after
	// looking, they are put back.
	const bool want = watched || !Math::is_zero_approx(to_yaw) || !Math::is_zero_approx(to_pitch);
	if (!want && !looking) {
		return;
	}
	looking = want;
	look_yaw = to_yaw;
	look_pitch = to_pitch;

	if (type == TYPE_EXPRESSION) {
		_weigh_expressions(to_yaw, to_pitch);
		return;
	}

	// An eye turning away from the nose uses the outer range.
	const real_t left_yaw = to_yaw > 0 ? _mapped(RANGE_HORIZONTAL_OUTER, to_yaw) : -_mapped(RANGE_HORIZONTAL_INNER, to_yaw);
	const real_t right_yaw = to_yaw > 0 ? _mapped(RANGE_HORIZONTAL_INNER, to_yaw) : -_mapped(RANGE_HORIZONTAL_OUTER, to_yaw);
	const real_t down = to_pitch > 0 ? _mapped(RANGE_VERTICAL_DOWN, to_pitch) : -_mapped(RANGE_VERTICAL_UP, to_pitch);
	_turn_eye(skeleton, "LeftEye", left_yaw, down);
	_turn_eye(skeleton, "RightEye", right_yaw, down);
}

void VRMLookAt3D::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "expressions" && type != TYPE_EXPRESSION) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
}

void VRMLookAt3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_type", "type"), &VRMLookAt3D::set_type);
	ClassDB::bind_method(D_METHOD("get_type"), &VRMLookAt3D::get_type);
	ClassDB::bind_method(D_METHOD("set_target", "path"), &VRMLookAt3D::set_target);
	ClassDB::bind_method(D_METHOD("get_target"), &VRMLookAt3D::get_target);
	ClassDB::bind_method(D_METHOD("set_expressions", "path"), &VRMLookAt3D::set_expressions);
	ClassDB::bind_method(D_METHOD("get_expressions"), &VRMLookAt3D::get_expressions);
	ClassDB::bind_method(D_METHOD("set_offset_from_head", "offset"), &VRMLookAt3D::set_offset_from_head);
	ClassDB::bind_method(D_METHOD("get_offset_from_head"), &VRMLookAt3D::get_offset_from_head);
	ClassDB::bind_method(D_METHOD("set_range", "range", "value"), &VRMLookAt3D::set_range);
	ClassDB::bind_method(D_METHOD("get_range", "range"), &VRMLookAt3D::get_range);
	ClassDB::bind_method(D_METHOD("set_yaw", "degrees"), &VRMLookAt3D::set_yaw);
	ClassDB::bind_method(D_METHOD("get_yaw"), &VRMLookAt3D::get_yaw);
	ClassDB::bind_method(D_METHOD("set_pitch", "degrees"), &VRMLookAt3D::set_pitch);
	ClassDB::bind_method(D_METHOD("get_pitch"), &VRMLookAt3D::get_pitch);
	ClassDB::bind_method(D_METHOD("get_look_yaw"), &VRMLookAt3D::get_look_yaw);
	ClassDB::bind_method(D_METHOD("get_look_pitch"), &VRMLookAt3D::get_look_pitch);
	ClassDB::bind_method(D_METHOD("angles_to", "global_position"), &VRMLookAt3D::angles_to);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "type", PROPERTY_HINT_ENUM, "Bone,Expression"), "set_type", "get_type");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "target", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node3D"), "set_target", "get_target");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "expressions", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "VRMExpressions"), "set_expressions", "get_expressions");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "offset_from_head", PROPERTY_HINT_NONE, "suffix:m"), "set_offset_from_head", "get_offset_from_head");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "yaw", PROPERTY_HINT_RANGE, "-180,180,0.1,suffix:°"), "set_yaw", "get_yaw");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pitch", PROPERTY_HINT_RANGE, "-90,90,0.1,suffix:°"), "set_pitch", "get_pitch");

	ADD_GROUP("Range Maps", "range_");
	ADD_PROPERTYI(PropertyInfo(Variant::VECTOR2, "range_horizontal_inner"), "set_range", "get_range", RANGE_HORIZONTAL_INNER);
	ADD_PROPERTYI(PropertyInfo(Variant::VECTOR2, "range_horizontal_outer"), "set_range", "get_range", RANGE_HORIZONTAL_OUTER);
	ADD_PROPERTYI(PropertyInfo(Variant::VECTOR2, "range_vertical_down"), "set_range", "get_range", RANGE_VERTICAL_DOWN);
	ADD_PROPERTYI(PropertyInfo(Variant::VECTOR2, "range_vertical_up"), "set_range", "get_range", RANGE_VERTICAL_UP);

	BIND_ENUM_CONSTANT(TYPE_BONE);
	BIND_ENUM_CONSTANT(TYPE_EXPRESSION);
	BIND_ENUM_CONSTANT(RANGE_HORIZONTAL_INNER);
	BIND_ENUM_CONSTANT(RANGE_HORIZONTAL_OUTER);
	BIND_ENUM_CONSTANT(RANGE_VERTICAL_DOWN);
	BIND_ENUM_CONSTANT(RANGE_VERTICAL_UP);
}
