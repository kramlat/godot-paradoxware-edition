#include "minecraft_model.h"

#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/templates/hash_set.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"

// The plain parent shapes that many models build on, written here so that those
// models load without any file from the game itself. A real file with the same
// name beside the model is used instead of these.
static const char *_builtin_parent(const String &p_name) {
	if (p_name == "block/cube") {
		return R"({"elements":[{"from":[0,0,0],"to":[16,16,16],"faces":{
			"down":{"texture":"#down"},"up":{"texture":"#up"},
			"north":{"texture":"#north"},"south":{"texture":"#south"},
			"west":{"texture":"#west"},"east":{"texture":"#east"}}}]})";
	}
	if (p_name == "block/cube_all") {
		return R"({"parent":"block/cube","textures":{"particle":"#all",
			"down":"#all","up":"#all","north":"#all","south":"#all","west":"#all","east":"#all"}})";
	}
	if (p_name == "block/cube_column") {
		return R"({"parent":"block/cube","textures":{"particle":"#side",
			"down":"#end","up":"#end","north":"#side","south":"#side","west":"#side","east":"#side"}})";
	}
	if (p_name == "block/cube_bottom_top") {
		return R"({"parent":"block/cube","textures":{"particle":"#side",
			"down":"#bottom","up":"#top","north":"#side","south":"#side","west":"#side","east":"#side"}})";
	}
	if (p_name == "block/cube_top") {
		return R"({"parent":"block/cube","textures":{"particle":"#side",
			"down":"#side","up":"#top","north":"#side","south":"#side","west":"#side","east":"#side"}})";
	}
	if (p_name == "block/orientable") {
		return R"({"parent":"block/cube","textures":{"particle":"#front",
			"down":"#top","up":"#top","north":"#front","south":"#side","west":"#side","east":"#side"}})";
	}
	if (p_name == "block/cross") {
		return R"({"textures":{"particle":"#cross"},"elements":[
			{"from":[0.8,0,8],"to":[15.2,16,8],"rotation":{"origin":[8,8,8],"axis":"y","angle":45,"rescale":true},
				"faces":{"north":{"uv":[0,0,16,16],"texture":"#cross"},"south":{"uv":[0,0,16,16],"texture":"#cross"}}},
			{"from":[8,0,0.8],"to":[8,16,15.2],"rotation":{"origin":[8,8,8],"axis":"y","angle":45,"rescale":true},
				"faces":{"west":{"uv":[0,0,16,16],"texture":"#cross"},"east":{"uv":[0,0,16,16],"texture":"#cross"}}}]})";
	}
	if (p_name == "item/generated" || p_name == "item/handheld") {
		return R"({"parent":"builtin/generated"})";
	}
	return nullptr;
}

// Where "namespace:path" lives, starting from the model that names it: in a
// resource pack's assets/<namespace>/<kind>/ folder, or simply beside the model.
static String _resolve(const String &p_reference, const String &p_model, const String &p_kind, const String &p_extension) {
	const int colon = p_reference.find_char(':');
	const String space = colon < 0 ? String("minecraft") : p_reference.substr(0, colon);
	const String path = p_reference.substr(colon + 1) + "." + p_extension;
	const String folder = p_model.get_base_dir();

	// The folder that holds "models", if the model is laid out as in a pack.
	String pack;
	for (String at = folder; !at.is_empty() && at.get_base_dir() != at; at = at.get_base_dir()) {
		if (at.get_file() == "models") {
			pack = at.get_base_dir();
			break;
		}
	}

	Vector<String> candidates;
	if (!pack.is_empty()) {
		candidates.push_back(pack.get_base_dir().path_join(space).path_join(p_kind).path_join(path));
		if (colon < 0) {
			candidates.push_back(pack.path_join(p_kind).path_join(path));
		}
	}
	candidates.push_back(folder.path_join(path));
	candidates.push_back(folder.path_join(path.get_file()));
	candidates.push_back(folder.path_join(p_kind).path_join(path.get_file()));
	for (const String &candidate : candidates) {
		// An imported picture in an exported game is only there as a resource.
		if (FileAccess::exists(candidate) || (p_kind == "textures" && ResourceLoader::exists(candidate))) {
			return candidate;
		}
	}
	return String();
}

static Dictionary _parse(const String &p_text, const String &p_what, String &r_error) {
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(p_text) != OK) {
		r_error = vformat("%s, line %d: %s", p_what, json->get_error_line(), json->get_error_message());
		return Dictionary();
	}
	if (json->get_data().get_type() != Variant::DICTIONARY) {
		r_error = vformat("%s is not a model.", p_what);
		return Dictionary();
	}
	return json->get_data();
}

// A model with everything its parents give it filled in.
struct MinecraftModelData {
	Dictionary textures;
	HashSet<String> translucent;
	Dictionary display;
	Array elements;
	bool has_elements = false;
	bool generated = false;
};

static bool _read_model(const String &p_path, MinecraftModelData &r_data, String &r_error) {
	String file = p_path;
	String builtin;
	for (int depth = 0; depth < 32; depth++) {
		String text;
		if (builtin.is_empty()) {
			Error err = OK;
			text = FileAccess::get_file_as_string(file, &err);
			if (err != OK) {
				r_error = vformat("Could not read %s.", file);
				return false;
			}
		} else {
			text = _builtin_parent(builtin);
		}
		const Dictionary model = _parse(text, builtin.is_empty() ? file : builtin, r_error);
		if (!r_error.is_empty()) {
			return false;
		}

		// What the child has already set wins over its parents.
		const Dictionary textures = model.get("textures", Dictionary());
		for (const KeyValue<Variant, Variant> &E : textures) {
			const String name = E.key;
			if (r_data.textures.has(name)) {
				continue;
			}
			if (E.value.get_type() == Variant::DICTIONARY) {
				const Dictionary entry = E.value;
				r_data.textures[name] = entry.get("sprite", String());
				if (bool(entry.get("force_translucent", false))) {
					r_data.translucent.insert(name);
				}
			} else {
				r_data.textures[name] = E.value;
			}
		}
		const Dictionary display = model.get("display", Dictionary());
		for (const KeyValue<Variant, Variant> &E : display) {
			if (!r_data.display.has(E.key)) {
				r_data.display[E.key] = E.value;
			}
		}
		if (!r_data.has_elements && model.has("elements")) {
			r_data.elements = model["elements"];
			r_data.has_elements = true;
		}

		if (!model.has("parent")) {
			return true;
		}
		const String parent = model["parent"];
		const String name = parent.trim_prefix("minecraft:");
		if (name == "builtin/generated") {
			r_data.generated = true;
			return true;
		}
		if (name == "builtin/entity") {
			r_error = "This model is drawn by the game's own code (builtin/entity); there is no shape in it.";
			return false;
		}
		// A built-in parent's own parent is looked up from the child's folder.
		const String found = _resolve(parent, file, "models", "json");
		if (!found.is_empty()) {
			file = found;
			builtin = String();
		} else if (_builtin_parent(name)) {
			builtin = name;
		} else if (r_data.has_elements) {
			// Only display settings or textures would have come from it.
			WARN_PRINT(vformat("%s: the parent model \"%s\" was not found.", p_path, parent));
			return true;
		} else {
			r_error = vformat("The parent model \"%s\" was not found. Copy it (and its parents) next to the model.", parent);
			return false;
		}
	}
	r_error = "The chain of parent models does not end.";
	return false;
}

// The resource location behind "#name", which may point at another name.
static String _texture_reference(const MinecraftModelData &p_data, const String &p_texture, String &r_name) {
	String value = p_texture;
	for (int depth = 0; depth < 32 && value.begins_with("#"); depth++) {
		r_name = value.substr(1);
		value = p_data.textures.get(r_name, String());
	}
	return value.begins_with("#") ? String() : value;
}

static Ref<Image> _missing_image() {
	Ref<Image> image = Image::create_empty(16, 16, false, Image::FORMAT_RGBA8);
	image->fill(Color(0, 0, 0));
	image->fill_rect(Rect2i(0, 0, 8, 8), Color(1, 0, 1));
	image->fill_rect(Rect2i(8, 8, 8, 8), Color(1, 0, 1));
	return image;
}

// The picture for a resource location; for an animation, its first frame.
static Ref<Image> _load_image(const String &p_reference, const String &p_model) {
	const String path = p_reference.is_empty() ? String() : _resolve(p_reference, p_model, "textures", "png");
	Ref<Image> image;
	if (path.is_empty()) {
		WARN_PRINT(vformat("%s: the texture \"%s\" was not found.", p_model, p_reference));
		return _missing_image();
	}
	if (FileAccess::exists(path)) {
		// The file itself, so that import settings cannot blur the pixels.
		image.instantiate();
		if (image->load_png_from_buffer(FileAccess::get_file_as_bytes(path)) != OK) {
			image.unref();
		}
	} else {
		const Ref<Texture2D> texture = ResourceLoader::load(path);
		if (texture.is_valid()) {
			image = texture->get_image();
		}
	}
	if (image.is_null() || image->is_empty()) {
		WARN_PRINT(vformat("%s: could not read the texture %s.", p_model, path));
		return _missing_image();
	}
	image = image->duplicate();
	if (image->is_compressed()) {
		image->decompress();
	}
	image->clear_mipmaps();
	image->convert(Image::FORMAT_RGBA8);

	// Animated textures are frames stacked in one picture.
	if (FileAccess::exists(path + ".mcmeta")) {
		String ignored;
		const Dictionary meta = _parse(FileAccess::get_file_as_string(path + ".mcmeta"), path + ".mcmeta", ignored);
		const Dictionary animation = meta.get("animation", Dictionary());
		const int side = MIN(image->get_width(), image->get_height());
		const int width = CLAMP(int(animation.get("width", side)), 1, image->get_width());
		const int height = CLAMP(int(animation.get("height", side)), 1, image->get_height());
		if (meta.has("animation")) {
			image = image->get_region(Rect2i(0, 0, width, height));
		}
	}
	return image;
}

struct MinecraftSurface {
	Ref<Image> image;
	String name;
	int light = 0;
	bool translucent = false;
	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedVector2Array uvs;
	PackedColorArray colors;
	PackedInt32Array indices;

	// Corners in model units, clockwise from the top left as seen from outside.
	void add_quad(const Vector3 (&p_corners)[4], const Vector2 (&p_uvs)[4], const Color &p_color) {
		const Vector3 normal = (p_corners[3] - p_corners[0]).cross(p_corners[1] - p_corners[0]);
		if (normal.length_squared() < 0.000001) {
			return; // The edge of a flat element: nothing to see.
		}
		const int first = vertices.size();
		for (int i = 0; i < 4; i++) {
			// Sixteenths of a block, measured from its corner.
			vertices.push_back((p_corners[i] - Vector3(8, 8, 8)) / 16.0);
			normals.push_back(normal.normalized());
			uvs.push_back(p_uvs[i]);
			colors.push_back(p_color);
		}
		for (const int i : { 0, 1, 2, 0, 2, 3 }) {
			indices.push_back(first + i);
		}
	}
};

enum MinecraftFace {
	FACE_DOWN,
	FACE_UP,
	FACE_NORTH,
	FACE_SOUTH,
	FACE_WEST,
	FACE_EAST,
	FACE_COUNT,
};

static const char *FACE_NAMES[FACE_COUNT] = { "down", "up", "north", "south", "west", "east" };

static void _face_corners(int p_face, const Vector3 &p_from, const Vector3 &p_to, Vector3 (&r_corners)[4]) {
	const Vector3 &f = p_from;
	const Vector3 &t = p_to;
	const Vector3 corners[FACE_COUNT][4] = {
		{ Vector3(f.x, f.y, t.z), Vector3(t.x, f.y, t.z), Vector3(t.x, f.y, f.z), Vector3(f.x, f.y, f.z) },
		{ Vector3(f.x, t.y, f.z), Vector3(t.x, t.y, f.z), Vector3(t.x, t.y, t.z), Vector3(f.x, t.y, t.z) },
		{ Vector3(t.x, t.y, f.z), Vector3(f.x, t.y, f.z), Vector3(f.x, f.y, f.z), Vector3(t.x, f.y, f.z) },
		{ Vector3(f.x, t.y, t.z), Vector3(t.x, t.y, t.z), Vector3(t.x, f.y, t.z), Vector3(f.x, f.y, t.z) },
		{ Vector3(f.x, t.y, f.z), Vector3(f.x, t.y, t.z), Vector3(f.x, f.y, t.z), Vector3(f.x, f.y, f.z) },
		{ Vector3(t.x, t.y, t.z), Vector3(t.x, t.y, f.z), Vector3(t.x, f.y, f.z), Vector3(t.x, f.y, t.z) },
	};
	for (int i = 0; i < 4; i++) {
		r_corners[i] = corners[p_face][i];
	}
}

// The part of the texture a face shows when the model does not say.
static Vector4 _default_uv(int p_face, const Vector3 &p_from, const Vector3 &p_to) {
	const Vector3 &f = p_from;
	const Vector3 &t = p_to;
	switch (p_face) {
		case FACE_DOWN:
			return Vector4(f.x, 16 - t.z, t.x, 16 - f.z);
		case FACE_UP:
			return Vector4(f.x, f.z, t.x, t.z);
		case FACE_NORTH:
			return Vector4(16 - t.x, 16 - t.y, 16 - f.x, 16 - f.y);
		case FACE_SOUTH:
			return Vector4(f.x, 16 - t.y, t.x, 16 - f.y);
		case FACE_WEST:
			return Vector4(f.z, 16 - t.y, t.z, 16 - f.y);
		default:
			return Vector4(16 - t.z, 16 - t.y, 16 - f.z, 16 - f.y);
	}
}

// p_rotation turns the picture on the face clockwise, in quarter turns.
static void _uv_corners(const Vector4 &p_uv, int p_rotation, Vector2 (&r_uvs)[4]) {
	const Vector2 corners[4] = {
		Vector2(p_uv.x, p_uv.y) / 16.0,
		Vector2(p_uv.z, p_uv.y) / 16.0,
		Vector2(p_uv.z, p_uv.w) / 16.0,
		Vector2(p_uv.x, p_uv.w) / 16.0,
	};
	const int turns = ((p_rotation / 90) % 4 + 4) % 4;
	for (int i = 0; i < 4; i++) {
		r_uvs[i] = corners[(i - turns + 4) % 4];
	}
}

static Vector3 _vector(const Variant &p_value, const Vector3 &p_default) {
	if (p_value.get_type() != Variant::ARRAY) {
		return p_default;
	}
	const Array array = p_value;
	return array.size() == 3 ? Vector3(array[0], array[1], array[2]) : p_default;
}

static void _add_elements(const MinecraftModelData &p_data, const String &p_path, const Color &p_tint, HashMap<String, MinecraftSurface> &r_surfaces) {
	for (const Variant &entry : p_data.elements) {
		const Dictionary element = entry;
		const Vector3 from = _vector(element.get("from", Variant()), Vector3());
		const Vector3 to = _vector(element.get("to", Variant()), Vector3(16, 16, 16));
		const int light = CLAMP(int(element.get("light_emission", 0)), 0, 15);

		const Dictionary rotation = element.get("rotation", Dictionary());
		const Vector3 origin = _vector(rotation.get("origin", Variant()), Vector3(8, 8, 8));
		Vector3 degrees;
		if (rotation.has("axis") && rotation.has("angle")) {
			const String axis = rotation["axis"];
			degrees[axis == "x" ? 0 : (axis == "y" ? 1 : 2)] = rotation["angle"];
		} else {
			degrees = Vector3(rotation.get("x", 0), rotation.get("y", 0), rotation.get("z", 0));
		}
		// Around x first, then y, then z, as Blockbench shows it.
		const Basis turn = Basis(Vector3(0, 0, 1), Math::deg_to_rad(degrees.z)) *
				Basis(Vector3(0, 1, 0), Math::deg_to_rad(degrees.y)) *
				Basis(Vector3(1, 0, 0), Math::deg_to_rad(degrees.x));
		// "rescale" stretches the turned element back out to the block's edges.
		Vector3 stretch(1, 1, 1);
		if (bool(rotation.get("rescale", false))) {
			for (int axis = 0; axis < 3; axis++) {
				const real_t cosine = Math::abs(Math::cos(Math::deg_to_rad(degrees[axis])));
				if (degrees[axis] != 0 && cosine > 0.01) {
					stretch[(axis + 1) % 3] /= cosine;
					stretch[(axis + 2) % 3] /= cosine;
				}
			}
		}

		const Dictionary faces = element.get("faces", Dictionary());
		for (int face = 0; face < FACE_COUNT; face++) {
			if (!faces.has(FACE_NAMES[face])) {
				continue;
			}
			const Dictionary settings = faces[FACE_NAMES[face]];
			String name;
			const String reference = _texture_reference(p_data, settings.get("texture", String()), name);
			const bool translucent = p_data.translucent.has(name);

			const String key = vformat("%s|%d|%d", reference, light, int(translucent));
			if (!r_surfaces.has(key)) {
				MinecraftSurface surface;
				surface.image = _load_image(reference, p_path);
				surface.name = reference.get_file();
				surface.light = light;
				surface.translucent = translucent;
				r_surfaces.insert(key, surface);
			}

			Vector4 uv = _default_uv(face, from, to);
			const Array given = settings.get("uv", Array());
			if (given.size() == 4) {
				uv = Vector4(given[0], given[1], given[2], given[3]);
			}
			Vector2 uvs[4];
			_uv_corners(uv, settings.get("rotation", 0), uvs);
			Vector3 corners[4];
			_face_corners(face, from, to, corners);
			for (Vector3 &corner : corners) {
				corner = origin + turn.xform((corner - origin) * stretch);
			}
			r_surfaces[key].add_quad(corners, uvs, int(settings.get("tintindex", -1)) >= 0 ? p_tint : Color(1, 1, 1));
		}
	}
}

// An item with only pictures: the layers laid over one another and given the
// thickness of one sixteenth of a block.
static bool _add_generated(const MinecraftModelData &p_data, const String &p_path, HashMap<String, MinecraftSurface> &r_surfaces) {
	Ref<Image> image;
	for (int layer = 0; layer < 32; layer++) {
		const String key = vformat("layer%d", layer);
		if (!p_data.textures.has(key)) {
			break;
		}
		String name;
		Ref<Image> next = _load_image(_texture_reference(p_data, "#" + key, name), p_path);
		if (image.is_null()) {
			image = next;
		} else {
			if (next->get_size() != image->get_size()) {
				next->resize(image->get_width(), image->get_height(), Image::INTERPOLATE_NEAREST);
			}
			image->blend_rect(next, Rect2i(Point2i(), next->get_size()), Point2i());
		}
	}
	if (image.is_null()) {
		return false;
	}

	MinecraftSurface surface;
	surface.image = image;
	surface.name = "item";
	const int width = image->get_width();
	const int height = image->get_height();
	const Color white(1, 1, 1);
	const Vector3 back(0, 0, 7.5);
	const Vector3 front(16, 16, 8.5);
	for (const int face : { FACE_SOUTH, FACE_NORTH }) {
		Vector3 corners[4];
		Vector2 uvs[4];
		_face_corners(face, back, front, corners);
		// Mirrored on the back, so that the same pixels are behind each other.
		_uv_corners(face == FACE_SOUTH ? Vector4(0, 0, 16, 16) : Vector4(16, 0, 0, 16), 0, uvs);
		surface.add_quad(corners, uvs, white);
	}

	const auto solid = [&](int p_x, int p_y) {
		return p_x >= 0 && p_y >= 0 && p_x < width && p_y < height && image->get_pixel(p_x, p_y).a > 0.5;
	};
	for (int y = 0; y < height; y++) {
		for (int x = 0; x < width; x++) {
			if (!solid(x, y)) {
				continue;
			}
			const Vector3 from(x * 16.0 / width, 16 - (y + 1) * 16.0 / height, 7.5);
			const Vector3 to((x + 1) * 16.0 / width, 16 - y * 16.0 / height, 8.5);
			const Vector4 pixel(x * 16.0 / width, y * 16.0 / height, (x + 1) * 16.0 / width, (y + 1) * 16.0 / height);
			const bool edge[FACE_COUNT] = { !solid(x, y + 1), !solid(x, y - 1), false, false, !solid(x - 1, y), !solid(x + 1, y) };
			for (int face = 0; face < FACE_COUNT; face++) {
				if (edge[face]) {
					Vector3 corners[4];
					Vector2 uvs[4];
					_face_corners(face, from, to, corners);
					_uv_corners(pixel, 0, uvs);
					surface.add_quad(corners, uvs, white);
				}
			}
		}
	}
	r_surfaces.insert("item", surface);
	return true;
}

static Ref<StandardMaterial3D> _material(const MinecraftSurface &p_surface) {
	Ref<Image> image = p_surface.image;
	const Image::AlphaMode alpha = image->detect_alpha();
	image->generate_mipmaps();
	const Ref<ImageTexture> texture = ImageTexture::create_from_image(image);

	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_name(p_surface.name);
	material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, texture);
	material->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_NEAREST_WITH_MIPMAPS);
	material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	material->set_flag(BaseMaterial3D::FLAG_SRGB_VERTEX_COLOR, true);
	material->set_roughness(1);
	material->set_specular(0);
	if (p_surface.translucent || alpha == Image::ALPHA_BLEND) {
		material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	} else if (alpha == Image::ALPHA_BIT) {
		material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA_SCISSOR);
	}
	if (p_surface.light > 0) {
		material->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
		material->set_texture(BaseMaterial3D::TEXTURE_EMISSION, texture);
		material->set_emission_energy_multiplier(p_surface.light / 15.0);
	}
	return material;
}

Error MinecraftModel::build(const Ref<ArrayMesh> &p_mesh, const String &p_path, const Color &p_tint, String &r_error) {
	ERR_FAIL_COND_V(p_mesh.is_null(), ERR_INVALID_PARAMETER);
	r_error = String();
	MinecraftModelData data;
	if (!_read_model(p_path, data, r_error)) {
		return ERR_PARSE_ERROR;
	}

	HashMap<String, MinecraftSurface> surfaces;
	if (data.has_elements) {
		_add_elements(data, p_path, p_tint, surfaces);
	} else if (data.generated || data.textures.has("layer0")) {
		_add_generated(data, p_path, surfaces);
	}
	bool empty = true;
	for (const KeyValue<String, MinecraftSurface> &E : surfaces) {
		empty = empty && E.value.vertices.is_empty();
	}
	if (empty) {
		r_error = "The model has no faces to draw.";
		return ERR_INVALID_DATA;
	}

	p_mesh->clear_surfaces();
	for (const KeyValue<String, MinecraftSurface> &E : surfaces) {
		const MinecraftSurface &surface = E.value;
		if (surface.vertices.is_empty()) {
			continue;
		}
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = surface.vertices;
		arrays[Mesh::ARRAY_NORMAL] = surface.normals;
		arrays[Mesh::ARRAY_TEX_UV] = surface.uvs;
		arrays[Mesh::ARRAY_COLOR] = surface.colors;
		arrays[Mesh::ARRAY_INDEX] = surface.indices;
		const int index = p_mesh->get_surface_count();
		p_mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
		p_mesh->surface_set_name(index, surface.name);
		p_mesh->surface_set_material(index, _material(surface));
	}
	p_mesh->set_meta("minecraft_source", p_path);
	// How an item is held and shown, for the game to use as it likes.
	p_mesh->set_meta("minecraft_display", data.display);
	return OK;
}

Ref<ArrayMesh> MinecraftModel::load_mesh(const String &p_path, const Color &p_tint) {
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	String error;
	if (build(mesh, p_path, p_tint, error) != OK) {
		ERR_PRINT(vformat("MinecraftModel: %s: %s", p_path, error));
		return Ref<ArrayMesh>();
	}
	return mesh;
}

void MinecraftModel::_bind_methods() {
	ClassDB::bind_static_method("MinecraftModel", D_METHOD("load_mesh", "path", "tint"), &MinecraftModel::load_mesh, DEFVAL(Color(1, 1, 1)));
}
