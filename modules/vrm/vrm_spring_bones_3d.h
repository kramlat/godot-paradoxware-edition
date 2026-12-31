#pragma once

// VRM spring bones (VRMC_springBone 1.0, and VRM 0.x secondary animation),
// simulated from the data as the file defines it: chains of joints with their
// own settings, groups of sphere, capsule or plane colliders, and an optional
// centre bone.

#include "core/io/resource.h"
#include "core/variant/typed_array.h"
#include "scene/3d/skeleton_modifier_3d.h"

class VRMSpringJoint : public Resource {
	GDCLASS(VRMSpringJoint, Resource);

	String bone_name;
	real_t hit_radius = 0.0;
	real_t stiffness = 1.0;
	real_t gravity_power = 0.0;
	Vector3 gravity_direction = Vector3(0, -1, 0);
	real_t drag = 0.5;
	real_t stretch = 0.0;

protected:
	static void _bind_methods();

public:
	// An empty name on the last joint of a chain stands for the 7 cm tail that
	// VRM 0.x gives to leaf bones.
	void set_bone_name(const String &p_name) { bone_name = p_name; }
	String get_bone_name() const { return bone_name; }
	void set_hit_radius(real_t p_value) { hit_radius = p_value; }
	real_t get_hit_radius() const { return hit_radius; }
	void set_stiffness(real_t p_value) { stiffness = p_value; }
	real_t get_stiffness() const { return stiffness; }
	void set_gravity_power(real_t p_value) { gravity_power = p_value; }
	real_t get_gravity_power() const { return gravity_power; }
	void set_gravity_direction(const Vector3 &p_value) { gravity_direction = p_value; }
	Vector3 get_gravity_direction() const { return gravity_direction; }
	void set_drag(real_t p_value) { drag = p_value; }
	real_t get_drag() const { return drag; }
	// ParadoxWare: how far the bone may lengthen or shorten as it swings, as a
	// part of its length. 0 keeps the length, as VRM does.
	void set_stretch(real_t p_value) { stretch = CLAMP(p_value, 0.0, 1.0); }
	real_t get_stretch() const { return stretch; }
};

class VRMSpringCollider : public Resource {
	GDCLASS(VRMSpringCollider, Resource);

public:
	enum Shape {
		SHAPE_SPHERE,
		SHAPE_CAPSULE,
		SHAPE_PLANE,
	};

private:
	String bone_name;
	Shape shape = SHAPE_SPHERE;
	Vector3 offset;
	Vector3 tail;
	Vector3 normal = Vector3(0, 0, 1);
	real_t radius = 0.0;
	bool inside = false;

protected:
	static void _bind_methods();

public:
	void set_bone_name(const String &p_name) { bone_name = p_name; }
	String get_bone_name() const { return bone_name; }
	void set_shape(Shape p_shape) { shape = p_shape; }
	Shape get_shape() const { return shape; }
	void set_offset(const Vector3 &p_value) { offset = p_value; }
	Vector3 get_offset() const { return offset; }
	void set_tail(const Vector3 &p_value) { tail = p_value; }
	Vector3 get_tail() const { return tail; }
	void set_normal(const Vector3 &p_value) { normal = p_value; }
	Vector3 get_normal() const { return normal; }
	void set_radius(real_t p_value) { radius = p_value; }
	real_t get_radius() const { return radius; }
	void set_inside(bool p_value) { inside = p_value; }
	bool is_inside() const { return inside; }
};

class VRMSpringColliderGroup : public Resource {
	GDCLASS(VRMSpringColliderGroup, Resource);

	TypedArray<VRMSpringCollider> colliders;

protected:
	static void _bind_methods();

public:
	void set_colliders(const TypedArray<VRMSpringCollider> &p_colliders) { colliders = p_colliders; }
	TypedArray<VRMSpringCollider> get_colliders() const { return colliders; }
};

class VRMSpring : public Resource {
	GDCLASS(VRMSpring, Resource);

	TypedArray<VRMSpringJoint> joints;
	TypedArray<VRMSpringColliderGroup> collider_groups;
	String center_bone_name;

protected:
	static void _bind_methods();

public:
	void set_joints(const TypedArray<VRMSpringJoint> &p_joints) { joints = p_joints; }
	TypedArray<VRMSpringJoint> get_joints() const { return joints; }
	void set_collider_groups(const TypedArray<VRMSpringColliderGroup> &p_groups) { collider_groups = p_groups; }
	TypedArray<VRMSpringColliderGroup> get_collider_groups() const { return collider_groups; }
	void set_center_bone_name(const String &p_name) { center_bone_name = p_name; }
	String get_center_bone_name() const { return center_bone_name; }
};

class VRMSpringBones3D : public SkeletonModifier3D {
	GDCLASS(VRMSpringBones3D, SkeletonModifier3D);

	TypedArray<VRMSpring> springs;
	// Kept for the editor: colliders that no spring need use.
	TypedArray<VRMSpringCollider> colliders;
	bool simulate_in_editor = false;
	bool colliders_enabled = true;
	real_t gravity_scale = 1.0;
	Vector3 external_force;

	// Simulation state: the tail of every joint, kept in the centre's space.
	struct JointState {
		String bone_name;
		String child_name;
		int bone = -1;
		int child = -1; // -1 for the virtual tail of a leaf bone.
		Vector3 current_tail;
		Vector3 previous_tail;
		bool started = false;
	};
	LocalVector<LocalVector<JointState>> states;
	bool dirty = true;

	void _build(Skeleton3D *p_skeleton);

protected:
	static void _bind_methods();
	virtual void _skeleton_changed(Skeleton3D *p_old, Skeleton3D *p_new) override;
	virtual void _set_active(bool p_active) override;
	virtual void _process_modification(double p_delta) override;

public:
	void set_springs(const TypedArray<VRMSpring> &p_springs);
	TypedArray<VRMSpring> get_springs() const { return springs; }
	void set_colliders(const TypedArray<VRMSpringCollider> &p_colliders) { colliders = p_colliders; }
	TypedArray<VRMSpringCollider> get_colliders() const { return colliders; }
	void set_simulate_in_editor(bool p_enabled);
	bool is_simulating_in_editor() const { return simulate_in_editor; }
	void set_colliders_enabled(bool p_enabled) { colliders_enabled = p_enabled; }
	bool are_colliders_enabled() const { return colliders_enabled; }
	void set_gravity_scale(real_t p_scale) { gravity_scale = p_scale; }
	real_t get_gravity_scale() const { return gravity_scale; }
	void set_external_force(const Vector3 &p_force) { external_force = p_force; }
	Vector3 get_external_force() const { return external_force; }

	// Forget all motion, for example after teleporting the character.
	void reset();
};

VARIANT_ENUM_CAST(VRMSpringCollider::Shape);
