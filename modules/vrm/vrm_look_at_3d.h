#pragma once

// VRM's look-at (VRMC_vrm lookAt, and VRM 0.x first person eye settings): turns
// the direction to a target, seen from between the eyes, into either eye bone
// rotations or the lookUp/Down/Left/Right expressions, through the model's own
// range maps. Works on a skeleton retargeted to the humanoid profile.

#include "scene/3d/skeleton_modifier_3d.h"

class VRMLookAt3D : public SkeletonModifier3D {
	GDCLASS(VRMLookAt3D, SkeletonModifier3D);

public:
	enum Type {
		TYPE_BONE,
		TYPE_EXPRESSION,
	};

	enum Range {
		RANGE_HORIZONTAL_INNER,
		RANGE_HORIZONTAL_OUTER,
		RANGE_VERTICAL_DOWN,
		RANGE_VERTICAL_UP,
		RANGE_MAX,
	};

private:
	Type type = TYPE_BONE;
	NodePath target;
	NodePath expressions = NodePath("%VRMExpressions");
	Vector3 offset_from_head;
	// x: the look angle in degrees that gives the most movement.
	// y: that movement, in degrees for bones or as a weight for expressions.
	Vector2 ranges[RANGE_MAX] = { Vector2(90, 10), Vector2(90, 10), Vector2(90, 10), Vector2(90, 10) };
	real_t yaw = 0.0;
	real_t pitch = 0.0;

	// The angles in use this frame.
	real_t look_yaw = 0.0;
	real_t look_pitch = 0.0;
	bool looking = false;

	real_t _mapped(Range p_range, real_t p_angle) const;
	void _turn_eye(Skeleton3D *p_skeleton, const StringName &p_bone, real_t p_yaw, real_t p_pitch) const;
	void _weigh_expressions(real_t p_yaw, real_t p_pitch);

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;
	virtual void _process_modification(double p_delta) override;

public:
	void set_type(Type p_type);
	Type get_type() const { return type; }
	// The node looked at. Without one, yaw and pitch are used.
	void set_target(const NodePath &p_path) { target = p_path; }
	NodePath get_target() const { return target; }
	void set_expressions(const NodePath &p_path) { expressions = p_path; }
	NodePath get_expressions() const { return expressions; }
	// From the head bone to between the eyes, in the head bone's space.
	void set_offset_from_head(const Vector3 &p_offset) { offset_from_head = p_offset; }
	Vector3 get_offset_from_head() const { return offset_from_head; }
	void set_range(Range p_range, const Vector2 &p_value);
	Vector2 get_range(Range p_range) const;
	// Degrees: positive yaw looks to the model's left, positive pitch down.
	void set_yaw(real_t p_degrees) { yaw = p_degrees; }
	real_t get_yaw() const { return yaw; }
	void set_pitch(real_t p_degrees) { pitch = p_degrees; }
	real_t get_pitch() const { return pitch; }

	real_t get_look_yaw() const { return look_yaw; }
	real_t get_look_pitch() const { return look_pitch; }
	// Yaw and pitch of a point in world space, as seen by the model.
	Vector2 angles_to(const Vector3 &p_global_position) const;
};

VARIANT_ENUM_CAST(VRMLookAt3D::Type);
VARIANT_ENUM_CAST(VRMLookAt3D::Range);
