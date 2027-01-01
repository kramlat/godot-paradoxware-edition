// The whole script drawn small down the right-hand side of a Scintilla view.
#pragma once

#include "scene/gui/control.h"

class ScintillaView;

class ScintillaMinimap : public Control {
	GDCLASS(ScintillaMinimap, Control);

	ScintillaView *view = nullptr;
	bool dragging = false;
	float grab = 0; // where inside the marked part the drag took hold

	// The lines drawn: which is at the top, and how many there are room for.
	struct Range {
		int first = 0;
		int rows = 0;
		int total = 0;
		int page = 0; // lines on screen in the editor
		float line_height = 3;
	};
	Range _range() const;
	void _drag_to(float p_y);

protected:
	static void _bind_methods() {}
	void _notification(int p_what);

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;

	void set_view(ScintillaView *p_view) { view = p_view; }
	ScintillaMinimap();
};
