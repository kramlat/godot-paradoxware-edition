#pragma once

// The model's facial expressions as one weight each, with VRM's rules for how
// they override blinking, the mouth and the gaze. What an expression moves is
// read from the animation of the same name in the model's AnimationPlayer (a
// single key per track, with the resting values in RESET), so editing that
// animation changes the expression.

#include "core/variant/typed_array.h"
#include "scene/main/node.h"
#include "scene/resources/animation.h"

class AnimationPlayer;

class VRMExpressions : public Node {
	GDCLASS(VRMExpressions, Node);

public:
	enum Override {
		OVERRIDE_NONE,
		OVERRIDE_BLOCK,
		OVERRIDE_BLEND,
	};

private:
	// The procedural expressions another expression can override.
	enum Kind {
		KIND_OTHER = -1,
		KIND_BLINK,
		KIND_LOOK_AT,
		KIND_MOUTH,
		KIND_MAX,
	};

	struct Bind {
		ObjectID node;
		// A blend shape of a mesh, or else a property path under a node.
		int shape = -1;
		Vector<StringName> property;
		int slot = 0;
		float weight = 0.0; // Blend shapes.
		Variant value; // Properties.
	};

	struct Slot {
		ObjectID node;
		int shape = -1;
		Vector<StringName> property;
		Variant rest;
	};

	struct Expression {
		Vector<Bind> binds;
		bool binary = false;
		Override overrides[KIND_MAX] = { OVERRIDE_NONE, OVERRIDE_NONE, OVERRIDE_NONE };
	};

	NodePath animation_player = NodePath("../AnimationPlayer");
	HashMap<StringName, float> weights;

	HashMap<StringName, Expression> expressions;
	Vector<Slot> slots;
	bool built = false;
	bool queued = false;

	static Kind _kind_of(const StringName &p_name);
	void _build();
	void _add_binds(const AnimationPlayer *p_player, const StringName &p_animation, Expression &r_expression, HashMap<String, int> &r_slot_of);
	void _queue();

protected:
	static void _bind_methods();
	void _notification(int p_what);
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;

public:
	void set_animation_player(const NodePath &p_path);
	NodePath get_animation_player() const { return animation_player; }

	void set_weight(const StringName &p_name, float p_weight);
	float get_weight(const StringName &p_name) const;
	// What is shown once the override rules have been applied.
	float get_output_weight(const StringName &p_name);
	PackedStringArray get_expression_names();

	// Writes the weights to the meshes and materials now; otherwise this
	// happens at the end of the frame in which a weight changed.
	void apply();
	// Reads the animations again.
	void rebuild();

	// Whether an animation is a still of meshes and materials, which is what
	// tells an expression from a motion.
	static bool is_expression(const Ref<Animation> &p_animation);
};
