#pragma once

// MToon toon shading as ordinary ShaderMaterials with the shader code in them.
// MToon Shader is by Masataka SUMI and V-Sekai (MIT): see ../mtoon/LICENSE.

#include "editor/plugins/editor_resource_conversion_plugin.h"
#include "scene/resources/material.h"
#include "scene/resources/texture.h"

class MToon {
public:
	enum Blend {
		BLEND_OPAQUE,
		BLEND_CUTOUT,
		BLEND_TRANSPARENT,
		BLEND_TRANSPARENT_ZWRITE,
	};

	// Shaders are shared through p_cache, so that one import or conversion
	// holds each variant once.
	static Ref<Shader> get_shader(Blend p_blend, bool p_double_sided, bool p_outline, HashMap<String, Ref<Shader>> &p_cache);

	// A material, with an outline pass when p_outline is true.
	static Ref<ShaderMaterial> create(Blend p_blend, bool p_double_sided, bool p_outline, HashMap<String, Ref<Shader>> &p_cache);

	// A white, opaque material to start from: "New MToon Material".
	static Ref<Resource> create_default();

	// Sets a parameter on the material and on its outline pass.
	static void set(const Ref<ShaderMaterial> &p_material, const StringName &p_name, const Variant &p_value);
};

// "Convert to MToon Material" in the menu of any StandardMaterial3D or ORMMaterial3D slot.
class MToonConversionPlugin : public EditorResourceConversionPlugin {
	GDCLASS(MToonConversionPlugin, EditorResourceConversionPlugin);

public:
	virtual String converts_to() const override { return "MToon Material"; }
	virtual bool handles(const Ref<Resource> &p_resource) const override;
	virtual Ref<Resource> convert(const Ref<Resource> &p_resource) const override;
};
