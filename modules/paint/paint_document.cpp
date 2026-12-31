#include "paint_document.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/xml_parser.h"
#include "modules/zip/zip_packer.h"
#include "modules/zip/zip_reader.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/portable_compressed_texture.h"

static const int MAX_UNDO_STEPS = 100;
static const int MAX_SIDE = 16384;

static const char *blend_names[PAINT_BLEND_MAX] = { "Normal", "Multiply", "Screen", "Overlay", "Add", "Darken", "Lighten", "Difference" };
// The names OpenRaster uses, so GIMP and Krita read the modes back.
static const char *blend_ora[PAINT_BLEND_MAX] = { "svg:src-over", "svg:multiply", "svg:screen", "svg:overlay", "svg:plus", "svg:darken", "svg:lighten", "svg:difference" };

const char *paint_blend_name(int p_blend) {
	return blend_names[CLAMP(p_blend, 0, PAINT_BLEND_MAX - 1)];
}

static _FORCE_INLINE_ float _blend_channel(PaintBlend p_mode, float p_under, float p_over) {
	switch (p_mode) {
		case PAINT_MULTIPLY:
			return p_under * p_over;
		case PAINT_SCREEN:
			return p_under + p_over - p_under * p_over;
		case PAINT_OVERLAY:
			return p_under <= 0.5f ? 2.0f * p_under * p_over : 1.0f - 2.0f * (1.0f - p_under) * (1.0f - p_over);
		case PAINT_DARKEN:
			return MIN(p_under, p_over);
		case PAINT_LIGHTEN:
			return MAX(p_under, p_over);
		case PAINT_DIFFERENCE:
			return Math::abs(p_under - p_over);
		default:
			return p_over;
	}
}

Ref<Image> PaintDocument::blank(const Size2i &p_size, const Color &p_color) {
	Ref<Image> image = Image::create_empty(p_size.x, p_size.y, false, Image::FORMAT_RGBA8);
	if (p_color.a > 0) {
		image->fill(p_color);
	}
	return image;
}

Ref<Image> PaintDocument::copy_of(const Ref<Image> &p_image) {
	Ref<Image> copy;
	copy.instantiate();
	copy->copy_internals_from(p_image);
	return copy;
}

Ref<Image> PaintDocument::read_image(const String &p_path) {
	// Read the bytes rather than Image::load(), which warns about project files.
	const Vector<uint8_t> data = FileAccess::get_file_as_bytes(p_path);
	if (data.is_empty()) {
		return Ref<Image>();
	}
	Ref<Image> image;
	image.instantiate();
	const String extension = p_path.get_extension().to_lower();
	Error err = ERR_FILE_UNRECOGNIZED;
	if (extension == "png") {
		err = image->load_png_from_buffer(data);
	} else if (extension == "jpg" || extension == "jpeg") {
		err = image->load_jpg_from_buffer(data);
	} else if (extension == "webp") {
		err = image->load_webp_from_buffer(data);
	} else if (extension == "bmp") {
		err = image->load_bmp_from_buffer(data);
	} else if (extension == "tga") {
		err = image->load_tga_from_buffer(data);
	} else if (extension == "svg") {
		err = image->load_svg_from_buffer(data);
	}
	if (err != OK || image->is_empty()) {
		return Ref<Image>();
	}
	image->clear_mipmaps();
	if (image->is_compressed() && image->decompress() != OK) {
		return Ref<Image>();
	}
	image->convert(Image::FORMAT_RGBA8);
	return image;
}

void PaintDocument::_reset_history() {
	undo_steps.clear();
	redo_steps.clear();
	pixel_snapshot.unref();
	state_snapshot = State();
	serial = 0;
	saved_serial = 0;
	drops_compression = false;
}

void PaintDocument::adopt(const Ref<Image> &p_image, const String &p_name) {
	_reset_history();
	resource_class = String();
	size = p_image->get_size();
	layers.clear();
	PaintLayer layer;
	layer.name = p_name;
	layer.image = copy_of(p_image);
	layer.image->clear_mipmaps();
	layer.image->convert(Image::FORMAT_RGBA8);
	layers.push_back(layer);
	active = 0;
	saved_serial = UINT64_MAX;
}

void PaintDocument::create(const Size2i &p_size, const Color &p_fill) {
	_reset_history();
	resource_class = String();
	size = p_size;
	layers.clear();
	PaintLayer layer;
	layer.name = "Background";
	layer.image = blank(size, p_fill);
	layers.push_back(layer);
	active = 0;
}

String PaintDocument::unused_layer_name(const String &p_base) const {
	String name = p_base;
	for (int number = 2;; number++) {
		bool used = false;
		for (const PaintLayer &layer : layers) {
			used = used || layer.name == name;
		}
		if (!used) {
			return name;
		}
		name = p_base + " " + itos(number);
	}
}

// ---- artwork resources ----

static bool _is_high_range(Image::Format p_format) {
	if (Image::is_format_compressed(p_format)) {
		return p_format == Image::FORMAT_BPTC_RGBF || p_format == Image::FORMAT_BPTC_RGBFU || p_format == Image::FORMAT_ASTC_4x4_HDR || p_format == Image::FORMAT_ASTC_8x8_HDR || p_format == Image::FORMAT_ASTC_6x6_HDR;
	}
	return p_format > Image::FORMAT_RGB565;
}

// The picture as the resource stores it, or null for any other resource.
static Ref<Image> _stored_image(const Ref<Resource> &p_resource) {
	const Ref<Image> image = p_resource;
	if (image.is_valid()) {
		return image;
	}
	const Ref<ImageTexture> texture = p_resource;
	if (texture.is_valid()) {
		return texture->get_image();
	}
	const Ref<PortableCompressedTexture2D> portable = p_resource;
	if (portable.is_valid()) {
		return portable->get_image();
	}
	return Ref<Image>();
}

// p_flat in the format of p_like if nothing is lost that way, else in RGBA8.
static Ref<Image> _in_format(const Ref<Image> &p_flat, const Ref<Image> &p_like) {
	Ref<Image> image = PaintDocument::copy_of(p_flat);
	if (p_like.is_null() || p_like->is_empty()) {
		return image;
	}
	if (!p_like->is_compressed() && p_like->get_format() != Image::FORMAT_RGBA8) {
		Ref<Image> narrow = PaintDocument::copy_of(image);
		narrow->convert(p_like->get_format());
		Ref<Image> back = PaintDocument::copy_of(narrow);
		back->convert(Image::FORMAT_RGBA8);
		if (back->get_data() == image->get_data()) {
			image = narrow;
		}
	}
	if (p_like->has_mipmaps()) {
		image->generate_mipmaps();
	}
	return image;
}

Ref<Image> PaintDocument::artwork_image(const Ref<Resource> &p_resource) {
	const Ref<Image> stored = _stored_image(p_resource);
	if (stored.is_null() || stored->is_empty() || _is_high_range(stored->get_format()) || stored->get_width() > MAX_SIDE || stored->get_height() > MAX_SIDE) {
		return Ref<Image>();
	}
	Ref<Image> image = copy_of(stored);
	image->clear_mipmaps();
	if (image->is_compressed() && image->decompress() != OK) {
		return Ref<Image>();
	}
	image->convert(Image::FORMAT_RGBA8);
	return image;
}

Error PaintDocument::_load_resource(const String &p_path) {
	const Ref<Resource> resource = ResourceLoader::load(p_path);
	const Ref<Image> image = artwork_image(resource);
	if (image.is_null()) {
		return ERR_FILE_UNRECOGNIZED;
	}

	// The editor rewrites resources on its own, so file times say nothing here:
	// the saved layers are used if they still add up to the picture.
	bool layered = false;
	const String sidecar = layers_path(p_path);
	if (FileAccess::exists(sidecar)) {
		PaintDocument kept;
		layered = kept._load_openraster(sidecar) == OK && kept.size == image->get_size() && kept.flatten()->get_data() == image->get_data() && _load_openraster(sidecar) == OK;
	}
	if (!layered) {
		adopt(image, p_path.get_file().get_basename());
		saved_serial = 0;
	}

	resource_class = resource->get_class();
	const Ref<Image> stored = _stored_image(resource);
	drops_compression = stored->is_compressed() && resource_class != "PortableCompressedTexture2D";
	return OK;
}

Error PaintDocument::_save_resource(const String &p_path) {
	const bool exists = FileAccess::exists(p_path);
	Ref<Resource> resource;
	if (exists) {
		resource = ResourceLoader::load(p_path);
		// Never write a picture over a material, a scene or anything else.
		if (resource.is_null() || !is_artwork_class(resource->get_class())) {
			return ERR_ALREADY_EXISTS;
		}
	}

	const String type = exists ? resource->get_class() : (resource_class.is_empty() ? String("ImageTexture") : resource_class);
	const Ref<Image> image = _in_format(flatten(), exists ? _stored_image(resource) : Ref<Image>());

	if (type == "Image") {
		if (!exists) {
			resource = image;
		} else {
			Ref<Image>(resource)->copy_internals_from(image);
		}
	} else if (type == "PortableCompressedTexture2D") {
		Ref<PortableCompressedTexture2D> portable = resource;
		PortableCompressedTexture2D::CompressionMode mode = PortableCompressedTexture2D::COMPRESSION_MODE_LOSSLESS;
		if (portable.is_valid()) {
			mode = portable->get_compression_mode();
		} else {
			portable.instantiate();
			resource = portable;
		}
		portable->create_from_image(image, mode);
		portable->emit_changed();
	} else {
		Ref<ImageTexture> texture = resource;
		if (texture.is_null()) {
			texture.instantiate();
			resource = texture;
		}
		texture->set_image(image);
	}

	const Error err = ResourceSaver::save(resource, p_path);
	if (err == OK) {
		resource_class = type;
		drops_compression = false;
	}
	return err;
}

Error PaintDocument::load(const String &p_path) {
	if (is_resource_path(p_path)) {
		return _load_resource(p_path);
	}
	if (keeps_layers(p_path)) {
		return _load_openraster(p_path);
	}
	// Layers saved beside a flat picture are used while the picture has not
	// been changed by something else since.
	const String sidecar = layers_path(p_path);
	if (FileAccess::exists(sidecar) && FileAccess::get_modified_time(sidecar) >= FileAccess::get_modified_time(p_path)) {
		if (_load_openraster(sidecar) == OK) {
			return OK;
		}
	}
	Ref<Image> image = read_image(p_path);
	if (image.is_null()) {
		return ERR_FILE_CORRUPT;
	}
	_reset_history();
	resource_class = String();
	size = image->get_size();
	layers.clear();
	PaintLayer layer;
	layer.name = p_path.get_file().get_basename();
	layer.image = image;
	layers.push_back(layer);
	active = 0;
	return OK;
}

Error PaintDocument::save(const String &p_path) {
	const String extension = p_path.get_extension().to_lower();
	Error err = ERR_FILE_UNRECOGNIZED;
	if (extension == "ora") {
		err = _save_openraster(p_path);
	} else {
		if (is_resource_path(p_path)) {
			err = _save_resource(p_path);
		} else {
			const Ref<Image> flat = flatten();
			if (extension == "png") {
				err = flat->save_png(p_path);
			} else if (extension == "jpg" || extension == "jpeg") {
				err = flat->save_jpg(p_path, 0.92);
			} else if (extension == "webp") {
				err = flat->save_webp(p_path);
			}
		}
		// The flat file cannot hold the layers, so they go beside it. It is
		// written second, so that it is not older than the picture.
		const String sidecar = layers_path(p_path);
		if (err == OK && (layers.size() > 1 || FileAccess::exists(sidecar))) {
			err = _save_openraster(sidecar);
		}
	}
	if (err == OK) {
		mark_saved();
	}
	return err;
}

// ---- compositing ----

void PaintDocument::composite(const Rect2i &p_rect, Image *r_into) const {
	const Rect2i rect = p_rect.intersection(bounds());
	if (rect.size.x <= 0 || rect.size.y <= 0) {
		return;
	}
	uint8_t *out = r_into->ptrw();
	const int out_width = r_into->get_width();
	const Point2i shift = rect.position - p_rect.position;

	for (int y = 0; y < rect.size.y; y++) {
		memset(out + ((y + shift.y) * out_width + shift.x) * 4, 0, rect.size.x * 4);
	}

	for (const PaintLayer &layer : layers) {
		if (!layer.visible || layer.opacity <= 0.0f || layer.image.is_null()) {
			continue;
		}
		const uint8_t *in = layer.image->ptr();
		const int opacity = Math::round(layer.opacity * 255.0f);
		for (int y = 0; y < rect.size.y; y++) {
			const uint8_t *src = in + ((rect.position.y + y) * size.x + rect.position.x) * 4;
			uint8_t *dst = out + ((y + shift.y) * out_width + shift.x) * 4;
			for (int x = 0; x < rect.size.x; x++, src += 4, dst += 4) {
				const int alpha = (src[3] * opacity + 127) / 255;
				if (alpha == 0) {
					continue;
				}
				// The usual cases need no arithmetic.
				if (dst[3] == 0 || (alpha == 255 && layer.blend == PAINT_NORMAL)) {
					dst[0] = src[0];
					dst[1] = src[1];
					dst[2] = src[2];
					dst[3] = alpha;
					continue;
				}
				const float as = alpha / 255.0f;
				const float ab = dst[3] / 255.0f;
				if (layer.blend == PAINT_ADD) {
					const float ao = MIN(1.0f, as + ab);
					for (int c = 0; c < 3; c++) {
						dst[c] = CLAMP(Math::round((as * src[c] + ab * dst[c]) / ao), 0.0f, 255.0f);
					}
					dst[3] = Math::round(ao * 255.0f);
					continue;
				}
				const float ao = as + ab * (1.0f - as);
				for (int c = 0; c < 3; c++) {
					const float under = dst[c] / 255.0f;
					const float over = src[c] / 255.0f;
					const float mixed = (1.0f - ab) * over + ab * _blend_channel(layer.blend, under, over);
					dst[c] = CLAMP(Math::round((as * mixed + (1.0f - as) * ab * under) / ao * 255.0f), 0.0f, 255.0f);
				}
				dst[3] = Math::round(ao * 255.0f);
			}
		}
	}
}

Ref<Image> PaintDocument::flatten() const {
	Ref<Image> image = blank(size);
	composite(bounds(), image.ptr());
	return image;
}

// ---- history ----

PaintDocument::State PaintDocument::_state() const {
	State state;
	state.size = size;
	state.layers = layers;
	state.active = active;
	return state;
}

void PaintDocument::_set_state(const State &p_state) {
	size = p_state.size;
	layers = p_state.layers;
	active = p_state.active;
}

void PaintDocument::_push(const Step &p_step) {
	redo_steps.clear();
	undo_steps.push_back(p_step);
	undo_steps[undo_steps.size() - 1].serial = ++serial;
	if ((int)undo_steps.size() > MAX_UNDO_STEPS) {
		undo_steps.remove_at(0);
	}
}

void PaintDocument::begin_pixels() {
	pixel_snapshot = copy_of(layer_image());
}

void PaintDocument::end_pixels(const Rect2i &p_rect) {
	if (pixel_snapshot.is_null()) {
		return;
	}
	const Rect2i rect = p_rect.intersection(bounds());
	if (rect.size.x > 0 && rect.size.y > 0) {
		Step step;
		step.image = layer_image();
		step.rect = rect;
		step.before_pixels = pixel_snapshot->get_region(rect);
		step.after_pixels = step.image->get_region(rect);
		if (step.before_pixels->get_data() != step.after_pixels->get_data()) {
			_push(step);
		}
	}
	pixel_snapshot.unref();
}

void PaintDocument::cancel_pixels() {
	if (pixel_snapshot.is_valid()) {
		layer_image()->copy_internals_from(pixel_snapshot);
		pixel_snapshot.unref();
	}
}

void PaintDocument::begin_structure() {
	state_snapshot = _state();
}

void PaintDocument::end_structure(const String &p_merge_key) {
	if (!p_merge_key.is_empty() && !undo_steps.is_empty() && redo_steps.is_empty()) {
		Step &last = undo_steps[undo_steps.size() - 1];
		if (last.merge_key == p_merge_key) {
			last.after = _state();
			last.serial = ++serial;
			state_snapshot = State();
			return;
		}
	}
	Step step;
	step.structural = true;
	step.before = state_snapshot;
	step.after = _state();
	step.merge_key = p_merge_key;
	_push(step);
	state_snapshot = State();
}

bool PaintDocument::undo(Rect2i &r_changed, bool &r_structural) {
	if (undo_steps.is_empty()) {
		return false;
	}
	const Step step = undo_steps[undo_steps.size() - 1];
	undo_steps.remove_at(undo_steps.size() - 1);
	r_structural = step.structural;
	if (step.structural) {
		_set_state(step.before);
		r_changed = bounds();
	} else {
		Ref<Image> image = step.image;
		image->blit_rect(step.before_pixels, Rect2i(Point2i(), step.rect.size), step.rect.position);
		r_changed = step.rect;
	}
	redo_steps.push_back(step);
	return true;
}

bool PaintDocument::redo(Rect2i &r_changed, bool &r_structural) {
	if (redo_steps.is_empty()) {
		return false;
	}
	const Step step = redo_steps[redo_steps.size() - 1];
	redo_steps.remove_at(redo_steps.size() - 1);
	r_structural = step.structural;
	if (step.structural) {
		_set_state(step.after);
		r_changed = bounds();
	} else {
		Ref<Image> image = step.image;
		image->blit_rect(step.after_pixels, Rect2i(Point2i(), step.rect.size), step.rect.position);
		r_changed = step.rect;
	}
	undo_steps.push_back(step);
	return true;
}

// ---- OpenRaster ----
// A zip holding one PNG for each layer and stack.xml, which lists them from the
// top down.

static Error _zip_add(const Ref<ZIPPacker> &p_zip, const String &p_name, const Vector<uint8_t> &p_data) {
	Error err = p_zip->start_file(p_name);
	if (err == OK) {
		err = p_zip->write_file(p_data);
		const Error closed = p_zip->close_file();
		err = err == OK ? closed : err;
	}
	return err;
}

Error PaintDocument::_save_openraster(const String &p_path) const {
	// Written beside the file and moved over it, so a failure loses nothing.
	const String part = p_path + ".part";
	Ref<ZIPPacker> zip;
	zip.instantiate();
	Error err = zip->open(part, ZIPPacker::APPEND_CREATE);
	if (err != OK) {
		return err;
	}

	// The format asks for this entry first, uncompressed.
	zip->set_compression_level(ZIPPacker::COMPRESSION_NONE);
	err = _zip_add(zip, "mimetype", String("image/openraster").to_utf8_buffer());

	String xml = "<?xml version='1.0' encoding='UTF-8'?>\n";
	xml += vformat("<image version=\"0.0.3\" w=\"%d\" h=\"%d\">\n <stack>\n", size.x, size.y);
	for (int i = layers.size() - 1; i >= 0 && err == OK; i--) {
		const PaintLayer &layer = layers[i];
		const String source = vformat("data/layer%d.png", i);
		xml += vformat("  <layer name=\"%s\" src=\"%s\" x=\"0\" y=\"0\" opacity=\"%s\" visibility=\"%s\" composite-op=\"%s\"%s/>\n",
				layer.name.xml_escape(true), source, String::num(layer.opacity, 3), layer.visible ? "visible" : "hidden",
				blend_ora[layer.blend], i == active ? " selected=\"true\"" : "");
		err = _zip_add(zip, source, layer.image->save_png_to_buffer());
	}
	xml += " </stack>\n</image>\n";

	const Ref<Image> flat = flatten();
	Ref<Image> thumbnail = copy_of(flat);
	const int longest = MAX(size.x, size.y);
	if (longest > 256) {
		thumbnail->resize(MAX(1, size.x * 256 / longest), MAX(1, size.y * 256 / longest));
	}
	if (err == OK) {
		err = _zip_add(zip, "mergedimage.png", flat->save_png_to_buffer());
	}
	if (err == OK) {
		err = _zip_add(zip, "Thumbnails/thumbnail.png", thumbnail->save_png_to_buffer());
	}
	zip->set_compression_level(ZIPPacker::COMPRESSION_DEFAULT);
	if (err == OK) {
		err = _zip_add(zip, "stack.xml", xml.to_utf8_buffer());
	}
	const Error closed = zip->close();
	err = err == OK ? closed : err;

	if (err == OK) {
		err = DirAccess::rename_absolute(part, p_path);
	}
	if (err != OK) {
		DirAccess::remove_absolute(part);
	}
	return err;
}

Error PaintDocument::_load_openraster(const String &p_path) {
	Ref<ZIPReader> zip;
	zip.instantiate();
	Error err = zip->open(p_path);
	if (err != OK) {
		return err;
	}
	const PackedByteArray stack = zip->read_file("stack.xml", true);
	if (stack.is_empty()) {
		return ERR_FILE_CORRUPT;
	}

	Ref<XMLParser> xml;
	xml.instantiate();
	err = xml->open_buffer(stack);
	if (err != OK) {
		return err;
	}

	Size2i new_size;
	Vector<PaintLayer> loaded;
	int selected = -1;
	// What the enclosing groups do to the layers inside them.
	LocalVector<float> group_opacity;
	LocalVector<bool> group_visible;
	group_opacity.push_back(1.0f);
	group_visible.push_back(true);

	while (xml->read() == OK) {
		if (xml->get_node_type() == XMLParser::NODE_ELEMENT_END) {
			if (xml->get_node_name() == "stack" && group_opacity.size() > 1) {
				group_opacity.resize(group_opacity.size() - 1);
				group_visible.resize(group_visible.size() - 1);
			}
			continue;
		}
		if (xml->get_node_type() != XMLParser::NODE_ELEMENT) {
			continue;
		}
		const String element = xml->get_node_name();
		const String opacity_text = xml->get_named_attribute_value_safe("opacity");
		const float opacity = opacity_text.is_empty() ? 1.0f : CLAMP(opacity_text.to_float(), 0.0, 1.0);
		const bool visible = xml->get_named_attribute_value_safe("visibility") != "hidden";

		if (element == "image") {
			new_size = Size2i(xml->get_named_attribute_value_safe("w").to_int(), xml->get_named_attribute_value_safe("h").to_int());
			if (new_size.x <= 0 || new_size.y <= 0 || new_size.x > MAX_SIDE || new_size.y > MAX_SIDE) {
				return ERR_FILE_CORRUPT;
			}
		} else if (element == "stack") {
			if (!xml->is_empty()) {
				const float outer = group_opacity[group_opacity.size() - 1];
				const bool shown = group_visible[group_visible.size() - 1];
				group_opacity.push_back(outer * opacity);
				group_visible.push_back(shown && visible);
			}
		} else if (element == "layer" && new_size.x > 0) {
			const PackedByteArray data = zip->read_file(xml->get_named_attribute_value_safe("src"), true);
			Ref<Image> png;
			png.instantiate();
			if (data.is_empty() || png->load_png_from_buffer(data) != OK) {
				return ERR_FILE_CORRUPT;
			}
			png->convert(Image::FORMAT_RGBA8);
			PaintLayer layer;
			layer.name = xml->get_named_attribute_value_safe("name");
			layer.opacity = opacity * group_opacity[group_opacity.size() - 1];
			layer.visible = visible && group_visible[group_visible.size() - 1];
			const String mode = xml->get_named_attribute_value_safe("composite-op");
			for (int i = 0; i < PAINT_BLEND_MAX; i++) {
				if (mode == blend_ora[i]) {
					layer.blend = PaintBlend(i);
				}
			}
			// Layers elsewhere may be smaller than the picture and placed in it.
			layer.image = blank(new_size);
			const Point2i at(xml->get_named_attribute_value_safe("x").to_int(), xml->get_named_attribute_value_safe("y").to_int());
			layer.image->blit_rect(png, Rect2i(Point2i(), png->get_size()), at);
			if (xml->get_named_attribute_value_safe("selected") == "true") {
				selected = loaded.size();
			}
			loaded.push_back(layer);
		}
	}

	if (loaded.is_empty()) {
		return ERR_FILE_CORRUPT;
	}
	loaded.reverse(); // The file lists them from the top down.

	_reset_history();
	size = new_size;
	layers = loaded;
	active = selected < 0 ? layers.size() - 1 : layers.size() - 1 - selected;
	return OK;
}
