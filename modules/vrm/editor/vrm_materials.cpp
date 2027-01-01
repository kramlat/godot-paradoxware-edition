#include "vrm_import.h"

#include "modules/gltf/structures/gltf_mesh.h"
#include "modules/gltf/structures/gltf_texture.h"

static Ref<Texture2D> _texture(const VRMImport &p_import, int p_index) {
	const Vector<Ref<GLTFTexture>> textures = p_import.state->get_textures();
	const Vector<Ref<Texture2D>> images = p_import.state->get_images();
	if (p_index < 0 || p_index >= textures.size()) {
		return Ref<Texture2D>();
	}
	const int image = textures[p_index]->get_src_image();
	return image < 0 || image >= images.size() ? Ref<Texture2D>() : images[image];
}

static Color _color(const Array &p_values, const Color &p_default = Color()) {
	if (p_values.size() < 3) {
		return p_default;
	}
	return Color(p_values[0], p_values[1], p_values[2], p_values.size() > 3 ? float(p_values[3]) : 1.0f);
}

// VRM 0.x: Unity material properties, listed beside the glTF materials.
static Ref<Material> _convert_0(VRMImport &p_import, const Ref<Material> &p_source, const Dictionary &p_props) {
	const String shader = p_props.get("shader", "");
	if (shader == "VRM_USE_GLTFSHADER") {
		return p_source;
	}
	const Dictionary textures = p_props.get("textureProperties", Dictionary());
	const Dictionary vectors = p_props.get("vectorProperties", Dictionary());
	const Dictionary floats = p_props.get("floatProperties", Dictionary());

	const auto texture_of = [&](const String &p_name) {
		return textures.has(p_name) ? _texture(p_import, textures[p_name]) : Ref<Texture2D>();
	};
	// Offset and scale of the main texture: x, y, z, w.
	const Array st = vectors.get("_MainTex", Array());
	const Vector2 offset = st.size() == 4 ? Vector2(st[0], st[1]) : Vector2();
	const Vector2 scale = st.size() == 4 ? Vector2(st[2], st[3]) : Vector2(1, 1);

	if (shader.begins_with("VRM/Unlit")) {
		Ref<BaseMaterial3D> unlit = p_source;
		if (unlit.is_null()) {
			return p_source;
		}
		const Ref<Texture2D> main = texture_of("_MainTex");
		if (main.is_valid()) {
			unlit->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, main);
			unlit->set_uv1_offset(Vector3(offset.x, offset.y, 0));
			unlit->set_uv1_scale(Vector3(scale.x, scale.y, 1));
		}
		unlit->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
		if (shader == "VRM/UnlitTransparent" || shader == "VRM/UnlitTransparentZWrite") {
			unlit->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
			if (shader == "VRM/UnlitTransparentZWrite") {
				unlit->set_depth_draw_mode(BaseMaterial3D::DEPTH_DRAW_ALWAYS);
			}
		} else if (shader == "VRM/UnlitCutout") {
			unlit->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA_SCISSOR);
			unlit->set_alpha_scissor_threshold(floats.get("_Cutoff", 0.5));
		}
		return unlit;
	}

	if (shader != "VRM/MToon") {
		WARN_PRINT(vformat("VRM: material '%s' uses the unsupported shader '%s' and stays as glTF describes it.", p_source->get_name(), shader));
		return p_source;
	}

	const int outline_mode = int(floats.get("_OutlineWidthMode", 0));
	const int blend = CLAMP(int(floats.get("_BlendMode", 0)), 0, 3);
	const int cull = int(floats.get("_CullMode", 2));
	const Ref<ShaderMaterial> material = MToon::create(MToon::Blend(blend), cull == 0, outline_mode != 0, p_import.shaders);
	material->set_name(p_source->get_name());
	const Ref<ShaderMaterial> outline = material->get_next_pass();
	if (outline.is_valid()) {
		outline->set_name(p_source->get_name() + "_Outline");
	}

	MToon::set(material, "_MainTex_ST", Vector4(scale.x, scale.y, offset.x, offset.y));

	for (const char *name : { "_MainTex", "_ShadeTexture", "_BumpMap", "_RimTexture", "_SphereAdd", "_EmissionMap", "_OutlineWidthTexture", "_UvAnimMaskTexture" }) {
		const Ref<Texture2D> texture = texture_of(name);
		if (texture.is_null()) {
			continue;
		}
		MToon::set(material, name, texture);
		if (String(name) == "_SphereAdd") {
			MToon::set(material, "_MatcapColor", Color(1, 1, 1, 1));
		}
	}

	for (const KeyValue<Variant, Variant> &E : floats) {
		MToon::set(material, StringName(E.key), E.value);
	}

	for (const char *name : { "_Color", "_ShadeColor", "_RimColor", "_EmissionColor", "_OutlineColor" }) {
		if (!vectors.has(name)) {
			continue;
		}
		Color color = _color(vectors[name]);
		if (String(name) == "_RimColor") { // HDR in MToon.
			color = color.linear_to_srgb();
		} else if (String(name) == "_EmissionColor") {
			const float strongest = MAX(color.r, MAX(color.g, color.b));
			if (strongest > 1.0) {
				color = Color(color.r / strongest, color.g / strongest, color.b / strongest, color.a / strongest);
			}
			color = color.linear_to_srgb();
			MToon::set(material, "_EmissionMultiplier", MAX(strongest, 1.0f));
		}
		MToon::set(material, name, color);
	}

	if (blend == MToon::BLEND_CUTOUT) {
		MToon::set(material, "_AlphaCutoutEnable", 1.0);
	}
	return material;
}

// VRM 1.0: the VRMC_materials_mtoon extension on a glTF material.
static Ref<Material> _convert_1(VRMImport &p_import, const Ref<Material> &p_source, const Dictionary &p_gltf) {
	const Dictionary extensions = p_gltf.get("extensions", Dictionary());
	const Dictionary mtoon = extensions.get("VRMC_materials_mtoon", Dictionary());
	if (!mtoon.has("specVersion")) {
		return p_source;
	}

	const String alpha_mode = p_gltf.get("alphaMode", "OPAQUE");
	const bool zwrite = mtoon.get("transparentWithZWrite", false);
	MToon::Blend blend = MToon::BLEND_OPAQUE;
	if (alpha_mode == "MASK") {
		blend = MToon::BLEND_CUTOUT;
	} else if (alpha_mode == "BLEND") {
		blend = zwrite ? MToon::BLEND_TRANSPARENT_ZWRITE : MToon::BLEND_TRANSPARENT;
	}
	const String outline_mode = mtoon.get("outlineWidthMode", "none");

	const Ref<ShaderMaterial> material = MToon::create(blend, p_gltf.get("doubleSided", false), outline_mode != "none", p_import.shaders);
	material->set_name(p_source->get_name());
	const Ref<ShaderMaterial> outline = material->get_next_pass();
	if (outline.is_valid()) {
		outline->set_name(p_source->get_name() + "(Outline)");
	}

	const Dictionary pbr = p_gltf.get("pbrMetallicRoughness", Dictionary());
	const Dictionary base = pbr.get("baseColorTexture", Dictionary());
	const Dictionary normal = p_gltf.get("normalTexture", Dictionary());
	const Dictionary shift = mtoon.get("shadingShiftTexture", Dictionary());

	const auto assign = [&](const char *p_name, const Dictionary &p_info) {
		if (p_info.has("index")) {
			MToon::set(material, p_name, _texture(p_import, p_info["index"]));
		}
	};
	assign("_MainTex", base);
	assign("_ShadeTexture", mtoon.get("shadeMultiplyTexture", Dictionary()));
	assign("_ShadingGradeTexture", shift);
	assign("_BumpMap", normal);
	assign("_EmissionMap", p_gltf.get("emissiveTexture", Dictionary()));
	assign("_RimTexture", mtoon.get("rimMultiplyTexture", Dictionary()));
	assign("_SphereAdd", mtoon.get("matcapTexture", Dictionary()));
	assign("_UvAnimMaskTexture", mtoon.get("uvAnimationMaskTexture", Dictionary()));
	assign("_OutlineWidthTexture", mtoon.get("outlineWidthMultiplyTexture", Dictionary()));

	float emission_strength = 1.0;
	const Dictionary khr = extensions.get("KHR_materials_emissive_strength", Dictionary());
	const Dictionary hdr = extensions.get("VRMC_materials_hdr_emissiveMultiplier", Dictionary());
	if (khr.has("emissiveStrength")) {
		emission_strength = khr["emissiveStrength"];
	} else if (hdr.has("emissiveMultiplier")) {
		emission_strength = hdr["emissiveMultiplier"];
	}
	MToon::set(material, "_EmissionMultiplier", emission_strength);

	// The file's factors are linear; the shader's colour parameters are sRGB.
	const auto color = [&](const Dictionary &p_from, const char *p_key, const Array &p_default) {
		return _color(p_from.get(p_key, p_default)).linear_to_srgb();
	};
	MToon::set(material, "_Color", color(pbr, "baseColorFactor", { 1, 1, 1, 1 }));
	MToon::set(material, "_ShadeColor", color(mtoon, "shadeColorFactor", { 0, 0, 0 }));
	MToon::set(material, "_RimColor", color(mtoon, "parametricRimColorFactor", { 0, 0, 0 }));
	MToon::set(material, "_MatcapColor", color(mtoon, "matcapFactor", { 1, 1, 1 }));
	MToon::set(material, "_OutlineColor", color(mtoon, "outlineColorFactor", { 0, 0, 0 }));
	MToon::set(material, "_EmissionColor", color(p_gltf, "emissiveFactor", { 0, 0, 0 }));

	const Dictionary extensions_of_base = base.get("extensions", Dictionary());
	const Dictionary transform = extensions_of_base.get("KHR_texture_transform", Dictionary());
	const Array offset = transform.get("offset", Array({ 0.0, 0.0 }));
	const Array scale = transform.get("scale", Array({ 1.0, 1.0 }));
	MToon::set(material, "_MainTex_ST", Vector4(scale[0], scale[1], offset[0], offset[1]));

	// The shader takes a world-space outline in centimetres.
	float width = mtoon.get("outlineWidthFactor", 0.0);
	float width_mode = 0;
	if (outline_mode == "worldCoordinates") {
		width_mode = 1;
		width *= 100.0;
	} else if (outline_mode == "screenCoordinates") {
		width_mode = 2;
	}
	MToon::set(material, "_OutlineWidthMode", width_mode);
	MToon::set(material, "_OutlineWidth", width);

	MToon::set(material, "_AlphaCutoutEnable", alpha_mode == "MASK" ? 1.0 : 0.0);
	MToon::set(material, "_BumpScale", normal.get("scale", 1.0));
	MToon::set(material, "_Cutoff", p_gltf.get("alphaCutoff", 0.5));
	MToon::set(material, "_ShadeToony", mtoon.get("shadingToonyFactor", 0.9));
	MToon::set(material, "_ShadeShift", mtoon.get("shadingShiftFactor", 0.0));
	MToon::set(material, "_ShadingGradeRate", shift.get("scale", 1.0));
	MToon::set(material, "_ReceiveShadowRate", 1.0);
	MToon::set(material, "_LightColorAttenuation", 0.0);
	MToon::set(material, "_IndirectLightIntensity", 1.0 - double(mtoon.get("giEqualizationFactor", 0.9)));
	MToon::set(material, "_OutlineScaledMaxDistance", 99.0);
	MToon::set(material, "_RimLightingMix", mtoon.get("rimLightingMixFactor", 0.0));
	MToon::set(material, "_RimFresnelPower", mtoon.get("parametricRimFresnelPowerFactor", 1.0));
	MToon::set(material, "_RimLift", mtoon.get("parametricRimLiftFactor", 0.0));
	MToon::set(material, "_OutlineColorMode", 1.0);
	MToon::set(material, "_OutlineLightingMix", mtoon.get("outlineLightingMixFactor", 1.0));
	MToon::set(material, "_UvAnimScrollX", mtoon.get("uvAnimationScrollXSpeedFactor", 0.0));
	MToon::set(material, "_UvAnimScrollY", mtoon.get("uvAnimationScrollYSpeedFactor", 0.0));
	MToon::set(material, "_UvAnimRotation", mtoon.get("uvAnimationRotationSpeedFactor", 0.0));

	int priority = 0;
	if (alpha_mode == "BLEND") {
		priority = mtoon.get("renderQueueOffsetNumber", 0);
		if (zwrite) {
			// 0 to 9, and drawn before those without depth writing (-9 to 0).
			priority -= 19;
		}
	}
	material->set_render_priority(priority);
	if (outline.is_valid()) {
		outline->set_render_priority(priority);
	}
	return material;
}

void vrm_convert_materials(VRMImport &p_import) {
	Vector<Ref<Material>> materials = p_import.state->get_materials();
	const Array gltf_materials = p_import.json.get("materials", Array());
	const Array vrm_0 = p_import.is_vrm_0 ? Array(p_import.vrm.get("materialProperties", Array())) : Array();

	// VRM 0.x render queues become Godot priorities in the same order.
	Vector<int> later = { 0 };
	Vector<int> earlier = { 0 };
	for (int i = 0; i < vrm_0.size(); i++) {
		const int delta = int(Dictionary(vrm_0[i]).get("renderQueue", 3000)) - 3000;
		if (delta > 0 && !later.has(delta)) {
			later.push_back(delta);
		} else if (delta < 0 && !earlier.has(-delta)) {
			earlier.push_back(-delta);
		}
	}
	later.sort();
	earlier.sort();

	HashMap<Ref<Material>, Ref<Material>> replaced;
	for (int i = 0; i < materials.size() && i < gltf_materials.size(); i++) {
		const Ref<Material> source = materials[i];
		if (source.is_null() || Object::cast_to<ShaderMaterial>(source.ptr())) {
			continue; // An external material the user chose to keep.
		}
		const Dictionary gltf = gltf_materials[i];
		Ref<Material> material;
		if (p_import.is_vrm_0) {
			// The specification requires KHR_materials_unlit support.
			const Dictionary extensions = gltf.get("extensions", Dictionary());
			Ref<BaseMaterial3D> base = source;
			if (extensions.has("KHR_materials_unlit") && base.is_valid()) {
				base->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
			}
			if (i >= vrm_0.size()) {
				continue;
			}
			const Dictionary props = vrm_0[i];
			material = _convert_0(p_import, source, props);

			const int delta = int(props.get("renderQueue", 3000)) - 3000;
			const int priority = delta >= 0 ? MIN(later.find(delta), 100) : -MIN(earlier.find(-delta), 100);
			Ref<BaseMaterial3D> standard = material;
			const int blend = int(Dictionary(props.get("floatProperties", Dictionary())).get("_BlendMode", 0));
			if (standard.is_valid() ? standard->get_transparency() != BaseMaterial3D::TRANSPARENCY_DISABLED : blend >= MToon::BLEND_TRANSPARENT) {
				material->set_render_priority(priority);
			}
		} else {
			material = _convert_1(p_import, source, gltf);
		}
		replaced.insert(source, material);
		materials.write[i] = material;
	}
	p_import.state->set_materials(materials);

	for (const Ref<GLTFMesh> &gltf_mesh : p_import.state->get_meshes()) {
		const Ref<ImporterMesh> mesh = gltf_mesh->get_mesh();
		if (mesh.is_null()) {
			continue;
		}
		mesh->set_blend_shape_mode(Mesh::BLEND_SHAPE_MODE_NORMALIZED);
		for (int i = 0; i < mesh->get_surface_count(); i++) {
			const Ref<Material> *material = replaced.getptr(mesh->get_surface_material(i));
			if (material) {
				mesh->set_surface_material(i, *material);
			}
		}
	}
}
