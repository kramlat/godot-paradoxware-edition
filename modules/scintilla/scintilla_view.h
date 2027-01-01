// A Godot control that is a Scintilla editor. It is driven with Scintilla's own
// messages (send), and tells its listener what happens.
#pragma once

#include "godot_platform.h"

#include "scene/gui/control.h"
#include "scene/gui/scroll_bar.h"

class SciCore;
class ScintillaMinimap;

class ScintillaViewListener {
public:
	virtual void view_before_input() {}
	virtual void view_after_input() {}
	virtual void view_process(double p_delta) {}
	virtual void view_modified() {}
	virtual void view_selection_changed() {}
	virtual void view_save_point_changed() {}
	virtual void view_char_added(int p_char) {}
	virtual void view_margin_clicked(int p_margin, int p_line) {}
	virtual void view_completion_chosen(int p_index) {}
	virtual void view_escape() {}
	// The mouse has rested over the text, and has moved on again.
	virtual void view_dwell_start(int p_position) {}
	virtual void view_dwell_end() {}
	virtual void view_context_menu(const Point2 &p_position) {}
	virtual void view_symbol_clicked(int p_position) {}
	virtual void view_zoom(int p_step) {}
	virtual void view_theme_changed() {}
	virtual bool view_can_drop(const Variant &p_data) const { return false; }
	virtual void view_drop(const Point2 &p_position, const Variant &p_data) {}
	virtual ~ScintillaViewListener() {}
};

class ScintillaView : public Control {
	GDCLASS(ScintillaView, Control);

	friend class SciCore;

	SciCore *core = nullptr;
	ScintillaPainter painter;
	VScrollBar *vscroll = nullptr;
	HScrollBar *hscroll = nullptr;
	bool updating_scroll = false;
	ScintillaMinimap *minimap = nullptr;
	int minimap_width = 0;
	bool dragging = false;

	void _layout();
	void _vscrolled(double p_value);
	void _hscrolled(double p_value);
	void _key(const Ref<InputEventKey> &p_key);

protected:
	static void _bind_methods() {}
	void _notification(int p_what);

public:
	ScintillaViewListener *listener = nullptr;

	// In pixels; 0 for none.
	void set_minimap_width(int p_width);

	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual bool can_drop_data(const Point2 &p_point, const Variant &p_data) const override;
	virtual void drop_data(const Point2 &p_point, const Variant &p_data) override;

	// Scintilla's message interface; see Scintilla.h for the SCI_* messages.
	intptr_t send(unsigned int p_message, uintptr_t p_w = 0, intptr_t p_l = 0) const;

	ScintillaView();
	~ScintillaView();
};
