// The picture being edited: layers, how they blend, undo history and files.
#pragma once

#include "core/io/image.h"
#include "core/math/rect2i.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"

enum PaintBlend {
	PAINT_NORMAL,
	PAINT_MULTIPLY,
	PAINT_SCREEN,
	PAINT_OVERLAY,
	PAINT_ADD,
	PAINT_DARKEN,
	PAINT_LIGHTEN,
	PAINT_DIFFERENCE,
	PAINT_BLEND_MAX,
};

const char *paint_blend_name(int p_blend);

struct PaintLayer {
	String name;
	Ref<Image> image; // RGBA8, the size of the document.
	bool visible = true;
	float opacity = 1.0;
	PaintBlend blend = PAINT_NORMAL;
};

class PaintDocument {
	struct State {
		Size2i size;
		Vector<PaintLayer> layers;
		int active = 0;
	};

	// Either pixels of one layer changed, or the list of layers did.
	struct Step {
		bool structural = false;
		Ref<Image> image;
		Rect2i rect;
		Ref<Image> before_pixels;
		Ref<Image> after_pixels;
		State before;
		State after;
		String merge_key;
		uint64_t serial = 0;
	};

	LocalVector<Step> undo_steps;
	LocalVector<Step> redo_steps;
	uint64_t serial = 0;
	uint64_t saved_serial = 0;
	Ref<Image> pixel_snapshot;
	State state_snapshot;

	State _state() const;
	void _set_state(const State &p_state);
	void _push(const Step &p_step);
	void _reset_history();

	Error _load_openraster(const String &p_path);
	Error _save_openraster(const String &p_path) const;

public:
	Size2i size;
	Vector<PaintLayer> layers; // The first one is at the bottom.
	int active = 0;

	static Ref<Image> blank(const Size2i &p_size, const Color &p_color = Color(0, 0, 0, 0));
	static Ref<Image> copy_of(const Ref<Image> &p_image);
	static Ref<Image> read_image(const String &p_path);
	static bool keeps_layers(const String &p_path) { return p_path.has_extension("ora"); }
	// Where the layers of a PNG, JPG or WebP are kept.
	static String layers_path(const String &p_path) { return p_path.get_basename() + ".ora"; }

	void create(const Size2i &p_size, const Color &p_fill);
	Error load(const String &p_path);
	Error save(const String &p_path);

	Rect2i bounds() const { return Rect2i(Point2i(), size); }
	bool has_layer() const { return active >= 0 && active < layers.size(); }
	Ref<Image> layer_image() const { return layers[active].image; }
	String unused_layer_name(const String &p_base) const;

	// Blends the visible layers inside p_rect into r_into, which gets p_rect's
	// top left corner at its origin.
	void composite(const Rect2i &p_rect, Image *r_into) const;
	Ref<Image> flatten() const;

	// Around a change to the pixels of the active layer.
	void begin_pixels();
	const Ref<Image> &get_snapshot() const { return pixel_snapshot; }
	void end_pixels(const Rect2i &p_rect);
	void cancel_pixels();
	// Around a change to the layers themselves. Changes with the same merge key
	// that follow each other (a slider being dragged) undo together.
	void begin_structure();
	void end_structure(const String &p_merge_key = String());

	bool can_undo() const { return !undo_steps.is_empty(); }
	bool can_redo() const { return !redo_steps.is_empty(); }
	bool undo(Rect2i &r_changed, bool &r_structural);
	bool redo(Rect2i &r_changed, bool &r_structural);

	bool is_modified() const { return saved_serial != (undo_steps.is_empty() ? 0 : undo_steps[undo_steps.size() - 1].serial); }
	void mark_saved() { saved_serial = undo_steps.is_empty() ? 0 : undo_steps[undo_steps.size() - 1].serial; }
};
