#include "vrm_expressions_node.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/animation/animation_player.h"

static const char *WEIGHT_PREFIX = "expressions/";

VRMExpressions::Kind VRMExpressions::_kind_of(const StringName &p_name) {
	const String name = p_name;
	if (name == "blink" || name == "blinkLeft" || name == "blinkRight") {
		return KIND_BLINK;
	}
	if (name == "lookUp" || name == "lookDown" || name == "lookLeft" || name == "lookRight") {
		return KIND_LOOK_AT;
	}
	if (name == "aa" || name == "ih" || name == "ou" || name == "ee" || name == "oh") {
		return KIND_MOUTH;
	}
	return KIND_OTHER;
}

void VRMExpressions::_add_binds(const AnimationPlayer *p_player, const StringName &p_animation, Expression &r_expression, HashMap<String, int> &r_slot_of) {
	const Ref<Animation> animation = p_player->get_animation(p_animation);
	const Node *root = p_player->get_node_or_null(p_player->get_root_node());
	if (animation.is_null() || !root) {
		return;
	}
	for (int i = 0; i < animation->get_track_count(); i++) {
		const Animation::TrackType type = animation->track_get_type(i);
		if ((type != Animation::TYPE_BLEND_SHAPE && type != Animation::TYPE_VALUE) || animation->track_get_key_count(i) == 0) {
			continue;
		}
		const NodePath path = animation->track_get_path(i);
		Node *node = root->get_node_or_null(NodePath(path.get_names(), false));
		if (!node) {
			continue;
		}
		Bind bind;
		bind.node = node->get_instance_id();
		if (type == Animation::TYPE_BLEND_SHAPE) {
			MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(node);
			if (!mesh || path.get_subname_count() < 1) {
				continue;
			}
			bind.shape = mesh->find_blend_shape_by_name(path.get_subname(0));
			if (bind.shape < 0) {
				continue;
			}
			bind.weight = animation->track_get_key_value(i, 0);
		} else {
			if (path.get_subname_count() < 1) {
				continue;
			}
			bind.property = path.get_subnames();
			bind.value = animation->track_get_key_value(i, 0);
		}

		const String key = String(path);
		if (!r_slot_of.has(key)) {
			// Not in RESET: what is there now is the resting value.
			Slot slot;
			slot.node = bind.node;
			slot.shape = bind.shape;
			slot.property = bind.property;
			if (bind.shape >= 0) {
				slot.rest = 0.0;
			} else {
				bool valid = false;
				slot.rest = node->get_indexed(bind.property, &valid);
				if (!valid) {
					continue;
				}
			}
			r_slot_of[key] = slots.size();
			slots.push_back(slot);
		}
		bind.slot = r_slot_of[key];
		r_expression.binds.push_back(bind);
	}
}

bool VRMExpressions::is_expression(const Ref<Animation> &p_animation) {
	for (int i = 0; i < p_animation->get_track_count(); i++) {
		// Bone tracks are allowed, as the scene importer gives every animation
		// of a model the eye bones' resting turn.
		switch (p_animation->track_get_type(i)) {
			case Animation::TYPE_BLEND_SHAPE:
			case Animation::TYPE_VALUE:
			case Animation::TYPE_POSITION_3D:
			case Animation::TYPE_ROTATION_3D:
			case Animation::TYPE_SCALE_3D:
				break;
			default:
				return false;
		}
		if (p_animation->track_get_key_count(i) > 1) {
			return false;
		}
	}
	return true;
}

void VRMExpressions::_build() {
	if (built || !is_inside_tree()) {
		return;
	}
	expressions.clear();
	slots.clear();
	const AnimationPlayer *player = Object::cast_to<AnimationPlayer>(get_node_or_null(animation_player));
	if (!player) {
		return;
	}
	built = true;

	HashMap<String, int> slot_of;
	LocalVector<StringName> names;
	player->get_animation_list(&names);
	if (player->has_animation("RESET")) {
		// Its keys are the resting values, not an expression.
		Expression reset;
		_add_binds(player, "RESET", reset, slot_of);
		for (const Bind &bind : reset.binds) {
			Slot &slot = slots.write[bind.slot];
			slot.rest = bind.shape >= 0 ? Variant(bind.weight) : bind.value;
		}
	}

	for (const StringName &name : names) {
		const String text = name;
		if (text == "RESET" || (text.ends_with("Raw") && _kind_of(text.trim_suffix("Raw")) == KIND_LOOK_AT)) {
			continue;
		}
		Expression expression;
		// The plain look animations are what AnimationPlayer users seek in; the
		// Raw ones hold the unscaled expression.
		const StringName raw = text + "Raw";
		const StringName source = player->has_animation(raw) ? raw : name;
		// Motions in the same library are not expressions.
		if (!is_expression(player->get_animation(source))) {
			continue;
		}
		_add_binds(player, source, expression, slot_of);
		const Ref<Animation> animation = player->get_animation(source);
		expression.binary = animation->get_meta("vrm_is_binary", false);
		const char *keys[KIND_MAX] = { "vrm_override_blink", "vrm_override_look_at", "vrm_override_mouth" };
		for (int kind = 0; kind < KIND_MAX; kind++) {
			const String value = animation->get_meta(keys[kind], "none");
			// An expression does not override its own kind.
			if (kind == _kind_of(name)) {
				continue;
			}
			expression.overrides[kind] = value == "block" ? OVERRIDE_BLOCK : (value == "blend" ? OVERRIDE_BLEND : OVERRIDE_NONE);
		}
		expressions.insert(name, expression);
	}
}

void VRMExpressions::rebuild() {
	built = false;
	_build();
	_queue();
	notify_property_list_changed();
}

void VRMExpressions::set_animation_player(const NodePath &p_path) {
	animation_player = p_path;
	built = false;
	_queue();
}

float VRMExpressions::get_output_weight(const StringName &p_name) {
	_build();
	const Expression *expression = expressions.getptr(p_name);
	if (!expression) {
		return 0.0;
	}
	float weight = get_weight(p_name);
	if (expression->binary) {
		weight = weight > 0.5 ? 1.0 : 0.0;
	}

	const Kind kind = _kind_of(p_name);
	if (kind == KIND_OTHER) {
		return weight;
	}
	float suppression = 0.0;
	for (const KeyValue<StringName, Expression> &E : expressions) {
		const Override mode = E.value.overrides[kind];
		if (mode == OVERRIDE_NONE) {
			continue;
		}
		float other = get_weight(E.key);
		if (E.value.binary) {
			other = other > 0.5 ? 1.0 : 0.0;
		}
		if (other > 0.0) {
			suppression += mode == OVERRIDE_BLOCK ? 1.0 : other;
		}
	}
	// A binary expression is either shown in full or not at all.
	if (expression->binary && suppression > 0.0) {
		return 0.0;
	}
	return weight * (1.0 - CLAMP(suppression, 0.0f, 1.0f));
}

void VRMExpressions::apply() {
	queued = false;
	_build();
	if (!built) {
		return;
	}
	Vector<Variant> values;
	for (const Slot &slot : slots) {
		values.push_back(slot.rest);
	}
	for (const KeyValue<StringName, Expression> &E : expressions) {
		const float weight = get_output_weight(E.key);
		if (weight <= 0.0) {
			continue;
		}
		for (const Bind &bind : E.value.binds) {
			Variant &value = values.write[bind.slot];
			const Variant &rest = slots[bind.slot].rest;
			if (bind.shape >= 0) {
				value = float(value) + (bind.weight - float(rest)) * weight;
				continue;
			}
			// Each expression adds its own difference from the resting value.
			switch (rest.get_type()) {
				case Variant::FLOAT:
					value = double(value) + (double(bind.value) - double(rest)) * weight;
					break;
				case Variant::COLOR:
					value = Color(value) + (Color(bind.value) - Color(rest)) * weight;
					break;
				case Variant::VECTOR3:
					value = Vector3(value) + (Vector3(bind.value) - Vector3(rest)) * weight;
					break;
				case Variant::VECTOR4:
					value = Vector4(value) + (Vector4(bind.value) - Vector4(rest)) * weight;
					break;
				default:
					value = weight > 0.5 ? bind.value : value;
					break;
			}
		}
	}
	for (int i = 0; i < slots.size(); i++) {
		Node *node = Object::cast_to<Node>(ObjectDB::get_instance(slots[i].node));
		if (!node) {
			continue;
		}
		if (slots[i].shape >= 0) {
			MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(node);
			if (mesh && slots[i].shape < mesh->get_blend_shape_count()) {
				mesh->set_blend_shape_value(slots[i].shape, values[i]);
			}
		} else {
			node->set_indexed(slots[i].property, values[i]);
		}
	}
}

void VRMExpressions::_queue() {
	if (!queued && is_inside_tree()) {
		queued = true;
		callable_mp(this, &VRMExpressions::apply).call_deferred();
	}
}

void VRMExpressions::set_weight(const StringName &p_name, float p_weight) {
	const float weight = CLAMP(p_weight, 0.0f, 1.0f);
	if (get_weight(p_name) == weight && weights.has(p_name)) {
		return;
	}
	weights[p_name] = weight;
	_queue();
}

float VRMExpressions::get_weight(const StringName &p_name) const {
	const float *weight = weights.getptr(p_name);
	return weight ? *weight : 0.0f;
}

PackedStringArray VRMExpressions::get_expression_names() {
	_build();
	PackedStringArray names;
	for (const KeyValue<StringName, Expression> &E : expressions) {
		names.push_back(E.key);
	}
	return names;
}

void VRMExpressions::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			// Expressions left on in the saved scene are shown again.
			for (const KeyValue<StringName, float> &E : weights) {
				if (E.value > 0.0) {
					_queue();
					break;
				}
			}
			notify_property_list_changed();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			built = false;
			queued = false;
		} break;
	}
}

bool VRMExpressions::_set(const StringName &p_name, const Variant &p_value) {
	const String name = p_name;
	if (!name.begins_with(WEIGHT_PREFIX)) {
		return false;
	}
	set_weight(name.substr(strlen(WEIGHT_PREFIX)), p_value);
	return true;
}

bool VRMExpressions::_get(const StringName &p_name, Variant &r_ret) const {
	const String name = p_name;
	if (!name.begins_with(WEIGHT_PREFIX)) {
		return false;
	}
	r_ret = get_weight(name.substr(strlen(WEIGHT_PREFIX)));
	return true;
}

void VRMExpressions::_get_property_list(List<PropertyInfo> *p_list) const {
	const_cast<VRMExpressions *>(this)->_build();
	Vector<String> names;
	for (const KeyValue<StringName, Expression> &E : expressions) {
		names.push_back(E.key);
	}
	for (const KeyValue<StringName, float> &E : weights) {
		if (!expressions.has(E.key)) {
			names.push_back(E.key);
		}
	}
	for (const String &name : names) {
		p_list->push_back(PropertyInfo(Variant::FLOAT, WEIGHT_PREFIX + name, PROPERTY_HINT_RANGE, "0,1,0.001"));
	}
}

void VRMExpressions::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_animation_player", "path"), &VRMExpressions::set_animation_player);
	ClassDB::bind_method(D_METHOD("get_animation_player"), &VRMExpressions::get_animation_player);
	ClassDB::bind_method(D_METHOD("set_weight", "name", "weight"), &VRMExpressions::set_weight);
	ClassDB::bind_method(D_METHOD("get_weight", "name"), &VRMExpressions::get_weight);
	ClassDB::bind_method(D_METHOD("get_output_weight", "name"), &VRMExpressions::get_output_weight);
	ClassDB::bind_method(D_METHOD("get_expression_names"), &VRMExpressions::get_expression_names);
	ClassDB::bind_method(D_METHOD("apply"), &VRMExpressions::apply);
	ClassDB::bind_method(D_METHOD("rebuild"), &VRMExpressions::rebuild);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "animation_player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AnimationPlayer"), "set_animation_player", "get_animation_player");
}
