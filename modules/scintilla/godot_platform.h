// Scintilla's platform layer on top of Godot: drawing goes to canvas items,
// text is measured by Godot's text server, popups are child controls.
#pragma once

#include "core/math/rect2.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "scene/resources/font.h"
#include "scene/resources/texture.h"

// Where one repaint ends up. Godot clips per canvas item, so every change of
// Scintilla's clip rectangle starts a new child item.
struct ScintillaPainter {
	RID parent;
	LocalVector<RID> layers;
	LocalVector<Rect2> clips;
	LocalVector<Ref<Texture2D>> textures; // alive until the next repaint
	// Margin and list icons, kept so that each is sent to the GPU only once.
	HashMap<uint32_t, Ref<Texture2D>> images;
	int used = 0;
	bool new_layer = true;

	void begin(RID p_parent);
	RID target();
	void push_clip(const Rect2 &p_rect);
	void pop_clip();
	void release();
};

// The font every Scintilla style is drawn with (the editor's code font).
void scintilla_godot_set_code_font(const Ref<Font> &p_font);
