#include "scintilla_headers.h"

#include "scintilla_view.h"

#include "scintilla_minimap.h"

#include "Scintilla.h"

#include "core/object/callable_mp.h"
#include "core/input/input.h"
#include "core/os/keyboard.h"
#include "core/os/os.h"
#include "servers/display/display_server.h"

using namespace Scintilla;
using namespace Scintilla::Internal;

// The editor core, with the host functions Scintilla expects.
class SciCore : public ScintillaBase {
	ScintillaView *view;
	bool capture = false;
	bool idle = false;
	// When each of Scintilla's timers next fires (0 = stopped), and its period.
	uint64_t ticker_at[static_cast<int>(TickReason::dwell) + 1] = {};
	int ticker_ms[static_cast<int>(TickReason::dwell) + 1] = {};

public:
	explicit SciCore(ScintillaView *p_view) :
			view(p_view) {
		wMain = static_cast<WindowID>(p_view);
	}

	~SciCore() override {
		Finalise();
	}

	void Initialise() override {}

	// ---- painting and scrolling ----

	void paint(ScintillaPainter &p_painter, const Size2 &p_size) {
		const PRectangle area(0, 0, p_size.x, p_size.y);
		rcPaint = area;
		paintState = PaintState::painting;
		paintingAllText = true;
		std::unique_ptr<Surface> surface = Surface::Allocate(technology);
		surface->Init(static_cast<SurfaceID>(&p_painter), wMain.GetID());
		surface->SetMode(CurrentSurfaceMode());
		Paint(surface.get(), rcPaint);
		paintState = PaintState::notPainting;
	}

	PRectangle GetClientRectangle() const override {
		const Size2 s = view->get_size();
		const float w = view->vscroll->is_visible() ? view->vscroll->get_minimum_size().x : 0;
		const float h = view->hscroll->is_visible() ? view->hscroll->get_minimum_size().y : 0;
		return PRectangle(0, 0, MAX(0.0f, s.x - w), MAX(0.0f, s.y - h));
	}

	void resized() {
		ChangeSize();
	}

	void SetVerticalScrollPos() override {
		view->updating_scroll = true;
		view->vscroll->set_value(topLine);
		view->updating_scroll = false;
		view->queue_redraw();
	}

	void SetHorizontalScrollPos() override {
		view->updating_scroll = true;
		view->hscroll->set_value(xOffset);
		view->updating_scroll = false;
		view->queue_redraw();
	}

	Sci::Line bar_max = -1;
	Sci::Line bar_page = -1;

	bool ModifyScrollBars(Sci::Line nMax, Sci::Line nPage) override {
		view->updating_scroll = true;
		const bool show_v = nMax + 1 > nPage;
		const bool show_h = !Wrapping() && horizontalScrollBarVisible && scrollWidth > GetTextRectangle().Width();
		// Compare with what was asked last: the scroll bar clamps a page larger
		// than its range, so reading it back would report a change every time.
		const bool changed = view->vscroll->is_visible() != show_v || view->hscroll->is_visible() != show_h ||
				bar_max != nMax || bar_page != nPage;
		bar_max = nMax;
		bar_page = nPage;
		view->vscroll->set_visible(show_v);
		view->vscroll->set_max(nMax + 1);
		view->vscroll->set_page(nPage);
		view->vscroll->set_value(topLine);
		view->hscroll->set_visible(show_h);
		view->hscroll->set_max(scrollWidth);
		view->hscroll->set_page(GetTextRectangle().Width());
		view->hscroll->set_value(xOffset);
		view->updating_scroll = false;
		return changed;
	}

	void scroll_to(int p_line) {
		ScrollTo(p_line);
	}

	void scroll_x(int p_x) {
		HorizontalScrollTo(p_x);
	}

	// ---- clipboard ----

	void Copy() override {
		if (!sel.Empty()) {
			SelectionText text;
			CopySelectionRange(&text);
			CopyToClipboard(text);
		}
	}

	void CopyToClipboard(const SelectionText &selectedText) override {
		DisplayServer::get_singleton()->clipboard_set(String::utf8(selectedText.Data(), selectedText.Length()));
	}

	bool CanPaste() override {
		return Editor::CanPaste() && DisplayServer::get_singleton()->clipboard_has();
	}

	void Paste() override {
		const CharString text = DisplayServer::get_singleton()->clipboard_get().replace("\r\n", "\n").utf8();
		UndoGroup group(pdoc);
		ClearSelection(multiPasteMode == MultiPaste::Each);
		InsertPasteShape(text.get_data(), text.length(), PasteShape::stream);
		EnsureCaretVisible();
	}

	void ClaimSelection() override {}

	std::string UTF8FromEncoded(std::string_view encoded) const override { return std::string(encoded); }
	std::string EncodedFromUTF8(std::string_view utf8) const override { return std::string(utf8); }

	// ---- notifications ----

	void NotifyChange() override {}

	void NotifyParent(NotificationData scn) override {
		ScintillaViewListener *l = view->listener;
		if (!l) {
			return;
		}
		switch (scn.nmhdr.code) {
			case Notification::Modified:
				if (FlagSet(scn.modificationType, ModificationFlags::InsertText) || FlagSet(scn.modificationType, ModificationFlags::DeleteText)) {
					l->view_modified();
				}
				break;
			case Notification::UpdateUI:
				l->view_selection_changed();
				break;
			case Notification::SavePointReached:
			case Notification::SavePointLeft:
				l->view_save_point_changed();
				break;
			case Notification::CharAdded:
				l->view_char_added(scn.ch);
				break;
			case Notification::DwellStart:
				l->view_dwell_start(scn.position);
				break;
			case Notification::DwellEnd:
				l->view_dwell_end();
				break;
			case Notification::MarginClick:
				l->view_margin_clicked(scn.margin, pdoc->SciLineFromPosition(scn.position));
				break;
			default:
				break;
		}
	}

	// The list only picks an entry; the listener inserts it.
	bool autocomplete_take(int &r_index) {
		if (!ac.Active()) {
			return false;
		}
		r_index = ac.lb->GetSelection();
		AutoCompleteCancel();
		return r_index >= 0;
	}

	bool autocomplete_active() const { return ac.Active(); }
	void leave() { MouseLeave(); }

	// ---- popups ----

	void CreateCallTipWindow(PRectangle) override {}
	void AddToPopUp(const char *, int, bool) override {}
	sptr_t DefWndProc(Message, uptr_t, sptr_t) override { return 0; }

	// ---- mouse and timers ----

	void SetMouseCapture(bool on) override { capture = on; }
	bool HaveMouseCapture() override { return capture; }

	void press(Point2 p, unsigned int time, KeyMod mods) {
		ButtonDownWithModifiers(Point(p.x, p.y), time, mods);
	}
	void move(Point2 p, unsigned int time, KeyMod mods) {
		ButtonMoveWithModifiers(Point(p.x, p.y), time, mods);
	}
	void release(Point2 p, unsigned int time, KeyMod mods) {
		ButtonUpWithModifiers(Point(p.x, p.y), time, mods);
	}
	// Moves the caret for a right click outside the selection.
	void right_press(Point2 p) {
		const Point pt(p.x, p.y);
		if (!PointInSelection(pt)) {
			SetEmptySelection(PositionFromLocation(pt));
		}
	}
	bool in_text(Point2 p) const {
		return p.x >= vs.textStart;
	}
	int position_at(Point2 p) {
		return PositionFromLocation(Point(p.x, p.y), true);
	}
	bool key(Keys p_key, KeyMod p_mods) {
		bool consumed = false;
		KeyDownWithModifiers(p_key, p_mods, &consumed);
		return consumed;
	}
	void text(const char *p_utf8, int p_length) {
		InsertCharacter(std::string_view(p_utf8, p_length), CharacterSource::DirectInput);
	}
	void focus(bool p_focus) {
		SetFocusState(p_focus);
		if (!p_focus) {
			AutoCompleteCancel();
		}
	}

	bool FineTickerRunning(TickReason reason) override {
		return ticker_at[static_cast<int>(reason)] != 0;
	}
	void FineTickerStart(TickReason reason, int millis, int) override {
		ticker_ms[static_cast<int>(reason)] = millis;
		ticker_at[static_cast<int>(reason)] = OS::get_singleton()->get_ticks_msec() + millis;
	}
	void FineTickerCancel(TickReason reason) override {
		ticker_at[static_cast<int>(reason)] = 0;
	}
	bool SetIdle(bool on) override {
		idle = on;
		return true;
	}

	void process() {
		const uint64_t now = OS::get_singleton()->get_ticks_msec();
		for (int i = 0; i <= static_cast<int>(TickReason::dwell); i++) {
			if (ticker_at[i] != 0 && now >= ticker_at[i]) {
				ticker_at[i] = now + ticker_ms[i];
				TickFor(static_cast<TickReason>(i));
			}
		}
		if (idle && !Idle()) {
			idle = false;
		}
	}
};

// ---- the control ----

ScintillaView::ScintillaView() {
	set_focus_mode(FOCUS_ALL);
	set_clip_contents(true);
	set_default_cursor_shape(CURSOR_IBEAM);

	vscroll = memnew(VScrollBar);
	hscroll = memnew(HScrollBar);
	vscroll->set_step(1);
	hscroll->set_step(1);
	add_child(vscroll, false, INTERNAL_MODE_BACK);
	add_child(hscroll, false, INTERNAL_MODE_BACK);
	vscroll->hide();
	hscroll->hide();
	vscroll->connect(SceneStringName(value_changed), callable_mp(this, &ScintillaView::_vscrolled));
	hscroll->connect(SceneStringName(value_changed), callable_mp(this, &ScintillaView::_hscrolled));

	minimap = memnew(ScintillaMinimap);
	minimap->set_view(this);
	minimap->hide();
	add_child(minimap, false, INTERNAL_MODE_FRONT);

	core = memnew(SciCore(this));
	send(SCI_SETCODEPAGE, SC_CP_UTF8);
	send(SCI_SETEOLMODE, SC_EOL_LF);
	send(SCI_SETBUFFEREDDRAW, 0);
	send(SCI_USEPOPUP, SC_POPUP_NEVER);
}

ScintillaView::~ScintillaView() {
	listener = nullptr;
	memdelete(core);
	core = nullptr;
}

intptr_t ScintillaView::send(unsigned int p_message, uintptr_t p_w, intptr_t p_l) const {
	return core->WndProc(static_cast<Message>(p_message), p_w, p_l);
}

void ScintillaView::_layout() {
	const Size2 s = get_size();
	const float w = vscroll->get_minimum_size().x;
	const float h = hscroll->get_minimum_size().y;
	vscroll->set_position(Point2(s.x - w, 0));
	vscroll->set_size(Size2(w, s.y));
	hscroll->set_position(Point2(0, s.y - h));
	hscroll->set_size(Size2(s.x - (vscroll->is_visible() ? w : 0), h));

	// The minimap stands in a margin kept clear of text, and gives way when
	// the view is narrow.
	const int width = minimap_width * 3 < s.x ? minimap_width : 0;
	if (send(SCI_GETMARGINRIGHT) != width) {
		send(SCI_SETMARGINRIGHT, 0, width);
	}
	minimap->set_visible(width > 0);
	minimap->set_position(Point2(s.x - (vscroll->is_visible() ? w : 0) - width, 0));
	minimap->set_size(Size2(width, s.y - (hscroll->is_visible() ? h : 0)));
}

void ScintillaView::set_minimap_width(int p_width) {
	if (p_width != minimap_width) {
		minimap_width = p_width;
		_layout();
		queue_redraw();
	}
}

void ScintillaView::_vscrolled(double p_value) {
	if (!updating_scroll) {
		core->scroll_to((int)p_value);
		queue_redraw();
	}
}

void ScintillaView::_hscrolled(double p_value) {
	if (!updating_scroll) {
		core->scroll_x((int)p_value);
		queue_redraw();
	}
}

void ScintillaView::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE:
		case NOTIFICATION_THEME_CHANGED: {
			if (listener) {
				listener->view_theme_changed();
			}
			set_process_internal(true);
		} break;
		case NOTIFICATION_RESIZED: {
			_layout();
			core->resized();
			queue_redraw();
		} break;
		case NOTIFICATION_DRAW: {
			painter.begin(get_canvas_item());
			core->paint(painter, get_size());
			_layout();
			minimap->queue_redraw();
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (is_visible_in_tree()) {
				core->process();
				if (listener) {
					listener->view_process(get_process_delta_time());
				}
			}
		} break;
		case NOTIFICATION_MOUSE_EXIT: {
			core->leave();
		} break;
		case NOTIFICATION_FOCUS_ENTER: {
			core->focus(true);
			queue_redraw();
		} break;
		case NOTIFICATION_FOCUS_EXIT: {
			core->focus(false);
			queue_redraw();
		} break;
		case NOTIFICATION_PREDELETE: {
			painter.release();
		} break;
	}
}

static KeyMod modifiers_of(const Ref<InputEventWithModifiers> &p_event) {
	KeyMod mods = KeyMod::Norm;
	if (p_event->is_shift_pressed()) {
		mods = mods | KeyMod::Shift;
	}
	if (p_event->is_command_or_control_pressed()) {
		mods = mods | KeyMod::Ctrl;
	}
	if (p_event->is_alt_pressed()) {
		mods = mods | KeyMod::Alt;
	}
	return mods;
}

void ScintillaView::_key(const Ref<InputEventKey> &p_key) {
	const bool ctrl = p_key->is_command_or_control_pressed();
	const bool alt = p_key->is_alt_pressed();
	const KeyMod mods = modifiers_of(p_key);

	// Choosing from the completion list is the listener's business.
	if (core->autocomplete_active() && !ctrl && (p_key->get_keycode() == Key::ENTER || p_key->get_keycode() == Key::KP_ENTER || p_key->get_keycode() == Key::TAB)) {
		int index = -1;
		if (core->autocomplete_take(index) && listener) {
			listener->view_completion_chosen(index);
			accept_event();
			return;
		}
	}

	if (p_key->get_keycode() == Key::ESCAPE && listener) {
		listener->view_escape();
	}

	int code = 0;
	switch (p_key->get_keycode()) {
		case Key::DOWN:
			code = static_cast<int>(Keys::Down);
			break;
		case Key::UP:
			code = static_cast<int>(Keys::Up);
			break;
		case Key::LEFT:
			code = static_cast<int>(Keys::Left);
			break;
		case Key::RIGHT:
			code = static_cast<int>(Keys::Right);
			break;
		case Key::HOME:
			code = static_cast<int>(Keys::Home);
			break;
		case Key::END:
			code = static_cast<int>(Keys::End);
			break;
		case Key::PAGEUP:
			code = static_cast<int>(Keys::Prior);
			break;
		case Key::PAGEDOWN:
			code = static_cast<int>(Keys::Next);
			break;
		case Key::KEY_DELETE:
			code = static_cast<int>(Keys::Delete);
			break;
		case Key::INSERT:
			code = static_cast<int>(Keys::Insert);
			break;
		case Key::ESCAPE:
			code = static_cast<int>(Keys::Escape);
			break;
		case Key::BACKSPACE:
			code = static_cast<int>(Keys::Back);
			break;
		case Key::TAB:
		case Key::BACKTAB:
			code = static_cast<int>(Keys::Tab);
			break;
		case Key::ENTER:
		case Key::KP_ENTER:
			code = static_cast<int>(Keys::Return);
			break;
		default:
			if (ctrl && p_key->get_keycode() >= Key::A && p_key->get_keycode() <= Key::Z) {
				code = 'A' + (int)p_key->get_keycode() - (int)Key::A;
			}
			break;
	}
	if (code) {
		// Only the keys bound in the keymap are taken; the rest stay available
		// to the editor's own shortcuts.
		if (core->key(static_cast<Keys>(code), mods)) {
			accept_event();
		}
		return;
	}

	const char32_t c = p_key->get_unicode();
	// Ctrl+Alt together is AltGr on many layouts.
	if (c >= 32 && c != 127 && ctrl == alt) {
		const CharString utf8 = String::chr(c).utf8();
		core->text(utf8.get_data(), utf8.length());
		accept_event();
	}
}

bool ScintillaView::can_drop_data(const Point2 &p_point, const Variant &p_data) const {
	return listener && listener->view_can_drop(p_data);
}

void ScintillaView::drop_data(const Point2 &p_point, const Variant &p_data) {
	if (listener) {
		listener->view_drop(p_point, p_data);
	}
}

void ScintillaView::gui_input(const Ref<InputEvent> &p_event) {
	const unsigned int now = OS::get_singleton()->get_ticks_msec();
	// Only for keys and buttons. A hover box must survive the pointer trembling,
	// and a gamepad stick that drifts sends events all the time.
	if (listener && (Object::cast_to<InputEventKey>(*p_event) || Object::cast_to<InputEventMouseButton>(*p_event))) {
		listener->view_before_input();
	}

	Ref<InputEventKey> key = p_event;
	if (key.is_valid()) {
		if (key->is_pressed()) {
			_key(key);
		}
		if (listener) {
			listener->view_after_input();
		}
		return;
	}

	Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		const Point2 at = button->get_position();
		const MouseButton b = button->get_button_index();
		if (b == MouseButton::LEFT) {
			if (button->is_pressed()) {
				grab_focus();
				if (button->is_command_or_control_pressed() && core->in_text(at)) {
					core->press(at, now, KeyMod::Norm);
					core->release(at, now, KeyMod::Norm);
					if (listener) {
						listener->view_symbol_clicked(core->position_at(at));
					}
				} else {
					core->press(at, now, modifiers_of(button));
					dragging = true;
				}
			} else if (dragging) {
				core->release(at, now, modifiers_of(button));
				dragging = false;
			}
			accept_event();
		} else if (b == MouseButton::RIGHT && button->is_pressed()) {
			grab_focus();
			core->right_press(at);
			if (listener) {
				listener->view_context_menu(at);
			}
			accept_event();
		} else if (button->is_pressed() && (b == MouseButton::WHEEL_UP || b == MouseButton::WHEEL_DOWN)) {
			const int step = b == MouseButton::WHEEL_UP ? -1 : 1;
			if (button->is_command_or_control_pressed()) {
				if (listener) {
					listener->view_zoom(-step);
				}
			} else if (button->is_shift_pressed()) {
				hscroll->set_value(hscroll->get_value() + step * 48);
			} else {
				vscroll->set_value(vscroll->get_value() + step * 3 * MAX(0.25f, button->get_factor()));
			}
			accept_event();
		} else if (button->is_pressed() && (b == MouseButton::WHEEL_LEFT || b == MouseButton::WHEEL_RIGHT)) {
			hscroll->set_value(hscroll->get_value() + (b == MouseButton::WHEEL_LEFT ? -48 : 48));
			accept_event();
		}
		return;
	}

	Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		core->move(motion->get_position(), now, modifiers_of(motion));
	}
}
