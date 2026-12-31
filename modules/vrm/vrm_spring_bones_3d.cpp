#include "vrm_spring_bones_3d.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/skeleton_3d.h"

#define VRM_BIND(m_class, m_type, m_name)                                               \
	ClassDB::bind_method(D_METHOD("set_" #m_name, "value"), &m_class::set_##m_name); \
	ClassDB::bind_method(D_METHOD("get_" #m_name), &m_class::get_##m_name)

void VRMSpringJoint::_bind_methods() {
	VRM_BIND(VRMSpringJoint, String, bone_name);
	VRM_BIND(VRMSpringJoint, float, hit_radius);
	VRM_BIND(VRMSpringJoint, float, stiffness);
	VRM_BIND(VRMSpringJoint, float, gravity_power);
	VRM_BIND(VRMSpringJoint, Vector3, gravity_direction);
	VRM_BIND(VRMSpringJoint, float, drag);
	VRM_BIND(VRMSpringJoint, float, stretch);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "bone_name"), "set_bone_name", "get_bone_name");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "hit_radius", PROPERTY_HINT_RANGE, "0,1,0.001,or_greater,suffix:m"), "set_hit_radius", "get_hit_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stiffness", PROPERTY_HINT_RANGE, "0,4,0.001,or_greater"), "set_stiffness", "get_stiffness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "gravity_power", PROPERTY_HINT_RANGE, "0,2,0.001,or_greater,or_less"), "set_gravity_power", "get_gravity_power");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "gravity_direction"), "set_gravity_direction", "get_gravity_direction");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "drag", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_drag", "get_drag");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stretch", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_stretch", "get_stretch");
}

void VRMSpringCollider::_bind_methods() {
	VRM_BIND(VRMSpringCollider, String, bone_name);
	VRM_BIND(VRMSpringCollider, Shape, shape);
	VRM_BIND(VRMSpringCollider, Vector3, offset);
	VRM_BIND(VRMSpringCollider, Vector3, tail);
	VRM_BIND(VRMSpringCollider, Vector3, normal);
	VRM_BIND(VRMSpringCollider, float, radius);
	ClassDB::bind_method(D_METHOD("set_inside", "inside"), &VRMSpringCollider::set_inside);
	ClassDB::bind_method(D_METHOD("is_inside"), &VRMSpringCollider::is_inside);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "bone_name"), "set_bone_name", "get_bone_name");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shape", PROPERTY_HINT_ENUM, "Sphere,Capsule,Plane"), "set_shape", "get_shape");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "offset"), "set_offset", "get_offset");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "tail"), "set_tail", "get_tail");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "normal"), "set_normal", "get_normal");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "radius", PROPERTY_HINT_RANGE, "0,1,0.001,or_greater,suffix:m"), "set_radius", "get_radius");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "inside"), "set_inside", "is_inside");
	BIND_ENUM_CONSTANT(SHAPE_SPHERE);
	BIND_ENUM_CONSTANT(SHAPE_CAPSULE);
	BIND_ENUM_CONSTANT(SHAPE_PLANE);
}

void VRMSpringColliderGroup::_bind_methods() {
	VRM_BIND(VRMSpringColliderGroup, Array, colliders);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "colliders", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("VRMSpringCollider")), "set_colliders", "get_colliders");
}

void VRMSpring::_bind_methods() {
	VRM_BIND(VRMSpring, Array, joints);
	VRM_BIND(VRMSpring, Array, collider_groups);
	VRM_BIND(VRMSpring, String, center_bone_name);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "joints", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("VRMSpringJoint")), "set_joints", "get_joints");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "collider_groups", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("VRMSpringColliderGroup")), "set_collider_groups", "get_collider_groups");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "center_bone_name"), "set_center_bone_name", "get_center_bone_name");
}

void VRMSpringBones3D::_bind_methods() {
	VRM_BIND(VRMSpringBones3D, Array, springs);
	VRM_BIND(VRMSpringBones3D, Array, colliders);
	VRM_BIND(VRMSpringBones3D, float, gravity_scale);
	VRM_BIND(VRMSpringBones3D, Vector3, external_force);
	ClassDB::bind_method(D_METHOD("set_simulate_in_editor", "enabled"), &VRMSpringBones3D::set_simulate_in_editor);
	ClassDB::bind_method(D_METHOD("is_simulating_in_editor"), &VRMSpringBones3D::is_simulating_in_editor);
	ClassDB::bind_method(D_METHOD("set_colliders_enabled", "enabled"), &VRMSpringBones3D::set_colliders_enabled);
	ClassDB::bind_method(D_METHOD("are_colliders_enabled"), &VRMSpringBones3D::are_colliders_enabled);
	ClassDB::bind_method(D_METHOD("reset"), &VRMSpringBones3D::reset);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "simulate_in_editor"), "set_simulate_in_editor", "is_simulating_in_editor");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "colliders_enabled"), "set_colliders_enabled", "are_colliders_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "gravity_scale", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater,or_less"), "set_gravity_scale", "get_gravity_scale");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "external_force"), "set_external_force", "get_external_force");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "springs", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("VRMSpring")), "set_springs", "get_springs");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "colliders", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("VRMSpringCollider")), "set_colliders", "get_colliders");
}

#undef VRM_BIND

void VRMSpringBones3D::set_springs(const TypedArray<VRMSpring> &p_springs) {
	springs = p_springs;
	dirty = true;
}

void VRMSpringBones3D::set_simulate_in_editor(bool p_enabled) {
	simulate_in_editor = p_enabled;
	dirty = true;
}

void VRMSpringBones3D::reset() {
	dirty = true;
}

void VRMSpringBones3D::_skeleton_changed(Skeleton3D *p_old, Skeleton3D *p_new) {
	SkeletonModifier3D::_skeleton_changed(p_old, p_new);
	// Bone numbers are kept from frame to frame, so a changed list starts over.
	const Callable restart = callable_mp(this, &VRMSpringBones3D::reset);
	if (p_old && p_old->is_connected("bone_list_changed", restart)) {
		p_old->disconnect("bone_list_changed", restart);
	}
	if (p_new && !p_new->is_connected("bone_list_changed", restart)) {
		p_new->connect("bone_list_changed", restart);
	}
	dirty = true;
}

void VRMSpringBones3D::_set_active(bool p_active) {
	dirty = true;
}

void VRMSpringBones3D::_build(Skeleton3D *p_skeleton) {
	states.clear();
	states.resize(springs.size());
	for (int i = 0; i < springs.size(); i++) {
		Ref<VRMSpring> spring = springs[i];
		if (spring.is_null()) {
			continue;
		}
		const TypedArray<VRMSpringJoint> joints = spring->get_joints();
		// The last joint of a chain is only the tail of the one before it.
		for (int j = 0; j + 1 < joints.size(); j++) {
			Ref<VRMSpringJoint> joint = joints[j];
			Ref<VRMSpringJoint> next = joints[j + 1];
			JointState state;
			if (joint.is_valid() && next.is_valid()) {
				state.bone_name = joint->get_bone_name();
				state.child_name = next->get_bone_name();
				state.bone = p_skeleton->find_bone(state.bone_name);
				if (!state.child_name.is_empty()) {
					state.child = p_skeleton->find_bone(state.child_name);
					if (state.child < 0) {
						state.bone = -1;
					}
				}
			}
			states[i].push_back(state);
		}
	}
	dirty = false;
}

void VRMSpringBones3D::_process_modification(double p_delta) {
	Skeleton3D *skeleton = get_skeleton();
	if (!skeleton) {
		return;
	}
	if (Engine::get_singleton()->is_editor_hint() && !simulate_in_editor) {
		return;
	}
	if (dirty || (int)states.size() != springs.size()) {
		_build(skeleton);
	}

	const Transform3D world = skeleton->get_global_transform_interpolated();

	// Colliders in world space, worked out once a frame.
	struct Collider {
		VRMSpringCollider::Shape shape;
		Vector3 head;
		Vector3 tail;
		Vector3 normal;
		real_t radius;
		bool inside;
	};
	HashMap<const VRMSpringCollider *, Collider> cache;

	for (int i = 0; i < springs.size(); i++) {
		Ref<VRMSpring> spring = springs[i];
		if (spring.is_null()) {
			continue;
		}
		const TypedArray<VRMSpringJoint> joints = spring->get_joints();
		if ((int)states[i].size() != MAX(0, joints.size() - 1)) {
			dirty = true; // Edited: rebuild next frame.
			continue;
		}

		LocalVector<Collider> colliders;
		if (colliders_enabled) {
			const TypedArray<VRMSpringColliderGroup> groups = spring->get_collider_groups();
			for (int g = 0; g < groups.size(); g++) {
				Ref<VRMSpringColliderGroup> group = groups[g];
				if (group.is_null()) {
					continue;
				}
				const TypedArray<VRMSpringCollider> members = group->get_colliders();
				for (int c = 0; c < members.size(); c++) {
					Ref<VRMSpringCollider> source = members[c];
					if (source.is_null()) {
						continue;
					}
					const Collider *known = cache.getptr(source.ptr());
					if (known) {
						colliders.push_back(*known);
						continue;
					}
					const int bone = skeleton->find_bone(source->get_bone_name());
					if (bone < 0) {
						continue;
					}
					const Transform3D xform = world * skeleton->get_bone_global_pose(bone);
					const Vector3 scale = xform.basis.get_scale_abs();
					Collider collider;
					collider.shape = source->get_shape();
					collider.head = xform.xform(source->get_offset());
					collider.tail = xform.xform(source->get_tail());
					collider.normal = xform.basis.xform(source->get_normal()).normalized();
					collider.radius = source->get_radius() * MAX(scale.x, MAX(scale.y, scale.z));
					collider.inside = source->is_inside();
					cache.insert(source.ptr(), collider);
					colliders.push_back(collider);
				}
			}
		}

		const int center_bone = spring->get_center_bone_name().is_empty() ? -1 : skeleton->find_bone(spring->get_center_bone_name());

		for (uint32_t j = 0; j < states[i].size(); j++) {
			JointState &state = states[i][j];
			Ref<VRMSpringJoint> joint = joints[j];
			Ref<VRMSpringJoint> tail = joints[j + 1];
			if (joint.is_null() || tail.is_null()) {
				continue;
			}
			if (joint->get_bone_name() != state.bone_name || tail->get_bone_name() != state.child_name) {
				dirty = true;
				continue;
			}
			const int bone = state.bone;
			if (bone < 0) {
				continue;
			}

			const int parent = skeleton->get_bone_parent(bone);
			const Transform3D parent_world = parent < 0 ? world : world * skeleton->get_bone_global_pose(parent);
			const Vector3 head = world.xform(skeleton->get_bone_global_pose(bone).origin);
			// The pose before the spring: the animation's, or the rest pose.
			const Quaternion animated = skeleton->get_bone_pose_rotation(bone);
			const Basis base = parent_world.basis * Basis(animated, skeleton->get_bone_pose_scale(bone));

			Vector3 child_offset;
			if (state.child < 0) {
				const Transform3D rest = skeleton->get_bone_rest(bone);
				child_offset = rest.basis.get_rotation_quaternion().xform_inv(rest.origin).normalized() * 0.07;
			} else if (skeleton->get_bone_parent(state.child) == bone) {
				child_offset = skeleton->get_bone_pose_position(state.child);
			} else {
				child_offset = skeleton->get_bone_global_pose(bone).affine_inverse().xform(skeleton->get_bone_global_pose(state.child).origin);
			}
			const Vector3 rest_vector = base.xform(child_offset);
			const real_t length = rest_vector.length();
			if (Math::is_zero_approx(length)) {
				continue;
			}

			const Transform3D center = center_bone < 0 ? Transform3D() : world * skeleton->get_bone_global_pose(center_bone);
			if (!state.started) {
				state.current_tail = center.affine_inverse().xform(world.xform(skeleton->get_bone_global_pose(bone).basis.xform(child_offset) + skeleton->get_bone_global_pose(bone).origin));
				state.previous_tail = state.current_tail;
				state.started = true;
			}
			const Vector3 current = center.xform(state.current_tail);
			const Vector3 previous = center.xform(state.previous_tail);

			// A pose change updates the skeleton again in the same frame with no
			// time passed. The tail then stays where it is, inertia included.
			const bool advance = p_delta > 0.0;
			Vector3 next = current;
			if (advance) {
				next += (current - previous) * (1.0 - joint->get_drag()) +
						joint->get_gravity_direction() * (joint->get_gravity_power() * gravity_scale * p_delta) +
						external_force * p_delta;
			}
			// Motion and weight can pull a bone longer. Stiffness only turns it
			// back towards its pose, so it is left out of the length.
			const real_t pulled = (next - head).length();
			if (advance) {
				next += rest_vector / length * (joint->get_stiffness() * p_delta);
			}
			// A stretching joint keeps some of the length it has been pulled or
			// pushed to, and springs back from there. Others keep their length.
			real_t reach = length;
			const real_t stretch = joint->get_stretch();
			if (stretch > 0.0) {
				// The same return speed at any frame rate.
				const real_t kept = Math::pow(real_t(0.85), real_t(p_delta * 60.0));
				const real_t limit = length * stretch;
				reach += CLAMP((pulled - length) * kept, -limit, limit);
				reach = MAX(reach, length * real_t(0.1));
			}
			next = head + (next - head).normalized() * reach;

			const Vector3 world_scale = world.basis.get_scale_abs();
			const real_t hit = joint->get_hit_radius() * MAX(world_scale.x, MAX(world_scale.y, world_scale.z));
			for (const Collider &collider : colliders) {
				if (collider.shape == VRMSpringCollider::SHAPE_PLANE) {
					const real_t distance = (next - collider.head).dot(collider.normal) - hit;
					if (distance >= 0) {
						continue;
					}
					next -= collider.normal * distance;
				} else {
					Vector3 point = collider.head;
					if (collider.shape == VRMSpringCollider::SHAPE_CAPSULE) {
						const Vector3 segment = collider.tail - collider.head;
						const real_t squared = segment.length_squared();
						if (!Math::is_zero_approx(squared)) {
							point += segment * CLAMP((next - collider.head).dot(segment) / squared, 0.0, 1.0);
						}
					}
					const Vector3 away = next - point;
					if (collider.inside) {
						if (away.length() + hit <= collider.radius) {
							continue;
						}
						next = point + away.normalized() * (collider.radius - hit);
					} else {
						const real_t distance = away.length() - collider.radius - hit;
						if (distance >= 0) {
							continue;
						}
						next -= away.normalized() * distance;
					}
				}
				next = head + (next - head).normalized() * reach;
			}

			if (advance) {
				state.previous_tail = state.current_tail;
				state.current_tail = center.affine_inverse().xform(next);
			}

			const Vector3 from = child_offset.normalized();
			const Vector3 to = base.inverse().xform(next - head).normalized();
			if (!to.is_zero_approx()) {
				skeleton->set_bone_pose_rotation(bone, animated * Quaternion(from, to));
			}

			// Modifiers work on a copy of the pose, so this never builds up.
			if (stretch > 0.0) {
				const real_t ratio = reach / length;
				if (state.child >= 0 && skeleton->get_bone_parent(state.child) == bone) {
					skeleton->set_bone_pose_position(state.child, child_offset * ratio);
				} else if (state.child < 0) {
					// A leaf has no child to move: lengthen it along its main axis.
					Vector3 scale = skeleton->get_bone_pose_scale(bone);
					scale[child_offset.abs().max_axis_index()] *= ratio;
					skeleton->set_bone_pose_scale(bone, scale);
				}
			}
		}
	}
}
