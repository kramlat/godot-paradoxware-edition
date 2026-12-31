#include "paint_noise.h"

#include "paint_noise_shader.gen.h"

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "modules/noise/fastnoise_lite.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/resources/gradient_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"

static String _number(double p_value) {
	return vformat("%.9f", p_value);
}

static String _flag(bool p_value) {
	return p_value ? "true" : "false";
}

// The template with the settings of this noise written into it.
static String _shader_code(const Ref<NoiseTexture2D> &p_texture, const Ref<FastNoiseLite> &p_noise) {
	const int width = p_texture->get_width();
	const int height = p_texture->get_height();
	const bool deep = p_texture->is_in_3d_space();

	// Godot stretches the values it samples to black and white; the same two
	// ends are found here. A seamless picture samples a larger area.
	double low = -1.0;
	double high = 1.0;
	if (p_texture->is_normalized()) {
		int across = width;
		int down = height;
		if (p_texture->get_seamless()) {
			across += MAX(1, int(width * p_texture->get_seamless_blend_skirt()));
			down += MAX(1, int(height * p_texture->get_seamless_blend_skirt()));
		}
		low = Math::INF;
		high = -Math::INF;
		for (int y = 0; y < down; y++) {
			for (int x = 0; x < across; x++) {
				const double value = deep ? p_noise->get_noise_3d(x, y, 0) : p_noise->get_noise_2d(x, y);
				low = MIN(low, value);
				high = MAX(high, value);
			}
		}
	}

	// Godot's three warp fractals are numbered 0, 4 and 5 by the library.
	static const int warp_fractals[] = { 0, 4, 5 };
	const Vector3 offset = p_noise->get_offset();
	const struct {
		const char *name;
		String value;
	} settings[] = {
		{ "width", itos(width) },
		{ "height", itos(height) },
		{ "noise_type", itos(p_noise->get_noise_type()) },
		{ "seed", itos(p_noise->get_seed()) },
		{ "frequency", _number(p_noise->get_frequency()) },
		{ "offset_x", _number(offset.x) },
		{ "offset_y", _number(offset.y) },
		{ "offset_z", _number(offset.z) },
		{ "in_3d_space", _flag(deep) },
		{ "fractal_type", itos(p_noise->get_fractal_type()) },
		{ "fractal_octaves", itos(p_noise->get_fractal_octaves()) },
		{ "fractal_lacunarity", _number(p_noise->get_fractal_lacunarity()) },
		{ "fractal_gain", _number(p_noise->get_fractal_gain()) },
		{ "fractal_weighted_strength", _number(p_noise->get_fractal_weighted_strength()) },
		{ "fractal_ping_pong_strength", _number(p_noise->get_fractal_ping_pong_strength()) },
		{ "cellular_distance_function", itos(p_noise->get_cellular_distance_function()) },
		{ "cellular_return_type", itos(p_noise->get_cellular_return_type()) },
		{ "cellular_jitter", _number(p_noise->get_cellular_jitter()) },
		{ "domain_warp", _flag(p_noise->is_domain_warp_enabled()) },
		{ "domain_warp_type", itos(p_noise->get_domain_warp_type()) },
		{ "domain_warp_amplitude", _number(p_noise->get_domain_warp_amplitude()) },
		{ "domain_warp_frequency", _number(p_noise->get_domain_warp_frequency()) },
		{ "domain_warp_fractal_type", itos(warp_fractals[CLAMP((int)p_noise->get_domain_warp_fractal_type(), 0, 2)]) },
		{ "domain_warp_fractal_octaves", itos(p_noise->get_domain_warp_fractal_octaves()) },
		{ "domain_warp_fractal_lacunarity", _number(p_noise->get_domain_warp_fractal_lacunarity()) },
		{ "domain_warp_fractal_gain", _number(p_noise->get_domain_warp_fractal_gain()) },
		{ "value_low", _number(low) },
		{ "value_high", _number(high) },
		{ "invert", _flag(p_texture->get_invert()) },
		{ "seamless", _flag(p_texture->get_seamless()) },
		{ "seamless_blend_skirt", _number(p_texture->get_seamless_blend_skirt()) },
		{ "as_normal_map", _flag(p_texture->is_normal_map()) },
		{ "bump_strength", _number(p_texture->get_bump_strength()) },
	};

	String code = String::utf8((const char *)paint_noise_shader_template);
	for (const auto &setting : settings) {
		code = code.replace(vformat("@%s@", setting.name), setting.value);
	}
	return code;
}

static Error _write_text(const String &p_path, const String &p_text) {
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return err == OK ? ERR_FILE_CANT_WRITE : err;
	}
	file->store_string(p_text);
	return file->get_error() == OK ? OK : ERR_FILE_CANT_WRITE;
}

Error paint_noise_to_shader(const Ref<NoiseTexture2D> &p_texture, const String &p_path, String &r_message) {
	ERR_FAIL_COND_V(p_texture.is_null(), ERR_INVALID_PARAMETER);
	const Ref<FastNoiseLite> noise = p_texture->get_noise();
	if (noise.is_null()) {
		r_message = "Only a texture with a FastNoiseLite can become a shader.";
		return ERR_UNAVAILABLE;
	}

	const String material_path = p_path.get_basename() + "_material.tres";
	if (FileAccess::exists(material_path) && ResourceLoader::get_resource_type(material_path) != "ShaderMaterial") {
		r_message = vformat("%s is something else than a shader material, so nothing was written.", material_path);
		return ERR_ALREADY_EXISTS;
	}

	// The library is shared by the shaders in a folder, and is left alone if it
	// is already there.
	const String library_path = p_path.get_base_dir().path_join("fastnoiselite.gdshaderinc");
	Error err = OK;
	if (!FileAccess::exists(library_path)) {
		err = _write_text(library_path, String::utf8((const char *)paint_fnl_shader_include));
	}
	if (err == OK) {
		err = _write_text(p_path, _shader_code(p_texture, noise));
	}
	if (err != OK) {
		r_message = vformat("Could not write %s.", p_path);
		return err;
	}
	EditorFileSystem::get_singleton()->update_file(library_path);
	EditorFileSystem::get_singleton()->update_file(p_path);

	// Reread a shader that was open already.
	const Ref<Shader> shader = ResourceLoader::load(p_path, "Shader", ResourceFormatLoader::CACHE_MODE_REPLACE);
	Ref<ShaderMaterial> material;
	if (FileAccess::exists(material_path)) {
		material = ResourceLoader::load(material_path);
	}
	if (material.is_null()) {
		material.instantiate();
	}
	material->set_shader(shader);
	const Ref<Gradient> ramp = p_texture->get_color_ramp();
	if (ramp.is_valid()) {
		Ref<GradientTexture1D> colours;
		colours.instantiate();
		colours->set_gradient(ramp->duplicate());
		material->set_shader_parameter("use_ramp", true);
		material->set_shader_parameter("ramp", colours);
	} else {
		material->set_shader_parameter("use_ramp", false);
		material->set_shader_parameter("ramp", Variant());
	}
	err = ResourceSaver::save(material, material_path);
	if (err != OK) {
		r_message = vformat("Could not write %s.", material_path);
		return err;
	}
	r_message = vformat("Wrote %s and %s. Put the material on a ColorRect or a sprite of %d x %d.", p_path.get_file(), material_path.get_file(), p_texture->get_width(), p_texture->get_height());
	return OK;
}

// ---- the inspector buttons ----

void PaintNoiseInspector::_to_picture(const Ref<NoiseTexture2D> &p_texture) {
	const Ref<Image> image = p_texture->get_image();
	if (image.is_null() || image->is_empty()) {
		EditorNode::get_singleton()->show_warning("This texture has no picture yet. It needs a noise, and a moment to be worked out.");
		return;
	}
	const String path = p_texture->get_path();
	picture_callback.call(image, path.is_resource_file() ? path.get_file().get_basename() : String("Noise"));
}

void PaintNoiseInspector::_to_shader(const Ref<NoiseTexture2D> &p_texture) {
	shader_callback.call(p_texture);
}

void PaintNoiseInspector::set_callbacks(const Callable &p_picture, const Callable &p_shader) {
	picture_callback = p_picture;
	shader_callback = p_shader;
}

bool PaintNoiseInspector::can_handle(Object *p_object) {
	return Object::cast_to<NoiseTexture2D>(p_object) != nullptr;
}

void PaintNoiseInspector::parse_begin(Object *p_object) {
	const Ref<NoiseTexture2D> texture(Object::cast_to<NoiseTexture2D>(p_object));
	HBoxContainer *box = memnew(HBoxContainer);
	box->set_alignment(BoxContainer::ALIGNMENT_CENTER);

	Button *picture = memnew(Button);
	picture->set_text("To Picture");
	picture->set_tooltip_text("Open the generated pixels in Paint, as a new picture.");
	picture->connect(SceneStringName(pressed), callable_mp(this, &PaintNoiseInspector::_to_picture).bind(texture));
	box->add_child(picture);

	Button *shader = memnew(Button);
	shader->set_text("To Shader");
	shader->set_tooltip_text("Write a shader that works out this noise on the GPU.");
	shader->connect(SceneStringName(pressed), callable_mp(this, &PaintNoiseInspector::_to_shader).bind(texture));
	box->add_child(shader);

	add_custom_control(box);
}
