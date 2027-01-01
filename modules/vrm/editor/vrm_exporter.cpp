#include "vrm_exporter.h"

#include "../vrm_constraints_3d.h"
#include "../vrm_expressions_node.h"
#include "../vrm_look_at_3d.h"
#include "../vrm_spring_bones_3d.h"

#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/import/3d/resource_importer_scene.h"
#include "modules/gltf/gltf_document.h"
#include "modules/gltf/structures/gltf_node.h"
#include "modules/gltf/structures/gltf_skeleton.h"
#include "modules/gltf/structures/gltf_texture.h"
#include "scene/3d/bone_attachment_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/animation/animation_player.h"
#include "scene/gui/popup_menu.h"
#include "scene/resources/3d/skin.h"
#include "scene/resources/skeleton_profile.h"

// What one expression changes, in terms of the scene being exported.
struct VRMExportExpression {
	struct Morph {
		ObjectID node;
		int shape = 0;
		float weight = 0.0;
	};
	struct Value {
		Ref<Material> material;
		String parameter;
		Variant value;
		bool outline = false;
	};
	String name;
	Vector<Morph> morphs;
	Vector<Value> values;
	bool binary = false;
	String override_blink = "none";
	String override_look_at = "none";
	String override_mouth = "none";
};

struct VRMExportData {
	Skeleton3D *skeleton = nullptr; // Of the copy.
	Dictionary meta;
	Vector<VRMExportExpression> expressions;
	// Stand-ins the glTF writer sees, and the materials they replace.
	Vector<Ref<Material>> originals;
	Vector<Ref<Material>> stand_ins;
	Vector<int> zwrite_priorities;
	Vector<int> blend_priorities;
	// Material parameters at rest, where an expression may have moved them.
	HashMap<String, Variant> resting;
	HashMap<ObjectID, String> first_person;

	Dictionary look_at;
	Vector3 look_offset;
	TypedArray<VRMSpring> springs;
	TypedArray<VRMConstraint> constraints;
	Vector<Vector3> constraint_axes;
	// How far a bone's axes were turned for the file.
	HashMap<String, Quaternion> turned;
};

// The glTF writer's hooks: images first, the VRM extensions at the end.
class VRMExportExtension : public GLTFDocumentExtension {
	GDCLASS(VRMExportExtension, GLTFDocumentExtension);

	HashMap<Ref<Texture2D>, int> textures;
	HashMap<Ref<Texture2D>, int> images;
	HashMap<ObjectID, Ref<GLTFNode>> mesh_nodes;

	int _add_texture(const Ref<GLTFState> &p_state, const Ref<Texture2D> &p_texture);
	int _node_of_bone(const Ref<GLTFState> &p_state, const String &p_bone) const;
	Variant _parameter(const Ref<ShaderMaterial> &p_material, const String &p_name, const Variant &p_default) const;
	Dictionary _material(const Ref<ShaderMaterial> &p_material, const String &p_name, HashSet<String> &r_used) const;

public:
	VRMExportData *data = nullptr;

	virtual Error export_preflight(Ref<GLTFState> p_state, Node *p_root) override { return data ? OK : ERR_SKIP; }
	virtual Error export_preserialize(Ref<GLTFState> p_state) override;
	virtual Error export_node(Ref<GLTFState> p_state, Ref<GLTFNode> p_gltf_node, Dictionary &r_json, Node *p_node) override;
	virtual Error export_post(Ref<GLTFState> p_state) override;
};

static const char *TEXTURE_PARAMETERS[] = { "_MainTex", "_ShadeTexture", "_ShadingGradeTexture", "_BumpMap",
	"_EmissionMap", "_RimTexture", "_SphereAdd", "_UvAnimMaskTexture", "_OutlineWidthTexture" };

int VRMExportExtension::_add_texture(const Ref<GLTFState> &p_state, const Ref<Texture2D> &p_texture) {
	if (p_texture.is_null()) {
		return -1;
	}
	if (const int *known = textures.getptr(p_texture)) {
		return *known;
	}
	Vector<Ref<Texture2D>> all_images = p_state->get_images();
	Vector<Ref<GLTFTexture>> all_textures = p_state->get_textures();
	Ref<GLTFTexture> texture;
	texture.instantiate();
	texture->set_src_image(all_images.size());
	images.insert(p_texture, all_images.size());
	textures.insert(p_texture, all_textures.size());
	all_images.push_back(p_texture);
	all_textures.push_back(texture);
	p_state->set_images(all_images);
	p_state->set_textures(all_textures);
	return textures[p_texture];
}

Error VRMExportExtension::export_preserialize(Ref<GLTFState> p_state) {
	for (const Ref<Material> &original : data->originals) {
		const Ref<ShaderMaterial> material = original;
		if (material.is_null()) {
			continue;
		}
		for (const char *name : TEXTURE_PARAMETERS) {
			_add_texture(p_state, material->get_shader_parameter(name));
		}
	}
	_add_texture(p_state, data->meta.get("thumbnail_image", Variant()));
	return OK;
}

Error VRMExportExtension::export_node(Ref<GLTFState> p_state, Ref<GLTFNode> p_gltf_node, Dictionary &r_json, Node *p_node) {
	if (p_gltf_node->get_mesh() >= 0 && Object::cast_to<MeshInstance3D>(p_node)) {
		mesh_nodes.insert(p_node->get_instance_id(), p_gltf_node);
	}
	return OK;
}

int VRMExportExtension::_node_of_bone(const Ref<GLTFState> &p_state, const String &p_bone) const {
	const int bone = data->skeleton->find_bone(p_bone);
	for (const Ref<GLTFSkeleton> &skeleton : p_state->get_skeletons()) {
		if (bone >= 0 && skeleton->get_godot_skeleton() == data->skeleton) {
			return skeleton->get_godot_bone_node().get(bone, -1);
		}
	}
	return -1;
}

Variant VRMExportExtension::_parameter(const Ref<ShaderMaterial> &p_material, const String &p_name, const Variant &p_default) const {
	const Variant *resting = data->resting.getptr(itos(int64_t(uint64_t(p_material->get_instance_id()))) + "/" + p_name);
	const Variant value = resting ? *resting : p_material->get_shader_parameter(p_name);
	return value.get_type() == Variant::NIL ? p_default : value;
}

static Array _array(const Color &p_color, bool p_alpha = false) {
	Array values = { p_color.r, p_color.g, p_color.b };
	if (p_alpha) {
		values.push_back(p_color.a);
	}
	return values;
}

static Array _array(const Vector3 &p_vector) {
	return { p_vector.x, p_vector.y, p_vector.z };
}

// Whether the shader really has a render mode: the shared MToon code also
// names them in comments.
static bool _has_render_mode(const String &p_code, const char *p_mode) {
	for (const String &line : p_code.split("\n")) {
		if (line.strip_edges().begins_with("render_mode") && line.contains(p_mode)) {
			return true;
		}
	}
	return false;
}

// VRM 1.0 offsets are 0 to 9 for transparency that writes depth and -9 to 0
// for the rest. Priorities already laid out that way, as a VRM 1.0 import
// leaves them, are kept; others, such as from VRM 0.x, keep their order.
static int _queue_offset(const Vector<int> &p_sorted, int p_priority, bool p_zwrite) {
	const int low = p_zwrite ? -19 : -9;
	const int high = p_zwrite ? -10 : 0;
	if (p_sorted[0] >= low && p_sorted[p_sorted.size() - 1] <= high) {
		return p_zwrite ? p_priority + 19 : p_priority;
	}
	const int rank = p_sorted.find(p_priority);
	return p_zwrite ? MIN(rank, 9) : -MIN(int(p_sorted.size()) - 1 - rank, 9);
}

// An MToon ShaderMaterial as a glTF material with VRMC_materials_mtoon.
Dictionary VRMExportExtension::_material(const Ref<ShaderMaterial> &p_material, const String &p_name, HashSet<String> &r_used) const {
	const Ref<Shader> shader = p_material->get_shader();
	const String code = shader->get_code();
	const bool cutout = code.contains("#define ALPHA_CUTOUT");
	const bool blend = code.contains("#define ALPHA_BLEND");
	const bool zwrite = blend && _has_render_mode(code, "depth_draw_always");

	const auto number = [&](const char *p_parameter, double p_default) {
		return double(_parameter(p_material, p_parameter, p_default));
	};
	// Colour parameters are sRGB; the file's factors are linear.
	const auto color = [&](const char *p_parameter, const Color &p_default) {
		return Color(_parameter(p_material, p_parameter, p_default)).srgb_to_linear();
	};
	const Vector4 st = _parameter(p_material, "_MainTex_ST", Vector4(1, 1, 0, 0));
	const auto info = [&](const char *p_parameter) {
		const int *index = textures.getptr(Ref<Texture2D>(p_material->get_shader_parameter(p_parameter)));
		Dictionary result;
		if (!index) {
			return result;
		}
		result["index"] = *index;
		if (!st.is_equal_approx(Vector4(1, 1, 0, 0))) {
			Dictionary transform;
			transform["scale"] = Array({ st.x, st.y });
			transform["offset"] = Array({ st.z, st.w });
			Dictionary extensions;
			extensions["KHR_texture_transform"] = transform;
			result["extensions"] = extensions;
			r_used.insert("KHR_texture_transform");
		}
		return result;
	};
	const auto put = [](Dictionary &r_to, const char *p_key, const Dictionary &p_info) {
		if (!p_info.is_empty()) {
			r_to[p_key] = p_info;
		}
	};

	Dictionary pbr;
	pbr["baseColorFactor"] = _array(color("_Color", Color(1, 1, 1, 1)), true);
	pbr["metallicFactor"] = 0.0;
	pbr["roughnessFactor"] = 1.0;
	put(pbr, "baseColorTexture", info("_MainTex"));

	Dictionary material;
	material["name"] = p_name;
	material["pbrMetallicRoughness"] = pbr;
	material["alphaMode"] = cutout ? "MASK" : (blend ? "BLEND" : "OPAQUE");
	if (cutout) {
		material["alphaCutoff"] = number("_Cutoff", 0.5);
	}
	material["doubleSided"] = _has_render_mode(code, "cull_disabled");
	Dictionary normal = info("_BumpMap");
	if (!normal.is_empty()) {
		normal["scale"] = number("_BumpScale", 1.0);
		material["normalTexture"] = normal;
	}
	material["emissiveFactor"] = _array(color("_EmissionColor", Color(0, 0, 0)));
	put(material, "emissiveTexture", info("_EmissionMap"));

	Dictionary mtoon;
	mtoon["specVersion"] = "1.0";
	mtoon["transparentWithZWrite"] = zwrite;
	mtoon["renderQueueOffsetNumber"] = blend ? _queue_offset(zwrite ? data->zwrite_priorities : data->blend_priorities, p_material->get_render_priority(), zwrite) : 0;
	mtoon["shadeColorFactor"] = _array(color("_ShadeColor", Color(0.97, 0.81, 0.86)));
	put(mtoon, "shadeMultiplyTexture", info("_ShadeTexture"));
	mtoon["shadingShiftFactor"] = number("_ShadeShift", 0.0);
	Dictionary shift = info("_ShadingGradeTexture");
	if (!shift.is_empty()) {
		shift["scale"] = number("_ShadingGradeRate", 1.0);
		mtoon["shadingShiftTexture"] = shift;
	}
	mtoon["shadingToonyFactor"] = number("_ShadeToony", 0.9);
	mtoon["giEqualizationFactor"] = CLAMP(1.0 - number("_IndirectLightIntensity", 0.1), 0.0, 1.0);
	mtoon["matcapFactor"] = _array(color("_MatcapColor", Color(0, 0, 0)));
	put(mtoon, "matcapTexture", info("_SphereAdd"));
	mtoon["parametricRimColorFactor"] = _array(color("_RimColor", Color(0, 0, 0)));
	put(mtoon, "rimMultiplyTexture", info("_RimTexture"));
	mtoon["rimLightingMixFactor"] = number("_RimLightingMix", 0.0);
	mtoon["parametricRimFresnelPowerFactor"] = number("_RimFresnelPower", 1.0);
	mtoon["parametricRimLiftFactor"] = number("_RimLift", 0.0);

	const Ref<ShaderMaterial> outline = p_material->get_next_pass();
	const int width_mode = outline.is_valid() ? int(number("_OutlineWidthMode", 1.0)) : 0;
	mtoon["outlineWidthMode"] = width_mode == 1 ? "worldCoordinates" : (width_mode == 2 ? "screenCoordinates" : "none");
	// The shader's world width is in centimetres.
	mtoon["outlineWidthFactor"] = width_mode == 1 ? number("_OutlineWidth", 0.5) / 100.0 : (width_mode == 2 ? number("_OutlineWidth", 0.5) : 0.0);
	put(mtoon, "outlineWidthMultiplyTexture", info("_OutlineWidthTexture"));
	mtoon["outlineColorFactor"] = _array(color("_OutlineColor", Color(0, 0, 0)));
	mtoon["outlineLightingMixFactor"] = number("_OutlineLightingMix", 0.0);
	mtoon["uvAnimationScrollXSpeedFactor"] = number("_UvAnimScrollX", 0.0);
	mtoon["uvAnimationScrollYSpeedFactor"] = number("_UvAnimScrollY", 0.0);
	mtoon["uvAnimationRotationSpeedFactor"] = number("_UvAnimRotation", 0.0);
	put(mtoon, "uvAnimationMaskTexture", info("_UvAnimMaskTexture"));

	Dictionary extensions;
	extensions["VRMC_materials_mtoon"] = mtoon;
	r_used.insert("VRMC_materials_mtoon");
	const double strength = number("_EmissionMultiplier", 1.0);
	if (!Math::is_equal_approx(strength, 1.0)) {
		Dictionary emissive;
		emissive["emissiveStrength"] = strength;
		extensions["KHR_materials_emissive_strength"] = emissive;
		r_used.insert("KHR_materials_emissive_strength");
	}
	material["extensions"] = extensions;
	return material;
}

static String _vrm_name(const String &p_profile_name) {
	return p_profile_name.left(1).to_lower() + p_profile_name.substr(1);
}

// The VRM 1.0 meta object, from metadata written by either version's import or
// by hand. What the specification requires is filled in when missing.
static Dictionary _meta_json(const Dictionary &p_meta, const String &p_name, const HashMap<Ref<Texture2D>, int> &p_images) {
	Dictionary json;
	String name = p_meta.get("title", "");
	json["name"] = name.is_empty() ? p_name : name;
	PackedStringArray authors;
	for (const String &author : PackedStringArray(p_meta.get("authors", PackedStringArray()))) {
		if (!author.is_empty()) {
			authors.push_back(author);
		}
	}
	if (authors.is_empty()) {
		WARN_PRINT("VRM export: no authors in the \"vrm_meta\" metadata; writing \"unknown\".");
		authors.push_back("unknown");
	}
	json["authors"] = authors;
	// VRM 1.0 files name the VRM Public License; other terms go beside it.
	json["licenseUrl"] = "https://vrm.dev/licenses/1.0/";

	const char *strings[][2] = { { "version", "version" }, { "contact_information", "contactInformation" },
		{ "copyright_information", "copyrightInformation" }, { "third_party_licenses", "thirdPartyLicenses" } };
	for (const auto &pair : strings) {
		const String value = p_meta.get(pair[0], "");
		if (!value.is_empty()) {
			json[pair[1]] = value;
		}
	}
	const PackedStringArray references = p_meta.get("references", PackedStringArray());
	if (!references.is_empty() && !(references.size() == 1 && references[0].is_empty())) {
		json["references"] = references;
	}
	String other = p_meta.get("other_license_url", "");
	if (other.is_empty()) {
		// VRM 0.x names a Creative Commons licence; 1.0 can only link to it.
		const String license = p_meta.get("license_name", "");
		if (license == "CC0") {
			other = "https://creativecommons.org/publicdomain/zero/1.0/";
		} else if (license.begins_with("CC_")) {
			other = "https://creativecommons.org/licenses/" + license.trim_prefix("CC_").to_lower().replace_char('_', '-') + "/4.0/";
		}
	}
	if (other.is_empty()) {
		other = p_meta.get("other_permission_url", "");
	}
	if (!other.is_empty()) {
		json["otherLicenseUrl"] = other;
	}

	// The choices, with VRM 0.x words turned into 1.0's. Anything unknown gets
	// the specification's default, the most restrictive, which is written out
	// because some readers expect every one of them.
	const auto choose = [&](const char *p_key, const char *p_name, const Vector<String> &p_allowed, const HashMap<String, String> &p_old) {
		String value = p_meta.get(p_key, "");
		if (p_old.has(value)) {
			value = p_old[value];
		}
		json[p_name] = p_allowed.has(value) ? value : p_allowed[0];
	};
	choose("allowed_user_name", "avatarPermission", { "onlyAuthor", "onlySeparatelyLicensedPerson", "everyone" },
			{ { "OnlyAuthor", "onlyAuthor" }, { "ExplicitlyLicensedPerson", "onlySeparatelyLicensedPerson" }, { "Everyone", "everyone" } });
	choose("commercial_usage_type", "commercialUsage", { "personalNonProfit", "personalProfit", "corporation" },
			{ { "Allow", "personalProfit" }, { "Disallow", "personalNonProfit" } });
	choose("credit_notation", "creditNotation", { "required", "unnecessary" }, {});
	choose("modification", "modification", { "prohibited", "allowModification", "allowModificationRedistribution" }, {});

	const char *flags[][2] = { { "violent_usage", "allowExcessivelyViolentUsage" }, { "sexual_usage", "allowExcessivelySexualUsage" },
		{ "political_religious_usage", "allowPoliticalOrReligiousUsage" }, { "antisocial_hate_usage", "allowAntisocialOrHateUsage" },
		{ "allow_redistribution", "allowRedistribution" } };
	for (const auto &pair : flags) {
		const Variant value = p_meta.get(pair[0], Variant());
		json[pair[1]] = value.get_type() == Variant::BOOL ? bool(value) : String(value) == "Allow";
	}
	const Ref<Texture2D> thumbnail = p_meta.get("thumbnail_image", Variant());
	if (const int *image = p_images.getptr(thumbnail)) {
		json["thumbnailImage"] = *image;
	}
	return json;
}

static bool _is_preset(const String &p_name) {
	static const char *presets[] = { "happy", "angry", "sad", "relaxed", "surprised", "aa", "ih", "ou", "ee", "oh",
		"blink", "blinkLeft", "blinkRight", "lookUp", "lookDown", "lookLeft", "lookRight", "neutral" };
	for (const char *preset : presets) {
		if (p_name == preset) {
			return true;
		}
	}
	return false;
}

Error VRMExportExtension::export_post(Ref<GLTFState> p_state) {
	Dictionary json = p_state->get_json();
	Array nodes = json.get("nodes", Array());
	HashSet<String> used;
	used.insert("VRMC_vrm");

	const auto mesh_node = [&](ObjectID p_node) {
		const Ref<GLTFNode> *found = mesh_nodes.getptr(p_node);
		return found ? int(p_state->get_nodes().find(*found)) : -1;
	};
	const auto extend = [&](int p_node, const String &p_name, const Dictionary &p_value) {
		Dictionary node = nodes[p_node];
		Dictionary extensions = node.get("extensions", Dictionary());
		extensions[p_name] = p_value;
		node["extensions"] = extensions;
		used.insert(p_name);
	};

	// Bone nodes get their exact names back; the writer takes the dots out.
	for (const Ref<GLTFSkeleton> &skeleton : p_state->get_skeletons()) {
		if (skeleton->get_godot_skeleton() != data->skeleton) {
			continue;
		}
		for (int i = 0; i < data->skeleton->get_bone_count(); i++) {
			const int node = skeleton->get_godot_bone_node().get(i, -1);
			if (node >= 0) {
				Dictionary entry = nodes[node];
				entry["name"] = data->skeleton->get_bone_name(i);
			}
		}
	}

	// The transparent materials' draw order, lowest first.
	for (const Ref<Material> &original : data->originals) {
		const Ref<ShaderMaterial> material = original;
		if (material.is_null() || !material->get_shader()->get_code().contains("#define ALPHA_BLEND")) {
			continue;
		}
		Vector<int> &priorities = _has_render_mode(material->get_shader()->get_code(), "depth_draw_always") ? data->zwrite_priorities : data->blend_priorities;
		if (!priorities.has(material->get_render_priority())) {
			priorities.push_back(material->get_render_priority());
			priorities.sort();
		}
	}

	// Materials.
	Array materials = json.get("materials", Array());
	const Vector<Ref<Material>> written = p_state->get_materials();
	HashMap<Ref<Material>, int> material_index;
	for (int i = 0; i < written.size() && i < materials.size(); i++) {
		const int stand_in = data->stand_ins.find(written[i]);
		if (stand_in < 0) {
			material_index.insert(written[i], i);
			continue;
		}
		material_index.insert(data->originals[stand_in], i);
		materials[i] = _material(data->originals[stand_in], Dictionary(materials[i]).get("name", ""), used);
	}

	// Humanoid.
	Ref<SkeletonProfileHumanoid> profile;
	profile.instantiate();
	Dictionary bones;
	for (int i = 0; i < profile->get_bone_size(); i++) {
		const String name = profile->get_bone_name(i);
		const int node = name == "Root" ? -1 : _node_of_bone(p_state, name);
		if (node >= 0) {
			Dictionary bone;
			bone["node"] = node;
			bones[_vrm_name(name)] = bone;
		}
	}
	Dictionary humanoid;
	humanoid["humanBones"] = bones;

	// Expressions.
	Dictionary preset;
	Dictionary custom;
	for (const VRMExportExpression &expression : data->expressions) {
		Array morphs;
		for (const VRMExportExpression::Morph &morph : expression.morphs) {
			const int node = mesh_node(morph.node);
			if (node >= 0) {
				Dictionary bind;
				bind["node"] = node;
				bind["index"] = morph.shape;
				bind["weight"] = CLAMP(morph.weight, 0.0f, 1.0f);
				morphs.push_back(bind);
			}
		}
		Array colors;
		HashMap<int, Vector4> transforms;
		for (const VRMExportExpression::Value &value : expression.values) {
			const int *material = material_index.getptr(value.material);
			if (!material) {
				continue;
			}
			const String &parameter = value.parameter;
			const String type = parameter == "_Color" || parameter == "albedo_color" ? "color"
					: parameter == "_EmissionColor" || parameter == "emission"		? "emissionColor"
					: parameter == "_ShadeColor"									? "shadeColor"
					: parameter == "_MatcapColor"									? "matcapColor"
					: parameter == "_RimColor"										? "rimColor"
					: parameter == "_OutlineColor"									? "outlineColor"
																					: "";
			if (!type.is_empty() && value.value.get_type() == Variant::COLOR) {
				Dictionary bind;
				bind["material"] = *material;
				bind["type"] = type;
				bind["targetValue"] = _array(Color(value.value).srgb_to_linear(), true);
				colors.push_back(bind);
				continue;
			}
			if (value.outline) {
				continue;
			}
			if (!transforms.has(*material)) {
				const Ref<ShaderMaterial> shader = value.material;
				const Ref<BaseMaterial3D> standard = value.material;
				Vector4 st(1, 1, 0, 0);
				if (shader.is_valid()) {
					st = _parameter(shader, "_MainTex_ST", st);
				} else if (standard.is_valid()) {
					st = Vector4(standard->get_uv1_scale().x, standard->get_uv1_scale().y, standard->get_uv1_offset().x, standard->get_uv1_offset().y);
				}
				if (parameter != "_MainTex_ST" && parameter != "uv1_offset" && parameter != "uv1_scale") {
					continue;
				}
				transforms.insert(*material, st);
			}
			Vector4 &st = transforms[*material];
			if (parameter == "_MainTex_ST") {
				st = value.value;
			} else if (parameter == "uv1_scale") {
				st.x = Vector3(value.value).x;
				st.y = Vector3(value.value).y;
			} else if (parameter == "uv1_offset") {
				st.z = Vector3(value.value).x;
				st.w = Vector3(value.value).y;
			}
		}
		Array textures_moved;
		for (const KeyValue<int, Vector4> &E : transforms) {
			Dictionary bind;
			bind["material"] = E.key;
			bind["scale"] = Array({ E.value.x, E.value.y });
			bind["offset"] = Array({ E.value.z, E.value.w });
			textures_moved.push_back(bind);
		}

		// Eyes driven by bones need no look expressions; an import makes empty
		// ones, which are not written back.
		if (expression.name.begins_with("look") && morphs.is_empty() && colors.is_empty() && textures_moved.is_empty() && String(data->look_at.get("type", "")) == "bone") {
			continue;
		}

		Dictionary entry;
		entry["isBinary"] = expression.binary;
		entry["overrideBlink"] = expression.override_blink;
		entry["overrideLookAt"] = expression.override_look_at;
		entry["overrideMouth"] = expression.override_mouth;
		if (!morphs.is_empty()) {
			entry["morphTargetBinds"] = morphs;
		}
		if (!colors.is_empty()) {
			entry["materialColorBinds"] = colors;
		}
		if (!textures_moved.is_empty()) {
			entry["textureTransformBinds"] = textures_moved;
		}
		if (_is_preset(expression.name)) {
			preset[expression.name] = entry;
		} else {
			custom[expression.name] = entry;
		}
	}
	Dictionary expressions;
	expressions["preset"] = preset;
	expressions["custom"] = custom;

	Array annotations;
	for (const KeyValue<ObjectID, String> &E : data->first_person) {
		const int node = mesh_node(E.key);
		if (node >= 0) {
			Dictionary annotation;
			annotation["node"] = node;
			annotation["type"] = E.value;
			annotations.push_back(annotation);
		}
	}
	Dictionary first_person;
	first_person["meshAnnotations"] = annotations;

	Dictionary vrm;
	vrm["specVersion"] = "1.0";
	vrm["meta"] = _meta_json(data->meta, p_state->get_scene_name().is_empty() ? String("model") : p_state->get_scene_name(), images);
	vrm["humanoid"] = humanoid;
	vrm["expressions"] = expressions;
	vrm["firstPerson"] = first_person;
	if (!data->look_at.is_empty()) {
		vrm["lookAt"] = data->look_at;
	}

	// Spring bones. Colliders and groups are shared, so each is written once.
	Vector<Ref<VRMSpringCollider>> colliders;
	Vector<Ref<VRMSpringColliderGroup>> groups;
	Array collider_list;
	Array group_list;
	Array spring_list;
	const auto turned = [&](const String &p_bone, const Vector3 &p_point) {
		const Quaternion *turn = data->turned.getptr(p_bone);
		return turn ? turn->inverse().xform(p_point) : p_point;
	};
	const auto collider_index = [&](const Ref<VRMSpringCollider> &p_collider) {
		const int known = colliders.find(p_collider);
		if (known >= 0) {
			return known;
		}
		const String bone = p_collider->get_bone_name();
		const int node = _node_of_bone(p_state, bone);
		if (node < 0) {
			return -1;
		}
		Dictionary values;
		values["offset"] = _array(turned(bone, p_collider->get_offset()));
		values["radius"] = p_collider->get_radius();
		Dictionary shape;
		Dictionary entry;
		entry["node"] = node;
		if (p_collider->get_shape() == VRMSpringCollider::SHAPE_CAPSULE) {
			values["tail"] = _array(turned(bone, p_collider->get_tail()));
			shape["capsule"] = values;
		} else if (p_collider->get_shape() == VRMSpringCollider::SHAPE_SPHERE) {
			shape["sphere"] = values;
		}
		if (p_collider->get_shape() == VRMSpringCollider::SHAPE_PLANE || p_collider->is_inside()) {
			Dictionary extended;
			if (p_collider->get_shape() == VRMSpringCollider::SHAPE_PLANE) {
				Dictionary plane;
				plane["offset"] = values["offset"];
				plane["normal"] = _array(turned(bone, p_collider->get_normal()));
				extended["plane"] = plane;
			} else {
				Dictionary inside = values.duplicate();
				inside["inside"] = true;
				extended[p_collider->get_shape() == VRMSpringCollider::SHAPE_CAPSULE ? "capsule" : "sphere"] = inside;
			}
			// Readers without the extension get a sphere that does nothing.
			Dictionary nothing;
			nothing["offset"] = values["offset"];
			nothing["radius"] = 0.0;
			shape.clear();
			shape["sphere"] = nothing;
			Dictionary extension;
			extension["specVersion"] = "1.0";
			extension["shape"] = extended;
			Dictionary extensions;
			extensions["VRMC_springBone_extended_collider"] = extension;
			entry["extensions"] = extensions;
			used.insert("VRMC_springBone_extended_collider");
		}
		entry["shape"] = shape;
		colliders.push_back(p_collider);
		collider_list.push_back(entry);
		return int(colliders.size()) - 1;
	};

	for (int i = 0; i < data->springs.size(); i++) {
		const Ref<VRMSpring> spring = data->springs[i];
		if (spring.is_null()) {
			continue;
		}
		Array joints;
		const TypedArray<VRMSpringJoint> source = spring->get_joints();
		for (int j = 0; j < source.size(); j++) {
			const Ref<VRMSpringJoint> joint = source[j];
			const int node = joint.is_valid() ? _node_of_bone(p_state, joint->get_bone_name()) : -1;
			if (node < 0) {
				continue;
			}
			Dictionary values;
			values["node"] = node;
			values["hitRadius"] = joint->get_hit_radius();
			values["stiffness"] = joint->get_stiffness();
			values["gravityPower"] = joint->get_gravity_power();
			values["gravityDir"] = _array(joint->get_gravity_direction());
			values["dragForce"] = joint->get_drag();
			if (joint->get_stretch() > 0.0) {
				Dictionary extras;
				extras["paradoxware_stretch"] = joint->get_stretch();
				values["extras"] = extras;
			}
			joints.push_back(values);
		}
		if (joints.size() < 2) {
			continue;
		}
		Dictionary entry;
		entry["name"] = spring->get_name();
		entry["joints"] = joints;
		Array used_groups;
		const TypedArray<VRMSpringColliderGroup> spring_groups = spring->get_collider_groups();
		for (int g = 0; g < spring_groups.size(); g++) {
			const Ref<VRMSpringColliderGroup> group = spring_groups[g];
			if (group.is_null()) {
				continue;
			}
			int index = groups.find(group);
			if (index < 0) {
				Array members;
				const TypedArray<VRMSpringCollider> group_colliders = group->get_colliders();
				for (int c = 0; c < group_colliders.size(); c++) {
					const Ref<VRMSpringCollider> collider = group_colliders[c];
					const int member = collider.is_valid() ? collider_index(collider) : -1;
					if (member >= 0) {
						members.push_back(member);
					}
				}
				if (members.is_empty()) {
					continue; // The specification wants at least one.
				}
				Dictionary group_entry;
				group_entry["name"] = group->get_name();
				group_entry["colliders"] = members;
				index = groups.size();
				groups.push_back(group);
				group_list.push_back(group_entry);
			}
			used_groups.push_back(index);
		}
		if (!used_groups.is_empty()) {
			entry["colliderGroups"] = used_groups;
		}
		const int center = spring->get_center_bone_name().is_empty() ? -1 : _node_of_bone(p_state, spring->get_center_bone_name());
		if (center >= 0) {
			entry["center"] = center;
		}
		spring_list.push_back(entry);
	}

	// Node constraints.
	const char *axis_names[] = { "X", "Y", "Z" };
	for (int i = 0; i < data->constraints.size(); i++) {
		const Ref<VRMConstraint> constraint = data->constraints[i];
		const int node = _node_of_bone(p_state, constraint->get_bone_name());
		const int source = _node_of_bone(p_state, constraint->get_source_bone_name());
		if (node < 0 || source < 0) {
			continue;
		}
		// The bone's axes were turned so that this is one of them.
		const Vector3 axis = data->constraint_axes[i];
		const int main = axis.abs().max_axis_index();
		Dictionary settings;
		settings["source"] = source;
		settings["weight"] = constraint->get_weight();
		Dictionary kind;
		if (constraint->get_type() == VRMConstraint::TYPE_ROLL) {
			settings["rollAxis"] = String(axis_names[main]);
			kind["roll"] = settings;
		} else if (constraint->get_type() == VRMConstraint::TYPE_AIM) {
			settings["aimAxis"] = String(axis[main] < 0 ? "Negative" : "Positive") + axis_names[main];
			kind["aim"] = settings;
		} else {
			kind["rotation"] = settings;
		}
		Dictionary extension;
		extension["specVersion"] = "1.0";
		extension["constraint"] = kind;
		extend(node, "VRMC_node_constraint", extension);
	}

	Dictionary extensions = json.get("extensions", Dictionary());
	extensions["VRMC_vrm"] = vrm;
	if (!spring_list.is_empty()) {
		Dictionary spring_bone;
		spring_bone["specVersion"] = "1.0";
		if (!collider_list.is_empty()) {
			spring_bone["colliders"] = collider_list;
		}
		if (!group_list.is_empty()) {
			spring_bone["colliderGroups"] = group_list;
		}
		spring_bone["springs"] = spring_list;
		extensions["VRMC_springBone"] = spring_bone;
		used.insert("VRMC_springBone");
	}
	json["extensions"] = extensions;
	if (!materials.is_empty()) {
		json["materials"] = materials;
	}

	Array extensions_used = json.get("extensionsUsed", Array());
	for (const String &name : used) {
		if (!extensions_used.has(name)) {
			extensions_used.push_back(name);
		}
	}
	extensions_used.sort();
	json["extensionsUsed"] = extensions_used;
	p_state->set_json(json);
	return OK;
}

// Preparing the copy of the scene.

static void _collect(Node *p_node, Vector<Node *> &r_nodes) {
	r_nodes.push_back(p_node);
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_collect(p_node->get_child(i), r_nodes);
	}
}

static Ref<Material> _stand_in(VRMExportData &p_data, const Ref<Material> &p_material) {
	const Ref<ShaderMaterial> shader = p_material;
	if (shader.is_null() || shader->get_shader().is_null() || !shader->get_shader()->get_code().contains("_ShadeToony")) {
		return p_material;
	}
	const int known = p_data.originals.find(p_material);
	if (known >= 0) {
		return p_data.stand_ins[known];
	}
	Ref<StandardMaterial3D> stand_in;
	stand_in.instantiate();
	stand_in->set_name(p_material->get_name().is_empty() ? "MToon_" + itos(p_data.originals.size()) : p_material->get_name());
	p_data.originals.push_back(p_material);
	p_data.stand_ins.push_back(stand_in);
	return stand_in;
}

// The expressions, read from their animations as VRMExpressions reads them.
static void _read_expressions(VRMExportData &p_data, Node *p_root, AnimationPlayer *p_player, const HashMap<ObjectID, ObjectID> &p_copies) {
	const Node *base = p_player->get_node_or_null(p_player->get_root_node());
	if (!base) {
		return;
	}

	// The material and parameter a track path such as
	// "Body:mesh:surface_0/material:shader_parameter/_Color" means.
	const auto parameter_of = [&](const NodePath &p_path, VRMExportExpression::Value &r_value) {
		MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(base->get_node_or_null(NodePath(p_path.get_names(), false)));
		if (!mesh || mesh->get_mesh().is_null()) {
			return false;
		}
		int surface = -1;
		for (int i = 0; i < p_path.get_subname_count(); i++) {
			const String part = p_path.get_subname(i);
			if (part.begins_with("surface_material_override/")) {
				surface = part.get_slicec('/', 1).to_int();
			} else if (part.begins_with("surface_") && part.contains_char('/')) {
				surface = part.trim_prefix("surface_").get_slicec('/', 0).to_int();
			} else if (part == "next_pass") {
				r_value.outline = true;
			}
		}
		if (surface < 0 || surface >= mesh->get_mesh()->get_surface_count()) {
			return false;
		}
		r_value.material = mesh->get_active_material(surface);
		const String last = p_path.get_subname(p_path.get_subname_count() - 1);
		r_value.parameter = last.trim_prefix("shader_parameter/");
		return r_value.material.is_valid();
	};

	const auto read = [&](const StringName &p_name, VRMExportExpression &r_expression, bool p_resting) {
		const Ref<Animation> animation = p_player->get_animation(p_name);
		for (int i = 0; i < animation->get_track_count(); i++) {
			const Animation::TrackType type = animation->track_get_type(i);
			if (animation->track_get_key_count(i) == 0) {
				continue;
			}
			const NodePath path = animation->track_get_path(i);
			if (type == Animation::TYPE_BLEND_SHAPE) {
				MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(base->get_node_or_null(NodePath(path.get_names(), false)));
				const ObjectID *copy = mesh ? p_copies.getptr(mesh->get_instance_id()) : nullptr;
				const int shape = mesh && path.get_subname_count() ? mesh->find_blend_shape_by_name(path.get_subname(0)) : -1;
				if (copy && shape >= 0 && !p_resting) {
					r_expression.morphs.push_back({ *copy, shape, float(animation->track_get_key_value(i, 0)) });
				}
			} else if (type == Animation::TYPE_VALUE) {
				VRMExportExpression::Value value;
				if (parameter_of(path, value)) {
					value.value = animation->track_get_key_value(i, 0);
					if (p_resting) {
						const Ref<Material> material = value.outline ? value.material->get_next_pass() : value.material;
						if (material.is_valid()) {
							p_data.resting[itos(int64_t(uint64_t(material->get_instance_id()))) + "/" + value.parameter] = value.value;
						}
					} else {
						r_expression.values.push_back(value);
					}
				}
			}
		}
		r_expression.binary = animation->get_meta("vrm_is_binary", false);
		r_expression.override_blink = animation->get_meta("vrm_override_blink", "none");
		r_expression.override_look_at = animation->get_meta("vrm_override_look_at", "none");
		r_expression.override_mouth = animation->get_meta("vrm_override_mouth", "none");
	};

	if (p_player->has_animation("RESET")) {
		VRMExportExpression reset;
		read("RESET", reset, true);
	}

	VRMExpressions *node = memnew(VRMExpressions);
	p_root->add_child(node);
	node->set_animation_player(node->get_path_to(p_player));
	// The same rule as at run time for what counts as an expression.
	LocalVector<StringName> names;
	p_player->get_animation_list(&names);
	for (const StringName &name : names) {
		const String text = name;
		if (text == "RESET" || text.ends_with("Raw")) {
			continue;
		}
		const StringName source = p_player->has_animation(text + "Raw") ? StringName(text + "Raw") : name;
		if (!VRMExpressions::is_expression(p_player->get_animation(source))) {
			continue;
		}
		VRMExportExpression expression;
		expression.name = text;
		read(source, expression, false);
		p_data.expressions.push_back(expression);
	}
	p_root->remove_child(node);
	memdelete(node);
}

// The shortest turn taking p_from to p_to.
static Quaternion _arc(const Vector3 &p_from, const Vector3 &p_to) {
	return Quaternion(p_from.normalized(), p_to.normalized());
}

// VRM readers measure constraints and offsets in the bones' own axes, and
// compare two bones through their parents' axes. So every bone is written with
// no rotation at rest, as VRoid Studio does it, and a constrained bone is then
// turned where its constraint needs that to say the same as before. Only the
// bones' axes change: joints, meshes and skinning stay where they were.
static void _normalize_bones(VRMExportData &p_data, const Vector<Ref<Skin>> &p_skins) {
	Skeleton3D *skeleton = p_data.skeleton;
	const int count = skeleton->get_bone_count();
	// Rest rotations in model space, as they are and as they will be written.
	Vector<Quaternion> before;
	Vector<Quaternion> after;
	for (int i = 0; i < count; i++) {
		before.push_back(skeleton->get_bone_global_rest(i).basis.get_rotation_quaternion());
		after.push_back(Quaternion());
	}

	// Aim and roll name one of the bone's axes, so one has to lie along theirs.
	for (int i = 0; i < p_data.constraints.size(); i++) {
		const Ref<VRMConstraint> constraint = p_data.constraints[i];
		const int bone = skeleton->find_bone(constraint->get_bone_name());
		Vector3 axis = constraint->get_axis().normalized();
		if (bone >= 0 && constraint->get_type() != VRMConstraint::TYPE_ROTATION) {
			const Vector3 wanted = before[bone].xform(axis);
			const int main = wanted.abs().max_axis_index();
			Vector3 named;
			named[main] = wanted[main] < 0 ? -1 : 1;
			after.write[bone] = _arc(named, wanted);
			axis = named;
		}
		p_data.constraint_axes.push_back(axis);
	}
	// A roll is read through the two bones' parents, so those have to differ the
	// way source_frame says. A parent with no constraint of its own can have any
	// axes, and is turned to do that.
	HashSet<int> settled;
	for (int i = 0; i < p_data.constraints.size(); i++) {
		const Ref<VRMConstraint> constraint = p_data.constraints[i];
		settled.insert(skeleton->find_bone(constraint->get_bone_name()));
	}
	for (int i = 0; i < p_data.constraints.size(); i++) {
		const Ref<VRMConstraint> constraint = p_data.constraints[i];
		const int bone = skeleton->find_bone(constraint->get_bone_name());
		const int source = skeleton->find_bone(constraint->get_source_bone_name());
		if (bone < 0 || source < 0 || constraint->get_type() != VRMConstraint::TYPE_ROLL) {
			continue;
		}
		const int parent = skeleton->get_bone_parent(bone);
		const int source_parent = skeleton->get_bone_parent(source);
		const Quaternion of_parent = parent < 0 ? Quaternion() : after[parent];
		const Quaternion of_source_parent = source_parent < 0 ? Quaternion() : after[source_parent];
		const Quaternion wanted = before[bone] * constraint->get_source_frame().normalized() * before[source].inverse();
		const Vector3 along = before[bone].xform(constraint->get_axis().normalized());
		// Differing only about the roll axis changes nothing.
		const auto reads_right = [&](const Quaternion &p_parents) {
			return (p_parents * wanted.inverse()).xform(along).angle_to(along) <= Math::deg_to_rad(1.0);
		};
		if (!reads_right(of_parent * of_source_parent.inverse())) {
			if (source_parent >= 0 && source_parent != parent && !settled.has(source_parent)) {
				after.write[source_parent] = (wanted.inverse() * of_parent).normalized();
			} else if (parent >= 0 && source_parent != parent && !settled.has(parent)) {
				after.write[parent] = (wanted * of_source_parent).normalized();
			} else {
				WARN_PRINT(vformat("VRM export: the roll constraint on %s may behave differently in other programs.", constraint->get_bone_name()));
			}
		}
		settled.insert(parent);
		settled.insert(source_parent);
	}
	// A rotation constraint follows its source, which may be constrained too.
	for (int pass = 0; pass < p_data.constraints.size(); pass++) {
		for (int i = 0; i < p_data.constraints.size(); i++) {
			const Ref<VRMConstraint> constraint = p_data.constraints[i];
			const int bone = skeleton->find_bone(constraint->get_bone_name());
			const int source = skeleton->find_bone(constraint->get_source_bone_name());
			if (bone >= 0 && source >= 0 && constraint->get_type() == VRMConstraint::TYPE_ROTATION) {
				after.write[bone] = (before[bone] * constraint->get_source_frame().normalized() * before[source].inverse() * after[source]).normalized();
			}
		}
	}

	Vector<Quaternion> turns;
	for (int i = 0; i < count; i++) {
		turns.push_back((before[i].inverse() * after[i]).normalized());
		if (!turns[i].is_equal_approx(Quaternion())) {
			p_data.turned.insert(skeleton->get_bone_name(i), turns[i]);
		}
	}
	for (int i = 0; i < count; i++) {
		const int parent = skeleton->get_bone_parent(i);
		const Quaternion above = parent < 0 ? Quaternion() : turns[parent].inverse();
		skeleton->set_bone_rest(i, Transform3D(Basis(above)) * skeleton->get_bone_rest(i) * Transform3D(Basis(turns[i])));
	}
	for (const Ref<Skin> &skin : p_skins) {
		for (int i = 0; i < skin->get_bind_count(); i++) {
			const int bone = skeleton->find_bone(skin->get_bind_name(i));
			if (bone >= 0) {
				skin->set_bind_pose(i, Transform3D(Basis(turns[bone].inverse())) * skin->get_bind_pose(i));
			}
		}
	}
	// Whatever hangs from a bone stays put as well.
	for (int i = 0; i < skeleton->get_child_count(); i++) {
		const BoneAttachment3D *attachment = Object::cast_to<BoneAttachment3D>(skeleton->get_child(i));
		const int bone = attachment ? skeleton->find_bone(attachment->get_bone_name()) : -1;
		if (bone < 0) {
			continue;
		}
		for (int j = 0; j < attachment->get_child_count(); j++) {
			if (Node3D *child = Object::cast_to<Node3D>(attachment->get_child(j))) {
				child->set_transform(Transform3D(Basis(turns[bone].inverse())) * child->get_transform());
			}
		}
	}
}

// VRM 0.x leaves a 7 cm tail after a chain's last bone without saying where;
// 1.0 wants a node there.
static void _add_tails(VRMExportData &p_data) {
	Skeleton3D *skeleton = p_data.skeleton;
	TypedArray<VRMSpring> springs;
	for (int i = 0; i < p_data.springs.size(); i++) {
		Ref<VRMSpring> spring = p_data.springs[i];
		if (spring.is_null()) {
			continue;
		}
		TypedArray<VRMSpringJoint> joints = spring->get_joints().duplicate();
		for (int j = 1; j < joints.size(); j++) {
			const Ref<VRMSpringJoint> tail = joints[j];
			const Ref<VRMSpringJoint> before = joints[j - 1];
			if (tail.is_null() || before.is_null() || !tail->get_bone_name().is_empty()) {
				continue;
			}
			const int bone = skeleton->find_bone(before->get_bone_name());
			if (bone < 0) {
				continue;
			}
			String name = before->get_bone_name() + "_end";
			while (skeleton->find_bone(name) >= 0) {
				name += "_";
			}
			const Transform3D rest = skeleton->get_bone_rest(bone);
			const int end = skeleton->add_bone(name);
			skeleton->set_bone_parent(end, bone);
			skeleton->set_bone_rest(end, Transform3D(Basis(), rest.basis.get_rotation_quaternion().xform_inv(rest.origin).normalized() * 0.07));
			Ref<VRMSpringJoint> named = tail->duplicate();
			named->set_bone_name(name);
			joints[j] = named;
		}
		Ref<VRMSpring> copy = spring->duplicate();
		copy->set_joints(joints);
		springs.push_back(copy);
	}
	p_data.springs = springs;
}

// Importing adds a bone named Root above the hips. Written out, it would come
// back as one more bone beside the new one, so it is taken out again when
// nothing is skinned to it.
static void _drop_root_bone(Skeleton3D *p_skeleton, const Vector<Ref<Skin>> &p_skins) {
	const int root = p_skeleton->find_bone("Root");
	if (root < 0 || p_skeleton->get_bone_parent(root) >= 0 || !p_skeleton->get_bone_rest(root).is_equal_approx(Transform3D())) {
		return;
	}
	for (const Ref<Skin> &skin : p_skins) {
		for (int i = 0; i < skin->get_bind_count(); i++) {
			if (skin->get_bind_name(i) == StringName("Root")) {
				return;
			}
		}
	}
	struct Bone {
		String name;
		int parent;
		Transform3D rest;
	};
	Vector<Bone> bones;
	for (int i = 0; i < p_skeleton->get_bone_count(); i++) {
		const int parent = p_skeleton->get_bone_parent(i);
		if (i != root) {
			bones.push_back({ p_skeleton->get_bone_name(i), parent == root || parent < 0 ? -1 : parent - (parent > root ? 1 : 0), p_skeleton->get_bone_rest(i) });
		}
	}
	p_skeleton->clear_bones();
	for (const Bone &bone : bones) {
		p_skeleton->add_bone(bone.name);
	}
	for (int i = 0; i < bones.size(); i++) {
		p_skeleton->set_bone_parent(i, bones[i].parent);
		p_skeleton->set_bone_rest(i, bones[i].rest);
	}
}

Error VRMExporter::export_scene(Node *p_root, const String &p_path) {
	ERR_FAIL_NULL_V(p_root, ERR_INVALID_PARAMETER);

	Vector<Node *> originals;
	_collect(p_root, originals);
	Skeleton3D *source_skeleton = nullptr;
	AnimationPlayer *player = nullptr;
	VRMExpressions *expressions = nullptr;
	for (Node *node : originals) {
		Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(node);
		if (skeleton && !source_skeleton && skeleton->find_bone("Hips") >= 0) {
			source_skeleton = skeleton;
		}
		if (!player) {
			player = Object::cast_to<AnimationPlayer>(node);
		}
		if (!expressions) {
			expressions = Object::cast_to<VRMExpressions>(node);
		}
	}
	ERR_FAIL_NULL_V_MSG(source_skeleton, ERR_INVALID_DATA, "VRM export: no skeleton with humanoid profile bone names (there is no \"Hips\"). Retarget the model in its import settings first.");
	for (const char *required : { "Hips", "Spine", "Head", "LeftUpperLeg", "LeftLowerLeg", "LeftFoot", "RightUpperLeg", "RightLowerLeg", "RightFoot",
				 "LeftUpperArm", "LeftLowerArm", "LeftHand", "RightUpperArm", "RightLowerArm", "RightHand" }) {
		ERR_FAIL_COND_V_MSG(source_skeleton->find_bone(required) < 0, ERR_INVALID_DATA, vformat("VRM export: the required bone \"%s\" is missing.", required));
	}
	if (expressions && expressions->get_node_or_null(expressions->get_animation_player())) {
		player = Object::cast_to<AnimationPlayer>(expressions->get_node_or_null(expressions->get_animation_player()));
	}

	Node *copy = p_root->duplicate(Node::DUPLICATE_GROUPS);
	ERR_FAIL_NULL_V(copy, ERR_CANT_CREATE);
	Vector<Node *> copies;
	_collect(copy, copies);
	HashMap<ObjectID, ObjectID> copy_of;
	for (Node *original : originals) {
		Node *found = original == p_root ? copy : copy->get_node_or_null(p_root->get_path_to(original));
		if (found) {
			copy_of.insert(original->get_instance_id(), found->get_instance_id());
		}
	}
	// The glTF writer leaves out nodes that have no owner.
	for (Node *node : copies) {
		if (node != copy) {
			node->set_owner(copy);
		}
	}
	if (Node3D *spatial = Object::cast_to<Node3D>(copy)) {
		spatial->set_transform(Transform3D());
	}

	VRMExportData data;
	data.skeleton = Object::cast_to<Skeleton3D>(ObjectDB::get_instance(copy_of[source_skeleton->get_instance_id()]));
	// The model may be an instance inside the scene, with its own metadata.
	for (Node *node = source_skeleton; node; node = node == p_root ? nullptr : node->get_parent()) {
		if (node->has_meta("vrm_meta")) {
			data.meta = node->get_meta("vrm_meta");
			break;
		}
	}
	if (player) {
		_read_expressions(data, p_root, player, copy_of);
	}

	for (Node *node : originals) {
		if (VRMSpringBones3D *springs = Object::cast_to<VRMSpringBones3D>(node)) {
			data.springs.append_array(springs->get_springs());
		} else if (VRMConstraints3D *constraints = Object::cast_to<VRMConstraints3D>(node)) {
			data.constraints.append_array(constraints->get_constraints());
		}
	}

	// Meshes: VRM's notes on them, stand-ins for their materials, at rest.
	Vector<Ref<Skin>> skins;
	HashMap<Ref<Skin>, Ref<Skin>> skin_copies;
	Vector<Node *> drop;
	for (Node *node : copies) {
		if (Object::cast_to<AnimationPlayer>(node) || node->is_class("AnimationTree") || Object::cast_to<SkeletonModifier3D>(node) ||
				Object::cast_to<VRMExpressions>(node) || (node->get_name() == StringName("LookOffset"))) {
			drop.push_back(node);
			continue;
		}
		MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(node);
		if (!mesh || mesh->get_mesh().is_null()) {
			continue;
		}
		const String flag = mesh->get_meta("vrm_first_person_flag", "");
		if (flag == "head_removed") {
			drop.push_back(node);
			continue;
		}
		if (!flag.is_empty()) {
			data.first_person.insert(mesh->get_instance_id(), flag);
		}
		for (int i = 0; i < mesh->get_blend_shape_count(); i++) {
			mesh->set_blend_shape_value(i, 0.0);
		}
		for (int i = 0; i < mesh->get_mesh()->get_surface_count(); i++) {
			const Ref<Material> material = mesh->get_active_material(i);
			const Ref<Material> stand_in = _stand_in(data, material);
			if (stand_in != material) {
				mesh->set_surface_override_material(i, stand_in);
			}
		}
		const Ref<Skin> skin = mesh->get_skin();
		if (skin.is_valid()) {
			if (!skin_copies.has(skin)) {
				const Ref<Skin> own = skin->duplicate();
				// Bind by name, as the bone numbers may change.
				for (int i = 0; i < own->get_bind_count(); i++) {
					if (own->get_bind_name(i) == StringName() && own->get_bind_bone(i) >= 0) {
						own->set_bind_name(i, data.skeleton->get_bone_name(own->get_bind_bone(i)));
					}
				}
				skin_copies.insert(skin, own);
				skins.push_back(own);
			}
			mesh->set_skin(skin_copies[skin]);
		}
	}
	for (Node *node : originals) {
		const VRMLookAt3D *look_at = Object::cast_to<VRMLookAt3D>(node);
		if (!look_at) {
			continue;
		}
		const auto range = [&](VRMLookAt3D::Range p_range) {
			Dictionary map;
			map["inputMaxValue"] = look_at->get_range(p_range).x;
			map["outputScale"] = look_at->get_range(p_range).y;
			return map;
		};
		data.look_at["type"] = look_at->get_type() == VRMLookAt3D::TYPE_BONE ? "bone" : "expression";
		data.look_offset = look_at->get_offset_from_head();
		data.look_at["rangeMapHorizontalInner"] = range(VRMLookAt3D::RANGE_HORIZONTAL_INNER);
		data.look_at["rangeMapHorizontalOuter"] = range(VRMLookAt3D::RANGE_HORIZONTAL_OUTER);
		data.look_at["rangeMapVerticalDown"] = range(VRMLookAt3D::RANGE_VERTICAL_DOWN);
		data.look_at["rangeMapVerticalUp"] = range(VRMLookAt3D::RANGE_VERTICAL_UP);
		break;
	}

	// Removing children first would take them with their parents.
	for (int i = drop.size() - 1; i >= 0; i--) {
		Node *node = drop[i];
		node->get_parent()->remove_child(node);
		memdelete(node);
	}
	// An attachment that only held the eye position goes too.
	for (int i = data.skeleton->get_child_count() - 1; i >= 0; i--) {
		BoneAttachment3D *attachment = Object::cast_to<BoneAttachment3D>(data.skeleton->get_child(i));
		if (attachment && attachment->get_child_count() == 0) {
			data.skeleton->remove_child(attachment);
			memdelete(attachment);
		}
	}

	_normalize_bones(data, skins);
	if (!data.look_at.is_empty()) {
		// The eye position is given in the head bone's axes.
		const Quaternion *turn = data.turned.getptr("Head");
		data.look_at["offsetFromHeadBone"] = _array(turn ? turn->inverse().xform(data.look_offset) : data.look_offset);
	}
	_add_tails(data);
	_drop_root_bone(data.skeleton, skins);
	data.skeleton->reset_bone_poses();

	Ref<VRMExportExtension> extension;
	extension.instantiate();
	extension->data = &data;
	Ref<GLTFDocument> document;
	document.instantiate();
	Ref<GLTFState> state;
	state.instantiate();
	GLTFDocument::register_gltf_document_extension(extension, true);
	Error err = document->append_from_scene(copy, state, EditorSceneFormatImporter::IMPORT_USE_NAMED_SKIN_BINDS);
	PackedByteArray bytes;
	if (err == OK) {
		bytes = document->generate_buffer(state);
	}
	GLTFDocument::unregister_gltf_document_extension(extension);
	memdelete(copy);
	ERR_FAIL_COND_V(err != OK, err);
	ERR_FAIL_COND_V_MSG(bytes.is_empty(), ERR_CANT_CREATE, "VRM export: the glTF writer produced nothing.");

	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	ERR_FAIL_COND_V_MSG(file.is_null(), err, vformat("VRM export: cannot write \"%s\".", p_path));
	file->store_buffer(bytes);
	return OK;
}

void VRMExporter::_bind_methods() {
	ClassDB::bind_method(D_METHOD("export_scene", "root", "path"), &VRMExporter::export_scene);
}

VRMExportPlugin::VRMExportPlugin() {
	dialog = memnew(EditorFileDialog);
	dialog->set_title(TTRC("Export Scene as a VRM 1.0 Model"));
	dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	dialog->set_access(EditorFileDialog::ACCESS_FILESYSTEM);
	dialog->add_filter("*.vrm");
	dialog->connect("file_selected", callable_mp(this, &VRMExportPlugin::_export));
	EditorNode::get_singleton()->get_gui_base()->add_child(dialog);

	PopupMenu *menu = get_export_as_menu();
	const int index = menu->get_item_count();
	menu->add_item(TTRC("VRM 1.0 Model..."));
	menu->set_item_metadata(index, callable_mp(this, &VRMExportPlugin::_ask));
}

void VRMExportPlugin::_ask() {
	const Node *root = EditorNode::get_singleton()->get_edited_scene();
	if (!root) {
		EditorNode::get_singleton()->show_warning(TTR("This operation can't be done without a scene."));
		return;
	}
	String name = root->get_scene_file_path().get_file().get_basename();
	if (name.is_empty()) {
		name = root->get_name();
	}
	dialog->set_current_file(name + ".vrm");
	dialog->popup_file_dialog();
}

void VRMExportPlugin::_export(const String &p_path) {
	Ref<VRMExporter> exporter;
	exporter.instantiate();
	if (exporter->export_scene(EditorNode::get_singleton()->get_edited_scene(), p_path) != OK) {
		EditorNode::get_singleton()->show_warning(TTR("The VRM export failed. The Output panel says why."));
	}
}

void vrm_register_export_classes() {
	GDREGISTER_CLASS(VRMExporter);
	// VRMExportPlugin stays unregistered, like the editor's own plugins: the C#
	// glue step would create one, and there is no editor window then.
	// Not exposed, so the glTF writer uses this instance rather than a copy.
	GDREGISTER_INTERNAL_CLASS(VRMExportExtension);
}
