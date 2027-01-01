#pragma once

// What the parts of the VRM importer share. The import follows V-Sekai's
// godot-vrm (MIT, see ../LICENSE.godot-vrm), so that scenes come out the same;
// where it departs from the VRM specification, this follows the specification.

#include "mtoon_shader.h"

#include "modules/gltf/gltf_document.h"
#include "scene/3d/importer_mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/resources/bone_map.h"

enum VRMHeadHiding {
	VRM_HIDE_THIRD_PERSON_ONLY,
	VRM_HIDE_FIRST_PERSON_ONLY,
	VRM_HIDE_FIRST_PERSON_ONLY_WITH_SHADOW,
	VRM_HIDE_BOTH_LAYERS,
	VRM_HIDE_BOTH_LAYERS_WITH_SHADOW,
	VRM_HIDE_NOTHING,
};

struct VRMImport {
	Ref<GLTFState> state;
	Node3D *root = nullptr;
	Skeleton3D *skeleton = nullptr;
	Dictionary json;
	Dictionary vrm; // The VRM or VRMC_vrm extension.
	bool is_vrm_0 = false;

	// VRM humanoid bone name to glTF node index.
	HashMap<String, int> human_bones;
	Ref<BoneMap> bone_map;
	// For each bone, the rotation from its axes in the file to its axes after
	// retargeting: vectors the file gives in bone space are turned by this.
	Vector<Basis> pose_diffs;
	Vector3 scale = Vector3(1, 1, 1);
	// Each bone's local rest rotation as the file had it.
	Vector<Basis> file_rests;
	// From the head bone to between the eyes.
	Vector3 look_offset;

	HashMap<String, Ref<Shader>> shaders;
	// Meshes without a head, made for the first person view.
	HashMap<Node *, Node *> head_hidden;

	int head_hiding = VRM_HIDE_THIRD_PERSON_ONLY;
	int first_person_layers = 2;
	int third_person_layers = 4;

	// The bone a glTF node became, or -1.
	int bone_of(int p_node) const;
	ImporterMeshInstance3D *mesh_instance_of_node(int p_node) const;
	ImporterMeshInstance3D *mesh_instance_of_mesh(int p_mesh) const;
};

// Humanoid retargeting (vrm_retarget.cpp).
void vrm_rotate_180(Node3D *p_root);
void vrm_retarget(VRMImport &p_import);

// Materials (vrm_materials.cpp).
void vrm_convert_materials(VRMImport &p_import);

// Expressions and look-at, as animations (vrm_expressions.cpp).
void vrm_create_animations(VRMImport &p_import);
void vrm_setup_look_at(VRMImport &p_import);

// Head, first person view, spring bones and node constraints (vrm_rig.cpp).
void vrm_setup_first_person(VRMImport &p_import);
void vrm_setup_constraints(VRMImport &p_import);
void vrm_setup_spring_bones(VRMImport &p_import);
