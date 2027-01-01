#include "scintilla_minimap.h"

#include "scintilla_view.h"

#include "core/input/input_event.h"
#include "editor/themes/editor_scale.h"

#include "Scintilla.h"

// Scintilla writes colours as 0xBBGGRR.
static Color _color(intptr_t p_bgr, float p_alpha) {
	return Color((p_bgr & 0xff) / 255.0, ((p_bgr >> 8) & 0xff) / 255.0, ((p_bgr >> 16) & 0xff) / 255.0, p_alpha);
}

ScintillaMinimap::ScintillaMinimap() {
	set_mouse_filter(MOUSE_FILTER_PASS); // the wheel goes on to the view
	set_default_cursor_shape(CURSOR_ARROW);
	set_clip_contents(true);
}

ScintillaMinimap::Range ScintillaMinimap::_range() const {
	Range range;
	range.line_height = MAX(2.0f, Math::round(3 * EDSCALE));
	range.rows = int(get_size().y / range.line_height);
	// Lines as shown: folded ones are gone, wrapped ones count each row.
	range.total = view->send(SCI_VISIBLEFROMDOCLINE, view->send(SCI_GETLINECOUNT));
	range.page = view->send(SCI_LINESONSCREEN);
	if (range.total > range.rows) {
		// Slides along as the editor does, so that both reach the end together.
		const int scroll = view->send(SCI_GETFIRSTVISIBLELINE);
		const float at = CLAMP(scroll / float(MAX(1, range.total - range.page)), 0.0f, 1.0f);
		range.first = Math::round(at * (range.total - range.rows));
	}
	return range;
}

void ScintillaMinimap::_notification(int p_what) {
	if (p_what != NOTIFICATION_DRAW || !view) {
		return;
	}
	const Range range = _range();
	const float column_width = MAX(1.0f, Math::round(EDSCALE));
	const int columns = int(get_size().x / column_width);
	const float mark_height = MAX(1.0f, range.line_height - 1);
	const int tab = MAX(1, int(view->send(SCI_GETTABWIDTH)));

	const Color text = _color(view->send(SCI_STYLEGETFORE, STYLE_DEFAULT), 0.08);
	const int scroll = view->send(SCI_GETFIRSTVISIBLELINE);
	draw_rect(Rect2(0, (scroll - range.first) * range.line_height, get_size().x, range.page * range.line_height), text);

	const int last_row = MIN(range.total, range.first + range.rows);
	const int last_line = view->send(SCI_DOCLINEFROMVISIBLE, MAX(0, last_row - 1));
	// Colour what has not been on screen yet.
	const int end = view->send(SCI_GETLINEENDPOSITION, last_line);
	const int styled = view->send(SCI_GETENDSTYLED);
	if (styled < end) {
		view->send(SCI_COLOURISE, styled, end);
	}

	int previous = -1;
	for (int row = range.first; row < last_row; row++) {
		const int line = view->send(SCI_DOCLINEFROMVISIBLE, row);
		if (line == previous) {
			continue; // a wrapped line is drawn once
		}
		previous = line;
		const float y = (row - range.first) * range.line_height;
		int column = 0;
		int run = -1;
		int run_style = -1;
		const auto flush = [&]() {
			if (run >= 0) {
				const Color color = _color(view->send(SCI_STYLEGETFORE, run_style), 0.7);
				draw_rect(Rect2(run * column_width, y, (column - run) * column_width, mark_height), color);
				run = -1;
			}
		};
		const int stop = view->send(SCI_GETLINEENDPOSITION, line);
		for (int at = view->send(SCI_POSITIONFROMLINE, line); at < stop && column < columns; at++) {
			const int c = view->send(SCI_GETCHARAT, at) & 0xff;
			if ((c & 0xc0) == 0x80) {
				continue; // the rest of a UTF-8 character
			}
			if (c == ' ' || c == '\t') {
				flush();
				column += c == '\t' ? tab - column % tab : 1;
				continue;
			}
			const int style = view->send(SCI_GETSTYLEAT, at) & 0xff;
			if (style != run_style) {
				flush();
				run_style = style;
			}
			if (run < 0) {
				run = column;
			}
			column++;
		}
		flush();
	}
}

// Moves the marked part with the pointer.
void ScintillaMinimap::_drag_to(float p_y) {
	const Range range = _range();
	const float top = p_y - grab;
	float line = top / range.line_height;
	if (range.total > range.rows && range.rows > range.page) {
		line = line * (range.total - range.page) / (range.rows - range.page);
	}
	view->send(SCI_SETFIRSTVISIBLELINE, MAX(0, int(Math::round(line))));
	queue_redraw();
}

void ScintillaMinimap::gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT) {
		dragging = button->is_pressed();
		if (dragging) {
			Range range = _range();
			const float y = button->get_position().y;
			const float top = (view->send(SCI_GETFIRSTVISIBLELINE) - range.first) * range.line_height;
			const float height = range.page * range.line_height;
			if (y >= top && y < top + height) {
				grab = y - top;
			} else {
				// A click elsewhere brings that line to the middle.
				const int line = range.first + int(y / range.line_height);
				view->send(SCI_SETFIRSTVISIBLELINE, MAX(0, line - range.page / 2));
				range = _range();
				grab = y - (view->send(SCI_GETFIRSTVISIBLELINE) - range.first) * range.line_height;
				queue_redraw();
			}
		}
		accept_event();
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && dragging) {
		_drag_to(motion->get_position().y);
		accept_event();
	}
}
