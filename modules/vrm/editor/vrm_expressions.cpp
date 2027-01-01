#include "vrm_import.h"

#include "../vrm_expressions_node.h"
#include "../vrm_look_at_3d.h"

#include "modules/gltf/structures/gltf_mesh.h"
#include "scene/animation/animation_player.h"

// Weights of exactly 0.5 or 1 upset Godot's normals and tangents.
static const float BLEND_FUDGE = 0.99999f;

// Values to restore in the RESET animation.
struct Defaults {
	HashMap<String, Variant> values;
	HashMap<String, float> shapes;
	HashMap<String, Quaternion> rotations;
};

static Color _color_of(const Array &p_values) {
	return p_values.size() < 4 ? Color() : Color(p_values[0], p_values[1], p_values[2], p_values[3]);
}

static void _key_value(const Ref<Animation> &p_animation, const String &p_path, Animation::InterpolationType p_interpolation, double p_time, const Variant &p_value) {
	const int track = p_animation->add_track(Animation::TYPE_VALUE);
	p_animation->track_set_path(track, NodePath(p_path));
	p_animation->track_set_interpolation_type(track, p_interpolation);
	p_animation->track_insert_key(track, p_time, p_value);
}

static void _key_shape(const Ref<Animation> &p_animation, const String &p_path, Animation::InterpolationType p_interpolation, double p_time, float p_weight) {
	const int track = p_animation->add_track(Animation::TYPE_BLEND_SHAPE);
	p_animation->track_set_path(track, NodePath(p_path));
	p_animation->track_set_interpolation_type(track, p_interpolation);
	p_animation->blend_shape_track_insert_key(track, p_time, p_weight);
}

static void _key_rotation(const Ref<Animation> &p_animation, const String &p_path, double p_time, const Quaternion &p_rotation) {
	const int track = p_animation->add_track(Animation::TYPE_ROTATION_3D);
	p_animation->track_set_path(track, NodePath(p_path));
	p_animation->track_set_interpolation_type(track, Animation::INTERPOLATION_LINEAR);
	p_animation->rotation_track_insert_key(track, p_time, p_rotation);
}

static void _add(const Ref<AnimationLibrary> &p_library, const String &p_name, const Ref<Animation> &p_animation) {
	String name = p_name;
	for (const String &c : { String("/"), String(":"), String(","), String("[") }) {
		name = name.replace(c, "_");
	}
	if (!name.is_empty() && !p_library->has_animation(name)) {
		p_library->add_animation(name, p_animation);
	}
}

// Where the two eyes are, for models that look by turning them.
struct Eyes {
	bool found = false;
	String left_path, right_path;
	Quaternion left_rest, right_rest;
};

static Eyes _find_eyes(const VRMImport &p_import) {
	Eyes eyes;
	const int left = p_import.bone_of(p_import.human_bones.has("leftEye") ? p_import.human_bones["leftEye"] : -1);
	const int right = p_import.bone_of(p_import.human_bones.has("rightEye") ? p_import.human_bones["rightEye"] : -1);
	if (left < 0 || right < 0) {
		return eyes;
	}
	const String skeleton = String(p_import.root->get_path_to(p_import.skeleton));
	eyes.found = true;
	eyes.left_path = skeleton + ":" + p_import.skeleton->get_bone_name(left);
	eyes.right_path = skeleton + ":" + p_import.skeleton->get_bone_name(right);
	eyes.left_rest = p_import.skeleton->get_bone_rest(left).basis.get_rotation_quaternion();
	eyes.right_rest = p_import.skeleton->get_bone_rest(right).basis.get_rotation_quaternion();
	return eyes;
}

// One look direction: both eyes turned about p_axis by their degrees. The key
// sits at the input angle, as a fraction of 180 (or of 90 for VRM 0.x), so that
// seeking to the angle gives the pose for it.
static void _look(const Ref<AnimationLibrary> &p_library, const String &p_name, const Eyes &p_eyes, const Vector3 &p_axis,
		double p_left_time, double p_left_degrees, double p_right_time, double p_right_degrees) {
	Ref<Animation> animation;
	animation.instantiate();
	_key_rotation(animation, p_eyes.left_path, p_left_time, p_eyes.left_rest * Quaternion(p_axis, Math::deg_to_rad(p_left_degrees)));
	_key_rotation(animation, p_eyes.right_path, p_right_time, p_eyes.right_rest * Quaternion(p_axis, Math::deg_to_rad(p_right_degrees)));
	_add(p_library, p_name, animation);
}

// VRM 0.x.

static const char *_preset_0(const String &p_name) {
	static const char *names[][2] = {
		{ "joy", "happy" }, { "angry", "angry" }, { "sorrow", "sad" }, { "fun", "relaxed" },
		{ "a", "aa" }, { "i", "ih" }, { "u", "ou" }, { "e", "ee" }, { "o", "oh" },
		{ "blink", "blink" }, { "blink_l", "blinkLeft" }, { "blink_r", "blinkRight" },
		{ "lookup", "lookUp" }, { "lookdown", "lookDown" }, { "lookleft", "lookLeft" }, { "lookright", "lookRight" },
		{ "neutral", "neutral" }
	};
	for (const auto &pair : names) {
		if (p_name == pair[0]) {
			return pair[1];
		}
	}
	return nullptr;
}

static void _expressions_0(VRMImport &p_import, const Ref<AnimationLibrary> &p_library, Defaults &r_defaults) {
	const Dictionary master = p_import.vrm.get("blendShapeMaster", Dictionary());
	const Dictionary first_person = p_import.vrm.get("firstPerson", Dictionary());
	const bool looks_with_bones = String(first_person.get("lookAtTypeName", "")) == "Bone";

	// Material name to mesh and surface.
	HashMap<String, Vector2i> surfaces;
	const Vector<Ref<GLTFMesh>> meshes = p_import.state->get_meshes();
	for (int i = 0; i < meshes.size(); i++) {
		const Ref<ImporterMesh> mesh = meshes[i]->get_mesh();
		for (int j = 0; mesh.is_valid() && j < mesh->get_surface_count(); j++) {
			const Ref<Material> material = mesh->get_surface_material(j);
			if (material.is_valid()) {
				surfaces[material->get_name()] = Vector2i(i, j);
			}
		}
	}

	const Array groups = master.get("blendShapeGroups", Array());
	for (int i = 0; i < groups.size(); i++) {
		const Dictionary group = groups[i];
		const bool binary = group.get("isBinary", false);
		const Animation::InterpolationType interpolation = binary ? Animation::INTERPOLATION_NEAREST : Animation::INTERPOLATION_LINEAR;
		Ref<Animation> animation;
		animation.instantiate();

		const Array material_values = group.get("materialValues", Array());
		for (int j = 0; j < material_values.size(); j++) {
			const Dictionary bind = material_values[j];
			const Vector2i *surface = surfaces.getptr(bind.get("materialName", ""));
			if (!surface) {
				continue;
			}
			ImporterMeshInstance3D *instance = p_import.mesh_instance_of_mesh(surface->x);
			if (!instance) {
				continue;
			}
			const Ref<ShaderMaterial> material = instance->get_mesh()->get_surface_material(surface->y);
			if (material.is_null()) {
				continue;
			}
			String property = bind.get("propertyName", "");
			const Array target = bind.get("targetValue", Array());
			// "_MainTex" moves the texture, which is what "_MainTex_ST" holds.
			if (property == "_MainTex") {
				property = "_MainTex_ST";
			}
			const Variant original = material->get_shader_parameter(property);
			Variant value;
			if (original.get_type() == Variant::COLOR && target.size() >= 4) {
				value = Color(target[0], target[1], target[2], target[3]);
			} else if (original.get_type() == Variant::VECTOR4 && target.size() >= 4) {
				value = Vector4(target[0], target[1], target[2], target[3]);
			} else if (original.get_type() == Variant::FLOAT && !target.is_empty()) {
				value = target[0];
			} else {
				continue;
			}
			const String path = String(p_import.root->get_path_to(instance)) + ":mesh:surface_" + itos(surface->y) + "/material:shader_parameter/" + property;
			_key_value(animation, path, interpolation, 0.0, value);
			r_defaults.values[path] = original;
		}

		const Array binds = group.get("binds", Array());
		for (int j = 0; j < binds.size(); j++) {
			const Dictionary bind = binds[j];
			ImporterMeshInstance3D *instance = p_import.mesh_instance_of_mesh(int(bind.get("mesh", -1)));
			const int shape = bind.get("index", -1);
			if (!instance || instance->get_mesh().is_null() || shape < 0 || shape >= instance->get_mesh()->get_blend_shape_count()) {
				WARN_PRINT(vformat("VRM: expression '%s' names a blend shape that is not there.", group.get("name", "")));
				continue;
			}
			const String path = String(p_import.root->get_path_to(instance)) + ":" + instance->get_mesh()->get_blend_shape_name(shape);
			_key_shape(animation, path, interpolation, 0.0, BLEND_FUDGE * float(bind.get("weight", 100.0)) / 100.0f);
			r_defaults.shapes[path] = 0.0;
		}

		const String preset = group.get("presetName", "unknown");
		const char *renamed = _preset_0(preset);
		if (renamed) {
			animation->set_name(renamed);
			animation->set_meta("vrm_is_binary", binary);
			const bool look = preset.begins_with("look");
			if (look) {
				_add(p_library, String(renamed) + "Raw", animation);
			}
			if (!look || !looks_with_bones) {
				_add(p_library, renamed, animation);
			}
		} else {
			animation->set_name(group.get("name", preset));
			_add(p_library, group.get("name", preset), animation);
		}
	}

	if (!looks_with_bones) {
		return;
	}
	const Eyes eyes = _find_eyes(p_import);
	if (!eyes.found) {
		return;
	}
	const auto map = [&](const char *p_key) {
		const Dictionary range = first_person.get(p_key, Dictionary());
		return Vector2(double(range.get("xRange", 90.0)) / 90.0, range.get("yRange", 10.0));
	};
	const Vector2 inner = map("lookAtHorizontalInner");
	const Vector2 outer = map("lookAtHorizontalOuter");
	const Vector2 up = map("lookAtVerticalUp");
	const Vector2 down = map("lookAtVerticalDown");
	const Vector3 yaw(0, 0, 1);
	const Vector3 pitch(1, 0, 0);
	_look(p_library, "lookLeft", eyes, yaw, outer.x, -outer.y, inner.x, -inner.y);
	_look(p_library, "lookRight", eyes, yaw, inner.x, inner.y, outer.x, outer.y);
	_look(p_library, "lookUp", eyes, pitch, up.x, -up.y, up.x, -up.y);
	_look(p_library, "lookDown", eyes, pitch, down.x, down.y, down.x, down.y);
	r_defaults.rotations[eyes.left_path] = eyes.left_rest;
	r_defaults.rotations[eyes.right_path] = eyes.right_rest;
}

// VRM 1.0.

static const char *_range_of_look(const String &p_name) {
	if (p_name == "lookLeft" || p_name == "lookRight") {
		return "rangeMapHorizontalOuter";
	}
	if (p_name == "lookDown") {
		return "rangeMapVerticalDown";
	}
	return p_name == "lookUp" ? "rangeMapVerticalUp" : nullptr;
}

static Ref<Animation> _expression_1(VRMImport &p_import, const String &p_name, const Dictionary &p_expression, const Dictionary &p_look_at, Defaults &r_defaults) {
	Ref<Animation> animation;
	animation.instantiate();
	animation->set_name(p_name);

	// Look expressions are keyed at their input angle, scaled by their output.
	float weight = 1.0;
	double time = 0.0;
	const char *range_key = _range_of_look(p_name);
	if (range_key && !p_look_at.is_empty()) {
		const Dictionary range = p_look_at.get(range_key, Dictionary());
		weight = range.get("outputScale", 1.0);
		time = double(range.get("inputMaxValue", 90.0)) / 180.0;
	}

	const bool binary = p_expression.get("isBinary", false);
	const Animation::InterpolationType interpolation = binary ? Animation::INTERPOLATION_NEAREST : Animation::INTERPOLATION_LINEAR;
	animation->set_meta("vrm_is_binary", binary);
	animation->set_meta("vrm_override_blink", p_expression.get("overrideBlink", "none"));
	animation->set_meta("vrm_override_look_at", p_expression.get("overrideLookAt", "none"));
	animation->set_meta("vrm_override_mouth", p_expression.get("overrideMouth", "none"));

	// glTF material index to the surfaces that use it.
	const auto surfaces_of = [&](int p_material) {
		Vector<Pair<ImporterMeshInstance3D *, int>> found;
		const Vector<Ref<Material>> materials = p_import.state->get_materials();
		if (p_material < 0 || p_material >= materials.size()) {
			return found;
		}
		const Vector<Ref<GLTFMesh>> meshes = p_import.state->get_meshes();
		for (int i = 0; i < meshes.size(); i++) {
			const Ref<ImporterMesh> mesh = meshes[i]->get_mesh();
			for (int j = 0; mesh.is_valid() && j < mesh->get_surface_count(); j++) {
				ImporterMeshInstance3D *instance = mesh->get_surface_material(j) == materials[p_material] ? p_import.mesh_instance_of_mesh(i) : nullptr;
				if (instance) {
					found.push_back({ instance, j });
				}
			}
		}
		return found;
	};
	const auto surface_path = [&](const Pair<ImporterMeshInstance3D *, int> &p_surface) {
		return String(p_import.root->get_path_to(p_surface.first)) + ":mesh:surface_" + itos(p_surface.second) + "/material:";
	};

	const Array transforms = p_expression.get("textureTransformBinds", Array());
	for (int i = 0; i < transforms.size(); i++) {
		const Dictionary bind = transforms[i];
		const Array scale = bind.get("scale", Array({ 1.0, 1.0 }));
		const Array offset = bind.get("offset", Array({ 0.0, 0.0 }));
		for (const Pair<ImporterMeshInstance3D *, int> &surface : surfaces_of(bind.get("material", -1))) {
			const Ref<Material> material = surface.first->get_mesh()->get_surface_material(surface.second);
			const String base = surface_path(surface);
			const auto key = [&](const String &p_property, const Variant &p_original, const Variant &p_target) {
				const Variant value = Animation::interpolate_variant(p_original, p_target, weight);
				_key_value(animation, base + p_property, interpolation, time, value);
				r_defaults.values[base + p_property] = p_original;
			};
			const Ref<ShaderMaterial> shader = material;
			const Ref<BaseMaterial3D> standard = material;
			if (shader.is_valid()) {
				const Variant original = shader->get_shader_parameter("_MainTex_ST");
				if (original.get_type() != Variant::VECTOR4) {
					continue;
				}
				const Vector4 target(scale[0], scale[1], offset[0], offset[1]);
				key("shader_parameter/_MainTex_ST", original, target);
				if (shader->get_next_pass().is_valid()) {
					key("next_pass:shader_parameter/_MainTex_ST", original, target);
				}
			} else if (standard.is_valid()) {
				key("uv1_offset", standard->get_uv1_offset(), Vector3(offset[0], offset[1], 0));
				key("uv1_scale", standard->get_uv1_scale(), Vector3(scale[0], scale[1], 1));
			}
		}
	}

	const Array colors = p_expression.get("materialColorBinds", Array());
	for (int i = 0; i < colors.size(); i++) {
		const Dictionary bind = colors[i];
		const String type = bind.get("type", "");
		// Linear in the file, sRGB in Godot's materials.
		Color target = _color_of(bind.get("targetValue", Array())).linear_to_srgb();
		if (type != "color" && type != "outlineColor") {
			target.a = 1.0;
		}
		for (const Pair<ImporterMeshInstance3D *, int> &surface : surfaces_of(bind.get("material", -1))) {
			const Ref<Material> material = surface.first->get_mesh()->get_surface_material(surface.second);
			const Ref<ShaderMaterial> shader = material;
			const Ref<BaseMaterial3D> standard = material;
			String property;
			Color original;
			if (shader.is_valid()) {
				const String uniform = type == "color" ? "_Color" : type == "emissionColor" ? "_EmissionColor"
						: type == "shadeColor"										   ? "_ShadeColor"
						: type == "matcapColor"										   ? "_MatcapColor"
						: type == "rimColor"										   ? "_RimColor"
						: type == "outlineColor"									   ? "_OutlineColor"
																					   : "";
				const Variant value = uniform.is_empty() ? Variant() : shader->get_shader_parameter(uniform);
				if (value.get_type() != Variant::COLOR) {
					continue;
				}
				original = value;
				property = "shader_parameter/" + uniform;
				if (type == "outlineColor") {
					if (shader->get_next_pass().is_null()) {
						continue;
					}
					property = "next_pass:" + property;
				}
			} else if (standard.is_valid() && type == "color") {
				original = standard->get_albedo();
				property = "albedo_color";
			} else if (standard.is_valid() && type == "emissionColor") {
				original = standard->get_emission();
				property = "emission";
			} else {
				continue;
			}
			const String path = surface_path(surface) + property;
			_key_value(animation, path, interpolation, time, original.lerp(target, weight));
			r_defaults.values[path] = original;
		}
	}

	const Array morphs = p_expression.get("morphTargetBinds", Array());
	for (int i = 0; i < morphs.size(); i++) {
		const Dictionary bind = morphs[i];
		ImporterMeshInstance3D *instance = p_import.mesh_instance_of_node(bind.get("node", -1));
		const int shape = bind.get("index", -1);
		if (!instance || instance->get_mesh().is_null() || shape < 0 || shape >= instance->get_mesh()->get_blend_shape_count()) {
			WARN_PRINT(vformat("VRM: expression '%s' names a blend shape that is not there.", p_name));
			continue;
		}
		const String name = instance->get_mesh()->get_blend_shape_name(shape);
		const float value = BLEND_FUDGE * float(bind.get("weight", 1.0)) * weight;
		// The same shape again on any headless copy of the mesh.
		for (Node *node = instance; node;) {
			const String path = String(p_import.root->get_path_to(node)) + ":" + name;
			_key_shape(animation, path, interpolation, time, value);
			r_defaults.shapes[path] = 0.0;
			Node *const *copy = p_import.head_hidden.getptr(node);
			node = copy ? *copy : nullptr;
		}
	}
	return animation;
}

static void _expressions_1(VRMImport &p_import, const Ref<AnimationLibrary> &p_library, Defaults &r_defaults) {
	const Dictionary expressions = p_import.vrm.get("expressions", Dictionary());
	const Dictionary look_at = p_import.vrm.get("lookAt", Dictionary());
	const bool looks_with_bones = String(look_at.get("type", "")) == "bone";
	const Dictionary preset = expressions.get("preset", Dictionary());
	const Dictionary custom = expressions.get("custom", Dictionary());

	for (const KeyValue<Variant, Variant> &E : preset) {
		const String name = E.key;
		const bool look = _range_of_look(name) != nullptr;
		if (!looks_with_bones || !look) {
			_add(p_library, name, _expression_1(p_import, name, E.value, look_at, r_defaults));
		}
		if (look) {
			_add(p_library, name + "Raw", _expression_1(p_import, name + "Raw", E.value, Dictionary(), r_defaults));
		}
	}
	for (const KeyValue<Variant, Variant> &E : custom) {
		const String name = E.key;
		if (!preset.has(name) && !_range_of_look(name)) {
			_add(p_library, name, _expression_1(p_import, name, E.value, look_at, r_defaults));
		}
	}

	if (!looks_with_bones) {
		return;
	}
	const Eyes eyes = _find_eyes(p_import);
	if (!eyes.found) {
		return;
	}
	const auto map = [&](const char *p_key) {
		const Dictionary range = look_at.get(p_key, Dictionary());
		return Vector2(double(range.get("inputMaxValue", 90.0)) / 180.0, range.get("outputScale", 10.0));
	};
	const Vector2 inner = map("rangeMapHorizontalInner");
	const Vector2 outer = map("rangeMapHorizontalOuter");
	const Vector2 up = map("rangeMapVerticalUp");
	const Vector2 down = map("rangeMapVerticalDown");
	const Vector3 yaw(0, 0, 1);
	const Vector3 pitch(1, 0, 0);
	// Looking left turns the left eye outwards and the right eye inwards.
	_look(p_library, "lookLeft", eyes, yaw, outer.x, -outer.y, inner.x, -inner.y);
	_look(p_library, "lookRight", eyes, yaw, inner.x, inner.y, outer.x, outer.y);
	_look(p_library, "lookUp", eyes, pitch, up.x, -up.y, up.x, -up.y);
	_look(p_library, "lookDown", eyes, pitch, down.x, down.y, down.x, down.y);
	r_defaults.rotations[eyes.left_path] = eyes.left_rest;
	r_defaults.rotations[eyes.right_path] = eyes.right_rest;
}

void vrm_create_animations(VRMImport &p_import) {
	// VRM does not carry animations the glTF way.
	const TypedArray<Node> players = p_import.root->find_children("*", "AnimationPlayer", true, false);
	for (int i = 0; i < players.size(); i++) {
		Node *player = Object::cast_to<Node>(players[i]);
		player->get_parent()->remove_child(player);
		memdelete(player);
	}

	AnimationPlayer *player = memnew(AnimationPlayer);
	player->set_name("AnimationPlayer");
	p_import.root->add_child(player, true);
	player->set_owner(p_import.root);

	Ref<AnimationLibrary> library;
	library.instantiate();
	Defaults defaults;
	if (p_import.is_vrm_0) {
		_expressions_0(p_import, library, defaults);
	} else {
		_expressions_1(p_import, library, defaults);
	}

	Ref<Animation> reset;
	reset.instantiate();
	reset->set_name("RESET");
	for (const KeyValue<String, Variant> &E : defaults.values) {
		_key_value(reset, E.key, Animation::INTERPOLATION_LINEAR, 0.0, E.value);
	}
	for (const KeyValue<String, float> &E : defaults.shapes) {
		_key_shape(reset, E.key, Animation::INTERPOLATION_LINEAR, 0.0, E.value);
	}
	for (const KeyValue<String, Quaternion> &E : defaults.rotations) {
		_key_rotation(reset, E.key, 0.0, E.value);
	}
	_add(library, "RESET", reset);
	player->add_animation_library("", library);
}

// The nodes that drive the expressions and the eyes at run time.
void vrm_setup_look_at(VRMImport &p_import) {
	VRMExpressions *expressions = memnew(VRMExpressions);
	expressions->set_name("VRMExpressions");
	p_import.root->add_child(expressions, true);
	expressions->set_owner(p_import.root);
	expressions->set_unique_name_in_owner(true);

	VRMLookAt3D *look_at = memnew(VRMLookAt3D);
	look_at->set_name("VRMLookAt");
	p_import.skeleton->add_child(look_at, true);
	look_at->set_owner(p_import.root);
	look_at->set_unique_name_in_owner(true);
	look_at->set_offset_from_head(p_import.look_offset);

	const Dictionary source = p_import.vrm.get(p_import.is_vrm_0 ? "firstPerson" : "lookAt", Dictionary());
	const String type = source.get(p_import.is_vrm_0 ? "lookAtTypeName" : "type", "");
	look_at->set_type(type.to_lower() == "bone" ? VRMLookAt3D::TYPE_BONE : VRMLookAt3D::TYPE_EXPRESSION);

	// The same four maps under each version's names.
	const char *keys[VRMLookAt3D::RANGE_MAX][2] = {
		{ "lookAtHorizontalInner", "rangeMapHorizontalInner" },
		{ "lookAtHorizontalOuter", "rangeMapHorizontalOuter" },
		{ "lookAtVerticalDown", "rangeMapVerticalDown" },
		{ "lookAtVerticalUp", "rangeMapVerticalUp" },
	};
	const bool bones = look_at->get_type() == VRMLookAt3D::TYPE_BONE;
	for (int i = 0; i < VRMLookAt3D::RANGE_MAX; i++) {
		const Dictionary range = source.get(keys[i][p_import.is_vrm_0 ? 0 : 1], Dictionary());
		const double input = range.get(p_import.is_vrm_0 ? "xRange" : "inputMaxValue", 90.0);
		const double output = range.get(p_import.is_vrm_0 ? "yRange" : "outputScale", bones ? 10.0 : 1.0);
		look_at->set_range(VRMLookAt3D::Range(i), Vector2(input, output));
	}
}
