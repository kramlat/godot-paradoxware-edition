#pragma once

// Block and item models in the JSON format of Minecraft: Java Edition, as made
// by Blockbench and found in resource packs, turned into ordinary meshes. One
// block is one unit, centred on the origin like a BoxMesh, and north is -Z.
//
// The textures are copied into the mesh, so it keeps working on its own in an
// exported game.

#include "core/object/ref_counted.h"
#include "scene/resources/mesh.h"

class MinecraftModel : public RefCounted {
	GDCLASS(MinecraftModel, RefCounted);

protected:
	static void _bind_methods();

public:
	// Replaces the surfaces of p_mesh with the model at p_path. Faces that ask
	// to be tinted (grass, leaves) are coloured with p_tint. On failure the
	// mesh is left as it was and r_error says why.
	static Error build(const Ref<ArrayMesh> &p_mesh, const String &p_path, const Color &p_tint, String &r_error);
	// For scripts, such as a game loading the models of its mods.
	static Ref<ArrayMesh> load_mesh(const String &p_path, const Color &p_tint = Color(1, 1, 1));
};
