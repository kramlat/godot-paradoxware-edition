#include "vrm_constraints_3d.h"

#include "core/object/class_db.h"
#include "scene/3d/skeleton_3d.h"

void VRMConstraint::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_type", "type"), &VRMConstraint::set_type);
	ClassDB::bind_method(D_METHOD("get_type"), &VRMConstraint::get_type);
	ClassDB::bind_method(D_METHOD("set_bone_name", "name"), &VRMConstraint::set_bone_name);
	ClassDB::bind_method(D_METHOD("get_bone_name"), &VRMConstraint::get_bone_name);
	ClassDB::bind_method(D_METHOD("set_source_bone_name", "name"), &VRMConstraint::set_source_bone_name);
	ClassDB::bind_method(D_METHOD("get_source_bone_name"), &VRMConstraint::get_source_bone_name);
	ClassDB::bind_method(D_METHOD("set_axis", "axis"), &VRMConstraint::set_axis);
	ClassDB::bind_method(D_METHOD("get_axis"), &VRMConstraint::get_axis);
	ClassDB::bind_method(D_METHOD("set_source_frame", "frame"), &VRMConstraint::set_source_frame);
	ClassDB::bind_method(D_METHOD("get_source_frame"), &VRMConstraint::get_source_frame);
	ClassDB::bind_method(D_METHOD("set_weight", "weight"), &VRMConstraint::set_weight);
	ClassDB::bind_method(D_METHOD("get_weight"), &VRMConstraint::get_weight);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "type", PROPERTY_HINT_ENUM, "Roll,Aim,Rotation"), "set_type", "get_type");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "bone_name"), "set_bone_name", "get_bone_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "source_bone_name"), "set_source_bone_name", "get_source_bone_name");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "axis"), "set_axis", "get_axis");
	ADD_PROPERTY(PropertyInfo(Variant::QUATERNION, "source_frame"), "set_source_frame", "get_source_frame");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "weight", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_weight", "get_weight");

	BIND_ENUM_CONSTANT(TYPE_ROLL);
	BIND_ENUM_CONSTANT(TYPE_AIM);
	BIND_ENUM_CONSTANT(TYPE_ROTATION);
}

void VRMConstraints3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_constraints", "constraints"), &VRMConstraints3D::set_constraints);
	ClassDB::bind_method(D_METHOD("get_constraints"), &VRMConstraints3D::get_constraints);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "constraints", PROPERTY_HINT_ARRAY_TYPE, "VRMConstraint"), "set_constraints", "get_constraints");
}

void VRMConstraints3D::_process_modification(double p_delta) {
	Skeleton3D *skeleton = get_skeleton();
	if (!skeleton) {
		return;
	}
	for (int i = 0; i < constraints.size(); i++) {
		const Ref<VRMConstraint> constraint = constraints[i];
		if (constraint.is_null()) {
			continue;
		}
		const int bone = skeleton->find_bone(constraint->get_bone_name());
		const int source = skeleton->find_bone(constraint->get_source_bone_name());
		if (bone < 0 || source < 0) {
			continue;
		}
		const real_t weight = constraint->get_weight();
		const Quaternion rest = skeleton->get_bone_rest(bone).basis.get_rotation_quaternion();

		if (constraint->get_type() == VRMConstraint::TYPE_AIM) {
			const int parent = skeleton->get_bone_parent(bone);
			const Quaternion parent_global = parent < 0 ? Quaternion() : skeleton->get_bone_global_pose(parent).basis.get_rotation_quaternion();
			const Vector3 from = (parent_global * rest).xform(constraint->get_axis()).normalized();
			const Vector3 to = (skeleton->get_bone_global_pose(source).origin - skeleton->get_bone_global_pose(bone).origin).normalized();
			if (from.is_zero_approx() || to.is_zero_approx()) {
				continue;
			}
			const Quaternion aimed = parent_global.inverse() * Quaternion(from, to) * parent_global * rest;
			skeleton->set_bone_pose_rotation(bone, rest.slerp(aimed.normalized(), weight));
			continue;
		}

		// How far the source has turned from its rest, in this bone's axes.
		const Quaternion source_rest = skeleton->get_bone_rest(source).basis.get_rotation_quaternion();
		const Quaternion frame = constraint->get_source_frame().normalized();
		Quaternion turned = (frame * (source_rest.inverse() * skeleton->get_bone_pose_rotation(source)) * frame.inverse()).normalized();

		if (constraint->get_type() == VRMConstraint::TYPE_ROLL) {
			// Keep only the twist about the roll axis.
			const Vector3 axis = constraint->get_axis().normalized();
			turned = (Quaternion(axis, turned.xform(axis).normalized()).inverse() * turned).normalized();
		}
		skeleton->set_bone_pose_rotation(bone, rest * Quaternion().slerp(turned, weight));
	}
}
