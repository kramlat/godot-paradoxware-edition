#pragma once

// VRM node constraints (VRMC_node_constraint 1.0): roll, aim and rotation, as
// the specification defines them. The file states each one in the bones' own
// axes, so a constraint also carries how the two bones' axes relate after the
// skeleton was retargeted.

#include "core/io/resource.h"
#include "core/variant/typed_array.h"
#include "scene/3d/skeleton_modifier_3d.h"

class VRMConstraint : public Resource {
	GDCLASS(VRMConstraint, Resource);

public:
	enum Type {
		TYPE_ROLL,
		TYPE_AIM,
		TYPE_ROTATION,
	};

private:
	Type type = TYPE_ROTATION;
	String bone_name;
	String source_bone_name;
	Vector3 axis = Vector3(1, 0, 0);
	Quaternion source_frame;
	real_t weight = 1.0;

protected:
	static void _bind_methods();

public:
	void set_type(Type p_type) { type = p_type; }
	Type get_type() const { return type; }
	void set_bone_name(const String &p_name) { bone_name = p_name; }
	String get_bone_name() const { return bone_name; }
	void set_source_bone_name(const String &p_name) { source_bone_name = p_name; }
	String get_source_bone_name() const { return source_bone_name; }
	// The roll or aim axis, in the constrained bone's space.
	void set_axis(const Vector3 &p_axis) { axis = p_axis; }
	Vector3 get_axis() const { return axis; }
	// Turns a rotation measured in the source bone's axes into the same
	// rotation in the constrained bone's. Unused by aim.
	void set_source_frame(const Quaternion &p_frame) { source_frame = p_frame; }
	Quaternion get_source_frame() const { return source_frame; }
	void set_weight(real_t p_weight) { weight = p_weight; }
	real_t get_weight() const { return weight; }
};

class VRMConstraints3D : public SkeletonModifier3D {
	GDCLASS(VRMConstraints3D, SkeletonModifier3D);

	// Evaluated in order, so a source must come before whatever reads it.
	TypedArray<VRMConstraint> constraints;

protected:
	static void _bind_methods();
	virtual void _process_modification(double p_delta) override;

public:
	void set_constraints(const TypedArray<VRMConstraint> &p_constraints) { constraints = p_constraints; }
	TypedArray<VRMConstraint> get_constraints() const { return constraints; }
};

VARIANT_ENUM_CAST(VRMConstraint::Type);
