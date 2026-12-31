#include "mtoon_shader.h"

#include "mtoon_shader.gen.h"

Ref<Shader> MToon::get_shader(Blend p_blend, bool p_double_sided, bool p_outline, HashMap<String, Ref<Shader>> &p_cache) {
	const bool zwrite = p_blend == BLEND_TRANSPARENT_ZWRITE;
	const bool transparent = p_blend == BLEND_TRANSPARENT || zwrite;

	String name = p_outline ? "mtoon_outline" : "mtoon";
	if (p_blend == BLEND_CUTOUT) {
		name += "_cutout";
	} else if (transparent) {
		name += zwrite ? "_trans_zwrite" : "_trans";
	}
	// The outline pass always culls front faces.
	if (p_double_sided && !p_outline) {
		name += "_cull_off";
	}

	const Ref<Shader> *cached = p_cache.getptr(name);
	if (cached) {
		return *cached;
	}

	String code = "shader_type spatial;\n";
	if (zwrite) {
		code += "render_mode depth_draw_always;\n";
	}
	if (p_outline) {
		code += "render_mode cull_front;\n#define IS_OUTLINE\n";
	} else if (p_double_sided) {
		code += "render_mode cull_disabled;\n";
	}
	if (p_blend == BLEND_CUTOUT) {
		code += "#define ALPHA_CUTOUT\n";
	} else if (transparent) {
		code += "#define ALPHA_BLEND\n";
	}
	code += "// " + name + ": MToon Shader, Copyright (c) 2018 Masataka SUMI and\n";
	code += "// 2020-2022 V-Sekai contributors, MIT License.\n";
	code += String::utf8((const char *)mtoon_common_shader);

	Ref<Shader> shader;
	shader.instantiate();
	shader->set_name(name);
	shader->set_code(code);
	shader->set_meta("mtoon_variant", name);
	p_cache.insert(name, shader);
	return shader;
}

Ref<ShaderMaterial> MToon::create(Blend p_blend, bool p_double_sided, bool p_outline, HashMap<String, Ref<Shader>> &p_cache) {
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(get_shader(p_blend, p_double_sided, false, p_cache));
	if (p_outline) {
		Ref<ShaderMaterial> outline;
		outline.instantiate();
		outline->set_shader(get_shader(p_blend, p_double_sided, true, p_cache));
		material->set_next_pass(outline);
	}
	return material;
}

Ref<Resource> MToon::create_default() {
	HashMap<String, Ref<Shader>> cache;
	Ref<ShaderMaterial> material = create(BLEND_OPAQUE, false, false, cache);
	MToon::set(material, "_Color", Color(1, 1, 1));
	// The shaded side: the same surface, darker and a little cooler.
	MToon::set(material, "_ShadeColor", Color(0.62, 0.58, 0.68));
	MToon::set(material, "_ShadeToony", 0.9);
	MToon::set(material, "_ShadeShift", 0.0);
	return material;
}

void MToon::set(const Ref<ShaderMaterial> &p_material, const StringName &p_name, const Variant &p_value) {
	p_material->set_shader_parameter(p_name, p_value);
	Ref<ShaderMaterial> outline = p_material->get_next_pass();
	if (outline.is_valid()) {
		outline->set_shader_parameter(p_name, p_value);
	}
}

bool MToonConversionPlugin::handles(const Ref<Resource> &p_resource) const {
	return Object::cast_to<BaseMaterial3D>(p_resource.ptr()) != nullptr;
}

Ref<Resource> MToonConversionPlugin::convert(const Ref<Resource> &p_resource) const {
	Ref<BaseMaterial3D> source = p_resource;
	ERR_FAIL_COND_V(source.is_null(), Ref<Resource>());

	MToon::Blend blend = MToon::BLEND_OPAQUE;
	if (source->get_transparency() == BaseMaterial3D::TRANSPARENCY_ALPHA_SCISSOR) {
		blend = MToon::BLEND_CUTOUT;
	} else if (source->get_transparency() != BaseMaterial3D::TRANSPARENCY_DISABLED) {
		blend = source->get_depth_draw_mode() == BaseMaterial3D::DEPTH_DRAW_ALWAYS ? MToon::BLEND_TRANSPARENT_ZWRITE : MToon::BLEND_TRANSPARENT;
	}
	const bool double_sided = source->get_cull_mode() == BaseMaterial3D::CULL_DISABLED;

	HashMap<String, Ref<Shader>> cache;
	// No outline to begin with: it is a next pass, added in the inspector when
	// wanted, and does not suit everything (flat-shaded cubes split at edges).
	Ref<ShaderMaterial> material = MToon::create(blend, double_sided, false, cache);
	material->set_name(source->get_name());
	material->set_render_priority(source->get_render_priority());

	const Color albedo = source->get_albedo();
	const Ref<Texture2D> texture = source->get_texture(BaseMaterial3D::TEXTURE_ALBEDO);
	MToon::set(material, "_Color", albedo);
	// The shaded side: the same surface, darker and a little cooler.
	MToon::set(material, "_ShadeColor", Color(0.62, 0.58, 0.68));
	if (texture.is_valid()) {
		MToon::set(material, "_MainTex", texture);
		MToon::set(material, "_ShadeTexture", texture);
	}
	const Vector3 scale = source->get_uv1_scale();
	const Vector3 offset = source->get_uv1_offset();
	MToon::set(material, "_MainTex_ST", Vector4(scale.x, scale.y, offset.x, offset.y));
	MToon::set(material, "_ShadeToony", 0.9);
	MToon::set(material, "_ShadeShift", 0.0);
	if (source->get_feature(BaseMaterial3D::FEATURE_NORMAL_MAPPING)) {
		MToon::set(material, "_BumpMap", source->get_texture(BaseMaterial3D::TEXTURE_NORMAL));
		MToon::set(material, "_BumpScale", source->get_normal_scale());
	}
	if (source->get_feature(BaseMaterial3D::FEATURE_EMISSION)) {
		MToon::set(material, "_EmissionColor", source->get_emission());
		MToon::set(material, "_EmissionMap", source->get_texture(BaseMaterial3D::TEXTURE_EMISSION));
		MToon::set(material, "_EmissionMultiplier", source->get_emission_energy_multiplier());
	}
	if (blend == MToon::BLEND_CUTOUT) {
		MToon::set(material, "_AlphaCutoutEnable", 1.0);
		MToon::set(material, "_Cutoff", source->get_alpha_scissor_threshold());
	}
	return material;
}
