#include "vrm_scene_importer.h"

#include "core/config/project_settings.h"
#include "modules/gltf/structures/gltf_node.h"
#include "modules/gltf/structures/gltf_skeleton.h"
#include "scene/resources/skeleton_profile.h"

int VRMImport::bone_of(int p_node) const {
	const Vector<Ref<GLTFNode>> nodes = state->get_nodes();
	if (p_node < 0 || p_node >= nodes.size() || nodes[p_node]->get_skeleton() < 0) {
		return -1;
	}
	return skeleton->find_bone(nodes[p_node]->get_name());
}

ImporterMeshInstance3D *VRMImport::mesh_instance_of_node(int p_node) const {
	if (p_node < 0 || p_node >= state->get_nodes().size()) {
		return nullptr;
	}
	return Object::cast_to<ImporterMeshInstance3D>(state->get_scene_node(p_node));
}

ImporterMeshInstance3D *VRMImport::mesh_instance_of_mesh(int p_mesh) const {
	const Vector<Ref<GLTFNode>> nodes = state->get_nodes();
	for (int i = nodes.size() - 1; p_mesh >= 0 && i >= 0; i--) {
		if (nodes[i]->get_mesh() == p_mesh) {
			return mesh_instance_of_node(i);
		}
	}
	return nullptr;
}

// The glTF skeleton builder makes bones of the nodes in a skin, so the nodes VRM
// refers to are gathered into one, whether or not a mesh is skinned to them.

static void _gather(const Array &p_nodes, int p_node, bool p_with_meshes, HashSet<int> &r_joints) {
	if (p_node < 0 || p_node >= p_nodes.size()) {
		return;
	}
	const Dictionary node = p_nodes[p_node];
	if (!p_with_meshes && int(node.get("mesh", -1)) != -1) {
		return;
	}
	r_joints.insert(p_node);
	const Array children = node.get("children", Array());
	for (int i = 0; i < children.size(); i++) {
		const int child = children[i];
		if (!r_joints.has(child)) {
			_gather(p_nodes, child, p_with_meshes, r_joints);
		}
	}
}

static void _add_skin(Dictionary &r_json, const HashSet<int> &p_joints) {
	if (p_joints.is_empty()) {
		return;
	}
	Vector<int> sorted;
	for (const int joint : p_joints) {
		sorted.push_back(joint);
	}
	sorted.sort();
	Array joints;
	for (const int joint : sorted) {
		joints.push_back(joint);
	}
	Dictionary skin;
	skin["joints"] = joints;
	Array skins = r_json.get("skins", Array());
	skins.push_back(skin);
	r_json["skins"] = skins;
}

// The node indices of the humanoid bones, by VRM bone name.
static HashMap<String, int> _human_bones(const Dictionary &p_vrm) {
	HashMap<String, int> bones;
	const Dictionary humanoid = p_vrm.get("humanoid", Dictionary());
	const Variant list = humanoid.get("humanBones", Variant());
	if (list.get_type() == Variant::ARRAY) { // VRM 0.x
		const Array entries = list;
		for (int i = 0; i < entries.size(); i++) {
			const Dictionary entry = entries[i];
			if (int(entry.get("node", -1)) >= 0) {
				bones[entry.get("bone", "")] = entry["node"];
			}
		}
	} else if (list.get_type() == Variant::DICTIONARY) { // VRM 1.0
		const Dictionary entries = list;
		for (const KeyValue<Variant, Variant> &E : entries) {
			const int node = Dictionary(E.value).get("node", -1);
			if (node >= 0) {
				bones[E.key] = node;
			}
		}
	}
	return bones;
}

Vector<String> VRMDocumentExtension::get_supported_extensions() {
	return { "VRM", "VRMC_vrm", "VRMC_springBone", "VRMC_springBone_extended_collider",
		"VRMC_node_constraint", "VRMC_materials_mtoon", "VRMC_materials_hdr_emissiveMultiplier" };
}

Error VRMDocumentExtension::import_preflight(Ref<GLTFState> p_state, const Vector<String> &p_extensions) {
	const bool version_1 = p_extensions.has("VRMC_vrm");
	if (!version_1 && !p_extensions.has("VRM")) {
		return ERR_SKIP;
	}
	Dictionary json = p_state->get_json();
	const Dictionary extensions = json.get("extensions", Dictionary());
	const Dictionary vrm = extensions.get(version_1 ? "VRMC_vrm" : "VRM", Dictionary());
	const HashMap<String, int> human = _human_bones(vrm);
	ERR_FAIL_COND_V_MSG(human.is_empty(), ERR_INVALID_DATA, "VRM: the file has no humanoid bones.");
	const Array nodes = json.get("nodes", Array());

	HashSet<int> body;
	for (const KeyValue<String, int> &E : human) {
		_gather(nodes, E.value, false, body);
	}

	HashSet<int> others;
	if (version_1) {
		const Dictionary springs = extensions.get("VRMC_springBone", Dictionary());
		const Array spring_list = springs.get("springs", Array());
		for (int i = 0; i < spring_list.size(); i++) {
			const Array joints = Dictionary(spring_list[i]).get("joints", Array());
			for (int j = 0; j < joints.size(); j++) {
				_gather(nodes, Dictionary(joints[j]).get("node", -1), true, others);
			}
		}
		const Array colliders = springs.get("colliders", Array());
		for (int i = 0; i < colliders.size(); i++) {
			const int node = Dictionary(colliders[i]).get("node", -1);
			if (node >= 0) {
				others.insert(node);
			}
		}
		for (int i = 0; i < nodes.size(); i++) {
			const Dictionary node_extensions = Dictionary(nodes[i]).get("extensions", Dictionary());
			const Dictionary constraint = Dictionary(node_extensions.get("VRMC_node_constraint", Dictionary())).get("constraint", Dictionary());
			for (const KeyValue<Variant, Variant> &E : constraint) {
				const int source = Dictionary(E.value).get("source", -1);
				if (source >= 0) {
					others.insert(i);
					others.insert(source);
				}
			}
		}
	} else {
		const Dictionary secondary = vrm.get("secondaryAnimation", Dictionary());
		const Array bone_groups = secondary.get("boneGroups", Array());
		for (int i = 0; i < bone_groups.size(); i++) {
			const Array bones = Dictionary(bone_groups[i]).get("bones", Array());
			for (int j = 0; j < bones.size(); j++) {
				_gather(nodes, bones[j], true, others);
			}
		}
		const Array collider_groups = secondary.get("colliderGroups", Array());
		for (int i = 0; i < collider_groups.size(); i++) {
			const int node = Dictionary(collider_groups[i]).get("node", -1);
			if (node >= 0) {
				others.insert(node);
			}
		}
		const int first_person = Dictionary(vrm.get("firstPerson", Dictionary())).get("firstPersonBone", -1);
		if (first_person >= 0) {
			others.insert(first_person);
		}
	}
	_add_skin(json, body);
	_add_skin(json, others);

	// VRM 0.x exporters name blend shapes on the first primitive; the glTF
	// parser looks on the mesh.
	const Array meshes = json.get("meshes", Array());
	for (int i = 0; i < meshes.size(); i++) {
		Dictionary mesh = meshes[i];
		Dictionary extras = mesh.get("extras", Dictionary());
		const Array primitives = mesh.get("primitives", Array());
		if (extras.has("targetNames") || primitives.is_empty()) {
			continue;
		}
		const Dictionary first = Dictionary(primitives[0]).get("extras", Dictionary());
		if (first.has("targetNames")) {
			extras["targetNames"] = first["targetNames"];
			mesh["extras"] = extras;
		}
	}

	// Names the import is going to use itself.
	for (int i = 0; i < nodes.size(); i++) {
		Dictionary node = nodes[i];
		if (node.has("extensions") && Dictionary(node["extensions"]).is_empty()) {
			node.erase("extensions");
		}
		const String name = node.get("name", "");
		if (name == "Root" || name == "AnimationPlayer" || name == "SpringBones" || name == "VRMExpressions" || name == "VRMLookAt" || name == "NodeConstraints") {
			node["name"] = name + "_";
		}
	}
	return OK;
}

Error VRMDocumentExtension::import_post_parse(Ref<GLTFState> p_state) {
	for (const Ref<GLTFNode> &node : p_state->get_nodes()) {
		if (node->get_additional_data("GODOT_rest_transform").get_type() == Variant::NIL) {
			node->set_additional_data("GODOT_rest_transform", node->get_xform());
		}
	}
	return OK;
}

// The model's title, authors and licence, kept on the scene's root.
static Dictionary _meta(const VRMImport &p_import) {
	const Dictionary source = p_import.vrm.get("meta", Dictionary());
	Dictionary meta;
	int thumbnail = -1;
	if (p_import.is_vrm_0) {
		meta["spec_version"] = "0.0";
		meta["exporter_version"] = p_import.vrm.get("exporterVersion", "");
		meta["title"] = source.get("title", "");
		meta["version"] = source.get("version", "");
		meta["authors"] = PackedStringArray({ String(source.get("author", "")) });
		meta["contact_information"] = source.get("contactInformation", "");
		meta["references"] = PackedStringArray({ String(source.get("reference", "")) });
		meta["allowed_user_name"] = source.get("allowedUserName", "");
		// The specification's own spelling.
		meta["violent_usage"] = source.get("violentUssageName", "");
		meta["sexual_usage"] = source.get("sexualUssageName", "");
		meta["commercial_usage_type"] = source.get("commercialUssageName", "");
		meta["other_permission_url"] = source.get("otherPermissionUrl", "");
		meta["license_name"] = source.get("licenseName", "");
		meta["other_license_url"] = source.get("otherLicenseUrl", "");
		const Vector<Ref<GLTFTexture>> textures = p_import.state->get_textures();
		const int texture = source.get("texture", -1);
		if (texture >= 0 && texture < textures.size()) {
			thumbnail = textures[texture]->get_src_image();
		}
	} else {
		meta["spec_version"] = p_import.vrm.get("specVersion", "1.0");
		meta["title"] = source.get("name", "");
		const char *keys[][2] = {
			{ "version", "version" }, { "authors", "authors" }, { "contact_information", "contactInformation" },
			{ "references", "references" }, { "allowed_user_name", "avatarPermission" },
			{ "violent_usage", "allowExcessivelyViolentUsage" }, { "sexual_usage", "allowExcessivelySexualUsage" },
			{ "commercial_usage_type", "commercialUsage" }, { "political_religious_usage", "allowPoliticalOrReligiousUsage" },
			{ "antisocial_hate_usage", "allowAntisocialOrHateUsage" }, { "credit_notation", "creditNotation" },
			{ "allow_redistribution", "allowRedistribution" }, { "modification", "modification" },
			{ "license_name", "licenseName" }, { "license_url", "licenseUrl" },
			{ "third_party_licenses", "thirdPartyLicenses" }, { "other_license_url", "otherLicenseUrl" },
			{ "copyright_information", "copyrightInformation" }
		};
		for (const auto &pair : keys) {
			if (source.has(pair[1])) {
				meta[pair[0]] = source[pair[1]];
			}
		}
		thumbnail = source.get("thumbnailImage", -1);
	}
	const Vector<Ref<Texture2D>> images = p_import.state->get_images();
	if (thumbnail >= 0 && thumbnail < images.size()) {
		meta["thumbnail_image"] = images[thumbnail];
	}
	return meta;
}

Error VRMDocumentExtension::import_post(Ref<GLTFState> p_state, Node *p_node) {
	VRMImport import;
	import.state = p_state;
	import.root = Object::cast_to<Node3D>(p_node);
	import.json = p_state->get_json();
	const Dictionary extensions = import.json.get("extensions", Dictionary());
	import.is_vrm_0 = !extensions.has("VRMC_vrm");
	if (import.is_vrm_0 && !extensions.has("VRM")) {
		return OK; // A plain glTF file under another name.
	}
	import.vrm = extensions[import.is_vrm_0 ? "VRM" : "VRMC_vrm"];
	import.head_hiding = head_hiding;
	import.first_person_layers = first_person_layers;
	import.third_person_layers = third_person_layers;
	import.human_bones = _human_bones(import.vrm);

	failed = true;
	ERR_FAIL_NULL_V(import.root, ERR_INVALID_DATA);
	const Vector<Ref<GLTFNode>> nodes = p_state->get_nodes();
	ERR_FAIL_COND_V_MSG(!import.human_bones.has("hips"), ERR_INVALID_DATA, "VRM: the humanoid has no hips.");
	const int hips = import.human_bones["hips"];
	ERR_FAIL_INDEX_V(hips, nodes.size(), ERR_INVALID_DATA);
	const Vector<Ref<GLTFSkeleton>> skeletons = p_state->get_skeletons();
	ERR_FAIL_INDEX_V(nodes[hips]->get_skeleton(), skeletons.size(), ERR_INVALID_DATA);
	import.skeleton = skeletons[nodes[hips]->get_skeleton()]->get_godot_skeleton();
	ERR_FAIL_NULL_V(import.skeleton, ERR_INVALID_DATA);

	import.bone_map.instantiate();
	Ref<SkeletonProfileHumanoid> profile;
	profile.instantiate();
	import.bone_map->set_profile(profile);
	for (const KeyValue<String, int> &E : import.human_bones) {
		if (E.value >= nodes.size()) {
			continue;
		}
		String name = E.key;
		// VRM 0.x calls the thumb's first two joints proximal and intermediate.
		if (import.is_vrm_0 && name.ends_with("ThumbProximal")) {
			name = name.replace("Proximal", "Metacarpal");
		} else if (import.is_vrm_0 && name.ends_with("ThumbIntermediate")) {
			name = name.replace("Intermediate", "Proximal");
		}
		name = name.left(1).to_upper() + name.substr(1);
		if (profile->find_bone(name) >= 0) {
			import.bone_map->set_skeleton_bone_name(name, nodes[E.value]->get_name());
		}
	}

	if (import.is_vrm_0) {
		vrm_rotate_180(import.root);
	}
	vrm_retarget(import);
	vrm_convert_materials(import);
	vrm_setup_first_person(import);
	vrm_create_animations(import);
	vrm_setup_look_at(import);
	if (!import.is_vrm_0) {
		vrm_setup_constraints(import);
	}
	vrm_setup_spring_bones(import);

	import.root->set_meta("vrm_meta", _meta(import));
	import.root->set_meta("vrm_bone_map", import.bone_map);
	failed = false;
	return OK;
}

// A project that has the godot-vrm add-on enabled keeps importing with it.
static bool _addon_enabled() {
	// Absent from a project that has no add-ons enabled.
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (!settings->has_setting("editor_plugins/enabled")) {
		return false;
	}
	const PackedStringArray plugins = GLOBAL_GET("editor_plugins/enabled");
	return plugins.has("res://addons/vrm/plugin.cfg");
}

void EditorSceneFormatImporterVRM::get_extensions(List<String> *r_extensions) const {
	if (!_addon_enabled()) {
		r_extensions->push_back("vrm");
	}
}

void EditorSceneFormatImporterVRM::get_import_options(const String &p_path, List<ResourceImporter::ImportOption> *r_options) {
	if (!p_path.is_empty() && p_path.get_extension().to_lower() != "vrm") {
		return;
	}
	r_options->push_back(ResourceImporterScene::ImportOption(PropertyInfo(Variant::INT, "vrm/head_hiding_method", PROPERTY_HINT_ENUM, "ThirdPersonOnly,FirstPersonOnly,FirstWithShadow,Layers,LayersWithShadow,IgnoreHeadHiding"), VRM_HIDE_THIRD_PERSON_ONLY));
	r_options->push_back(ResourceImporterScene::ImportOption(PropertyInfo(Variant::INT, "vrm/only_if_head_hiding_uses_layers/first_person_layers", PROPERTY_HINT_LAYERS_3D_RENDER), 2));
	r_options->push_back(ResourceImporterScene::ImportOption(PropertyInfo(Variant::INT, "vrm/only_if_head_hiding_uses_layers/third_person_layers", PROPERTY_HINT_LAYERS_3D_RENDER), 4));
}

Node *EditorSceneFormatImporterVRM::import_scene(const String &p_path, uint32_t p_flags, const HashMap<StringName, Variant> &p_options, List<String> *r_missing_deps, Error *r_err) {
	Ref<VRMDocumentExtension> extension;
	extension.instantiate();
	const auto option = [&](const char *p_name, int p_default) {
		return p_options.has(p_name) ? int(p_options[p_name]) : p_default;
	};
	extension->head_hiding = option("vrm/head_hiding_method", VRM_HIDE_THIRD_PERSON_ONLY);
	extension->first_person_layers = option("vrm/only_if_head_hiding_uses_layers/first_person_layers", 2);
	extension->third_person_layers = option("vrm/only_if_head_hiding_uses_layers/third_person_layers", 4);

	Ref<GLTFDocument> document;
	document.instantiate();
	Ref<GLTFState> state;
	state.instantiate();
	// Extracted textures would be imported a second time, under glTF's rules.
	state->set_handle_binary_image_mode(GLTFState::HANDLE_BINARY_IMAGE_MODE_EMBED_AS_UNCOMPRESSED);

	GLTFDocument::register_gltf_document_extension(extension, true);
	Error err = document->append_from_file(p_path, state, p_flags | EditorSceneFormatImporter::IMPORT_USE_NAMED_SKIN_BINDS);
	Node *scene = err == OK ? document->generate_scene(state) : nullptr;
	GLTFDocument::unregister_gltf_document_extension(extension);

	if (scene && extension->failed) {
		memdelete(scene);
		scene = nullptr;
		err = ERR_INVALID_DATA;
	}
	if (r_err) {
		*r_err = scene ? OK : (err == OK ? ERR_CANT_CREATE : err);
	}
	return scene;
}
