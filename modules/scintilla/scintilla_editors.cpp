#include "scintilla_editors.h"

#include "scintilla_style.h"

#include "core/object/callable_mp.h"
#include "core/io/json.h"
#include "core/object/editor_language.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "editor/editor_string_names.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/item_list.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/split_container.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/text_file.h"

#include "Scintilla.h"

// The margin beside the line numbers where Godot puts its signal and override
// icons, or -1 for files that have none.
static int _connection_gutter(const CodeEdit *p_edit) {
	for (int i = 0; i < p_edit->get_gutter_count(); i++) {
		if (p_edit->get_gutter_name(i) == "connection_gutter") {
			return i;
		}
	}
	return -1;
}

static bool _is_word(char32_t p_char) {
	return p_char == '_' || is_ascii_alphanumeric_char(p_char) || p_char > 127;
}

// ---- the twin ----

void ScintillaTwin::attach(ScintillaHost *p_host, CodeTextEditor *p_code_editor, bool p_breakpoints) {
	host = p_host;
	code_editor = p_code_editor;
	te = code_editor->get_text_editor();
	breakpoints = p_breakpoints;

	view = memnew(ScintillaView);
	view->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	view->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	view->listener = this;
	if (breakpoints) {
		view->send(SCI_SETMOUSEDWELLTIME, 450); // a script: rest to read about a name
	}
	Node *parent = te->get_parent();
	parent->add_child(view);
	parent->move_child(view, te->get_index());
	te->hide();
	te->connect("lines_edited_from", callable_mp(this, &ScintillaTwin::_te_lines_edited));
	te->connect(SceneStringName(focus_entered), callable_mp(this, &ScintillaTwin::_te_focused));
}

// Godot gives the twin focus after menu actions and closing the find bar.
void ScintillaTwin::_te_focused() {
	view->grab_focus();
}

void ScintillaTwin::_te_lines_edited(int p_from, int p_to) {
	if (!mirroring) {
		te_edited = true;
	}
}

// Takes the twin's text as a freshly opened document.
void ScintillaTwin::load(const String &p_extension) {
	extension = p_extension;
	scintilla_set_lexer(view, extension);
	mirroring = true;
	const CharString text = te->get_text().utf8();
	view->send(SCI_CLEARALL);
	view->send(SCI_ADDTEXT, text.length(), (intptr_t)text.get_data());
	view->send(SCI_EMPTYUNDOBUFFER);
	view->send(SCI_SETSAVEPOINT);
	view->send(SCI_GOTOPOS, 0);
	mirroring = false;
	te_edited = false;
	te_caret = _te_caret_state();
	restyle();
	view->send(SCI_COLOURISE, 0, -1);
	_update_number_margin();
}

void ScintillaTwin::restyle() {
	if (!te || !view->is_inside_tree()) {
		return;
	}
	styled_size = te->get_theme_font_size(SceneStringName(font_size));
	scintilla_apply_style(view, te, extension);
	view->set_minimap_width(te->is_drawing_minimap() ? te->get_minimap_width() : 0);
	number_digits = 0;
	marker_hash = 0;
	_update_number_margin();
}

void ScintillaTwin::_update_number_margin() {
	const int digits = MAX(3, itos(view->send(SCI_GETLINECOUNT)).length());
	if (digits != number_digits) {
		number_digits = digits;
		const CharString sample = String("9").repeat(digits + 1).utf8();
		view->send(SCI_SETMARGINWIDTHN, MARGIN_NUMBERS, view->send(SCI_TEXTWIDTH, STYLE_LINENUMBER, (intptr_t)sample.get_data()));
	}
}

int ScintillaTwin::_position(int p_line, int p_column) const {
	const intptr_t start = view->send(SCI_POSITIONFROMLINE, p_line);
	const intptr_t end = view->send(SCI_GETLINEENDPOSITION, p_line);
	const intptr_t at = view->send(SCI_POSITIONRELATIVE, start, p_column);
	return (at < start || at > end || (p_column > 0 && at == 0)) ? end : at;
}

void ScintillaTwin::_line_column(int p_position, int &r_line, int &r_column) const {
	r_line = view->send(SCI_LINEFROMPOSITION, p_position);
	r_column = view->send(SCI_COUNTCHARACTERS, view->send(SCI_POSITIONFROMLINE, r_line), p_position);
}

Vector<int> ScintillaTwin::_te_caret_state() const {
	Vector<int> state = { te->get_caret_line(), te->get_caret_column() };
	if (te->has_selection()) {
		state.push_back(te->get_selection_origin_line());
		state.push_back(te->get_selection_origin_column());
	}
	return state;
}

// Both directions replace only the part that differs, so that the other side
// keeps its markers, folds and undo history.

void ScintillaTwin::_push_text() {
	const String ours = String::utf8((const char *)view->send(SCI_GETCHARACTERPOINTER), view->send(SCI_GETLENGTH));
	const String theirs = te->get_text();
	if (ours == theirs) {
		return;
	}
	const int old_length = theirs.length();
	const int new_length = ours.length();
	int prefix = 0;
	while (prefix < old_length && prefix < new_length && theirs[prefix] == ours[prefix]) {
		prefix++;
	}
	int suffix = 0;
	while (suffix < old_length - prefix && suffix < new_length - prefix && theirs[old_length - 1 - suffix] == ours[new_length - 1 - suffix]) {
		suffix++;
	}
	int line = 0, column = 0, from_line = 0, from_column = 0;
	for (int i = 0; i < old_length - suffix; i++) {
		if (i == prefix) {
			from_line = line;
			from_column = column;
		}
		if (theirs[i] == '\n') {
			line++;
			column = 0;
		} else {
			column++;
		}
	}
	if (prefix == old_length - suffix) {
		from_line = line;
		from_column = column;
	}
	mirroring = true;
	te->begin_complex_operation();
	if (old_length - suffix > prefix) {
		te->remove_text(from_line, from_column, line, column);
	}
	if (new_length - suffix > prefix) {
		te->insert_text(ours.substr(prefix, new_length - suffix - prefix), from_line, from_column);
	}
	te->end_complex_operation();
	mirroring = false;
	// Editing moved the twin's caret; that was us, not Godot.
	te_caret = _te_caret_state();
}

void ScintillaTwin::_pull_text() {
	te_edited = false;
	_language_changed();
	const CharString text = te->get_text().utf8();
	const char *theirs = text.get_data();
	const char *ours = (const char *)view->send(SCI_GETCHARACTERPOINTER);
	const int new_length = text.length();
	const int old_length = view->send(SCI_GETLENGTH);
	int prefix = 0;
	while (prefix < old_length && prefix < new_length && ours[prefix] == theirs[prefix]) {
		prefix++;
	}
	if (prefix == old_length && prefix == new_length) {
		return;
	}
	// Do not cut a UTF-8 character in half.
	while (prefix > 0 && ((theirs[prefix] & 0xc0) == 0x80 || (prefix < old_length && (ours[prefix] & 0xc0) == 0x80))) {
		prefix--;
	}
	int suffix = 0;
	while (suffix < old_length - prefix && suffix < new_length - prefix && ours[old_length - 1 - suffix] == theirs[new_length - 1 - suffix]) {
		suffix++;
	}
	while (suffix > 0 && (ours[old_length - suffix] & 0xc0) == 0x80) {
		suffix--;
	}
	mirroring = true;
	view->send(SCI_SETTARGETRANGE, prefix, old_length - suffix);
	view->send(SCI_REPLACETARGET, new_length - suffix - prefix, (intptr_t)(theirs + prefix));
	mirroring = false;
	_update_number_margin();
}

void ScintillaTwin::_push_caret() {
	const int caret = view->send(SCI_GETCURRENTPOS);
	const int anchor = view->send(SCI_GETANCHOR);
	int line, column;
	_line_column(caret, line, column);
	mirroring = true;
	if (anchor == caret) {
		te->deselect();
		te->set_caret_line(line, false, true, -1);
		te->set_caret_column(column, false);
	} else {
		int anchor_line, anchor_column;
		_line_column(anchor, anchor_line, anchor_column);
		te->select(anchor_line, anchor_column, line, column);
	}
	mirroring = false;
	te_caret = _te_caret_state();
}

void ScintillaTwin::_pull_caret() {
	te_caret = _te_caret_state();
	const int caret = _position(te_caret[0], te_caret[1]);
	const int anchor = te_caret.size() > 2 ? _position(te_caret[2], te_caret[3]) : caret;
	mirroring = true;
	view->send(SCI_ENSUREVISIBLE, te_caret[0]);
	view->send(SCI_SETSEL, anchor, caret);
	mirroring = false;
}

// Brings in whatever Godot did to the twin.
void ScintillaTwin::sync() {
	if (mirroring || !te) {
		return;
	}
	if (te_edited) {
		_pull_text();
		_pull_caret();
	} else if (_te_caret_state() != te_caret) {
		_pull_caret();
	}
}

void ScintillaTwin::view_process(double p_delta) {
	sync();
	_language_process();
	if (completion_wanted) {
		completion_wanted = false;
		_show_completion();
	}
	if (te->get_theme_font_size(SceneStringName(font_size)) != styled_size) {
		restyle();
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (now >= next_marker_check) {
		next_marker_check = now + 100;
		refresh_markers();
	}
}

void ScintillaTwin::refresh_markers() {
	LocalVector<int> marks; // line, marker
	auto add = [&](int p_line, int p_marker) {
		marks.push_back(p_line);
		marks.push_back(p_marker);
	};
	if (breakpoints) {
		for (int line : te->get_breakpointed_lines()) {
			add(line, MARKER_BREAKPOINT);
		}
	}
	for (int line : te->get_bookmarked_lines()) {
		add(line, MARKER_BOOKMARK);
	}
	for (int line : te->get_executing_lines()) {
		add(line, MARKER_EXECUTING);
	}
	for (const LspClient::Diagnostic &d : diagnostics) {
		if (d.severity == 1) {
			add(MIN(d.start_line, te->get_line_count() - 1), MARKER_ERROR);
		}
	}
	// Godot marks bad lines by painting the twin's line background.
	for (int line = 0; line < te->get_line_count(); line++) {
		if (te->get_line_background_color(line).a > 0) {
			add(line, MARKER_ERROR);
		}
	}
	const int gutter = _connection_gutter(te);
	const bool show_icons = gutter >= 0 && te->is_gutter_drawn(gutter);
	const int width = show_icons ? view->send(SCI_GETMARGINWIDTHN, MARGIN_SYMBOLS) : 0;
	if (view->send(SCI_GETMARGINWIDTHN, MARGIN_CONNECTIONS) != width) {
		view->send(SCI_SETMARGINWIDTHN, MARGIN_CONNECTIONS, width);
	}
	if (show_icons) {
		const Ref<Texture2D> override_icon = te->get_theme_icon(SNAME("MethodOverride"), EditorStringName(EditorIcons));
		const Ref<Texture2D> both_icon = te->get_theme_icon(SNAME("MethodOverrideAndSlot"), EditorStringName(EditorIcons));
		for (int line = 0; line < te->get_line_count(); line++) {
			const Ref<Texture2D> icon = te->get_line_gutter_icon(line, gutter);
			if (icon.is_valid()) {
				add(line, icon == override_icon ? MARKER_OVERRIDE : (icon == both_icon ? MARKER_OVERRIDE_SLOT : MARKER_SLOT));
			}
		}
	}
	const uint32_t hash = marks.is_empty() ? 1 : hash_murmur3_buffer(marks.ptr(), marks.size() * sizeof(int));
	if (hash == marker_hash) {
		return;
	}
	marker_hash = hash;
	view->send(SCI_MARKERDELETEALL, -1);
	for (uint32_t i = 0; i < marks.size(); i += 2) {
		view->send(SCI_MARKERADD, marks[i], marks[i + 1]);
	}
}

void ScintillaTwin::view_modified() {
	if (mirroring) {
		return;
	}
	_push_text();
	_update_number_margin();
	_language_changed();
}

void ScintillaTwin::view_selection_changed() {
	const intptr_t caret = view->send(SCI_GETCURRENTPOS);
	// Highlight the bracket next to the caret and its partner.
	intptr_t brace = -1;
	for (intptr_t at : { caret - 1, caret }) {
		const int c = at >= 0 ? view->send(SCI_GETCHARAT, at) : 0;
		if (c != 0 && strchr("()[]{}", c)) {
			brace = at;
			break;
		}
	}
	const intptr_t match = brace >= 0 ? view->send(SCI_BRACEMATCH, brace) : -1;
	if (brace >= 0 && match < 0) {
		view->send(SCI_BRACEBADLIGHT, brace);
	} else {
		view->send(SCI_BRACEHIGHLIGHT, brace, match);
	}
	if (!mirroring && !te_edited) {
		_push_caret();
	}
}

// Scintilla reports selection changes only when it repaints. Godot's shortcuts
// act on the twin right after a key, so bring its caret up to date now.
void ScintillaTwin::view_after_input() {
	if (!te_edited) {
		_push_caret();
	}
}

void ScintillaTwin::view_save_point_changed() {
	host->host_save_state_changed();
}

bool ScintillaTwin::is_modified() {
	sync();
	return view->send(SCI_GETMODIFY);
}

void ScintillaTwin::mark_saved() {
	sync();
	view->send(SCI_SETSAVEPOINT);
	if (language.server) {
		_language_flush();
		language.server->saved(language.path);
		language_file_saved(extension);
	}
}

void ScintillaTwin::view_char_added(int p_char) {
	const intptr_t caret = view->send(SCI_GETCURRENTPOS);
	const intptr_t line = view->send(SCI_LINEFROMPOSITION, caret);

	if (p_char == '\n' && line > 0) {
		// Keep the indentation, one step deeper after an opening line.
		int indent = view->send(SCI_GETLINEINDENTATION, line - 1);
		intptr_t last = view->send(SCI_GETLINEENDPOSITION, line - 1) - 1;
		const intptr_t first = view->send(SCI_POSITIONFROMLINE, line - 1);
		while (last >= first && (view->send(SCI_GETCHARAT, last) == ' ' || view->send(SCI_GETCHARAT, last) == '\t')) {
			last--;
		}
		const int tail = last >= first ? view->send(SCI_GETCHARAT, last) : 0;
		if (tail == '{' || tail == '(' || tail == '[' || (tail == ':' && (extension == "gd" || extension == "gdp" || extension == "py" || extension == "yaml" || extension == "yml"))) {
			indent += view->send(SCI_GETINDENT);
		}
		view->send(SCI_SETLINEINDENTATION, line, indent);
		view->send(SCI_GOTOPOS, view->send(SCI_GETLINEINDENTPOSITION, line));
	} else if (p_char < 128 && te->is_auto_brace_completion_enabled()) {
		const int next = view->send(SCI_GETCHARAT, caret);
		const bool quote = p_char == '"' || p_char == '\'';
		if (p_char != 0 && strchr(")]}\"'", p_char) && next == p_char) {
			// Typed over the closing character that was added for them.
			view->send(SCI_DELETERANGE, caret, 1);
		} else if ((p_char != 0 && strchr("([{", p_char) && !_is_word(next)) ||
				(p_char == '"' && !_is_word(next) && !_is_word(caret > 1 ? view->send(SCI_GETCHARAT, caret - 2) : 0))) {
			const char close[2] = { char(quote ? p_char : p_char == '(' ? ')'
											: p_char == '['			  ? ']'
																	  : '}'),
				0 };
			view->send(SCI_INSERTTEXT, caret, (intptr_t)close);
			view->send(SCI_SETEMPTYSELECTION, caret); // stay between the two
		}
	}
	if (language.server) {
		_language_typed(p_char);
		if (extension == "cs") {
			return; // Godot has no C# suggestions of its own
		}
	}
	if (!language.server && breakpoints && (p_char == '(' || p_char == ',' || (p_char == ')' && tip_kind == TIP_SIGNATURE))) {
		_show_call_hint();
	}
	// Ask once Scintilla has finished with the key.
	completion_wanted = bool(EDITOR_GET("text_editor/completion/code_complete_enabled"));
}

void ScintillaTwin::complete(bool p_forced) {
	sync();
	_push_caret();
	if (language.server && extension == "cs") {
		_language_complete(p_forced, 0);
		return;
	}
	te->cancel_code_completion();
	te->request_code_completion(p_forced);
	_show_completion();
}

// The suggestions are the twin's; only the list is drawn by Scintilla.
void ScintillaTwin::_show_completion() {
	server_list = false;
	if (te->get_code_completion_options().is_empty()) {
		_push_caret();
		te->cancel_code_completion();
		te->request_code_completion(false);
	}
	const TypedArray<Dictionary> options = te->get_code_completion_options();
	if (options.is_empty()) {
		view->send(SCI_AUTOCCANCEL);
		return;
	}
	PackedStringArray names;
	for (int i = 0; i < options.size(); i++) {
		names.push_back(String(Dictionary(options[i])["display_text"]).replace("\n", " "));
	}
	const intptr_t caret = view->send(SCI_GETCURRENTPOS);
	const intptr_t word = view->send(SCI_WORDSTARTPOSITION, caret, 1);
	const CharString list = String("\n").join(names).utf8();
	view->send(SCI_AUTOCSETSEPARATOR, '\n');
	view->send(SCI_AUTOCSETTYPESEPARATOR, 1);
	view->send(SCI_AUTOCSETORDER, SC_ORDER_CUSTOM);
	view->send(SCI_AUTOCSETAUTOHIDE, 0);
	view->send(SCI_AUTOCSETMAXHEIGHT, 10);
	view->send(SCI_AUTOCSHOW, caret - word, (intptr_t)list.get_data());
	// The list is a child of the view; give it Godot's icons and colours.
	for (int i = 0; i < view->get_child_count(true); i++) {
		ItemList *items = Object::cast_to<ItemList>(view->get_child(i, true));
		if (!items || items->is_queued_for_deletion()) {
			continue;
		}
		for (int j = 0; j < MIN(items->get_item_count(), options.size()); j++) {
			const Dictionary option = options[j];
			items->set_item_icon(j, option["icon"]);
			items->set_item_custom_fg_color(j, option["font_color"]);
		}
	}
}

void ScintillaTwin::view_completion_chosen(int p_index) {
	if (_choose_suggestion(p_index)) {
		return;
	}
	_push_caret();
	if (p_index >= 0 && p_index < te->get_code_completion_options().size()) {
		te->set_code_completion_selected_index(p_index);
		view->send(SCI_BEGINUNDOACTION);
		te->confirm_code_completion();
		sync();
		view->send(SCI_ENDUNDOACTION);
	}
	te->cancel_code_completion();
}

void ScintillaTwin::view_margin_clicked(int p_margin, int p_line) {
	if (p_margin == MARGIN_SYMBOLS && breakpoints) {
		sync();
		te->set_line_as_breakpoint(p_line, !te->is_line_breakpointed(p_line));
		refresh_markers();
	} else if (p_margin == MARGIN_CONNECTIONS) {
		sync();
		const int gutter = _connection_gutter(te);
		if (gutter >= 0) {
			te->emit_signal(SNAME("gutter_clicked"), p_line, gutter);
		}
	}
}

void ScintillaTwin::view_context_menu(const Point2 &p_position) {
	sync();
	host->host_context_menu(p_position);
}

void ScintillaTwin::view_symbol_clicked(int p_position) {
	const intptr_t from = view->send(SCI_WORDSTARTPOSITION, p_position, 1);
	const intptr_t to = view->send(SCI_WORDENDPOSITION, p_position, 1);
	if (to <= from) {
		return;
	}
	const String symbol = String::utf8((const char *)view->send(SCI_GETRANGEPOINTER, from, to - from), to - from);
	int line, column;
	_line_column(from, line, column);
	te->emit_signal(SNAME("symbol_lookup"), symbol, line, column);
}

// Dropping nodes and files into a script is Godot's handler on the twin. An
// infinite position tells it to use the caret, which we put under the mouse.
bool ScintillaTwin::view_can_drop(const Variant &p_data) const {
	return te->can_drop_data(Point2(Math::INF, Math::INF), p_data);
}

void ScintillaTwin::view_drop(const Point2 &p_position, const Variant &p_data) {
	sync();
	const intptr_t at = view->send(SCI_POSITIONFROMPOINT, (uintptr_t)p_position.x, (intptr_t)p_position.y);
	const bool on_selection = at >= view->send(SCI_GETSELECTIONSTART) && at < view->send(SCI_GETSELECTIONEND);
	if (!on_selection) {
		view->send(SCI_GOTOPOS, at);
	}
	_push_caret();
	view->send(SCI_BEGINUNDOACTION);
	te->drop_data(Point2(Math::INF, Math::INF), p_data);
	sync();
	view->send(SCI_ENDUNDOACTION);
	view->grab_focus();
}

void ScintillaTwin::view_zoom(int p_step) {
	const float factor = code_editor->get_zoom_factor() * (p_step > 0 ? 1.1f : 1.0f / 1.1f);
	code_editor->set_zoom_factor(factor);
	code_editor->emit_signal(SNAME("zoomed"), code_editor->get_zoom_factor());
}

void ScintillaTwin::show_caret(bool p_center) {
	sync();
	view->send(SCI_SCROLLCARET);
	if (p_center) {
		view->send(SCI_VERTICALCENTRECARET);
	}
}

void ScintillaTwin::set_first_visible_line(int p_line) {
	view->send(SCI_SETFIRSTVISIBLELINE, p_line);
}

int ScintillaTwin::get_first_visible_line() const {
	return view->send(SCI_GETFIRSTVISIBLELINE);
}

void ScintillaTwin::command(Command p_command) {
	sync();
	switch (p_command) {
		case UNDO:
			view->send(SCI_UNDO);
			break;
		case REDO:
			view->send(SCI_REDO);
			break;
		case CUT:
			view->send(SCI_CUT);
			break;
		case COPY:
			view->send(SCI_COPY);
			break;
		case PASTE:
			view->send(SCI_PASTE);
			break;
		case SELECT_ALL:
			view->send(SCI_SELECTALL);
			break;
		case TOGGLE_FOLD:
			view->send(SCI_TOGGLEFOLD, view->send(SCI_LINEFROMPOSITION, view->send(SCI_GETCURRENTPOS)));
			break;
		case FOLD_ALL:
			view->send(SCI_FOLDALL, SC_FOLDACTION_CONTRACT);
			break;
		case UNFOLD_ALL:
			view->send(SCI_FOLDALL, SC_FOLDACTION_EXPAND);
			break;
		case TOGGLE_WRAP:
			view->send(SCI_SETWRAPMODE, view->send(SCI_GETWRAPMODE) == SC_WRAP_NONE ? SC_WRAP_WORD : SC_WRAP_NONE);
			break;
		case COMPLETE:
			complete(true);
			break;
	}
	view->grab_focus();
}

// ---- the editors ----

// Both editor classes handle the same entries; the ids are protected, hence a macro.
#define SCINTILLA_COMMON_OPTIONS          \
	case EDIT_UNDO:                       \
		twin->command(ScintillaTwin::UNDO); \
		return true;                      \
	case EDIT_REDO:                       \
		twin->command(ScintillaTwin::REDO); \
		return true;                      \
	case EDIT_CUT:                        \
		twin->command(ScintillaTwin::CUT); \
		return true;                      \
	case EDIT_COPY:                       \
		twin->command(ScintillaTwin::COPY); \
		return true;                      \
	case EDIT_PASTE:                      \
		twin->command(ScintillaTwin::PASTE); \
		return true;                      \
	case EDIT_SELECT_ALL:                 \
		twin->command(ScintillaTwin::SELECT_ALL); \
		return true;                      \
	case EDIT_TOGGLE_FOLD_LINE:           \
		twin->command(ScintillaTwin::TOGGLE_FOLD); \
		return true;                      \
	case EDIT_FOLD_ALL_LINES:             \
		twin->command(ScintillaTwin::FOLD_ALL); \
		return true;                      \
	case EDIT_UNFOLD_ALL_LINES:           \
		twin->command(ScintillaTwin::UNFOLD_ALL); \
		return true;                      \
	case EDIT_TOGGLE_WORD_WRAP:           \
		twin->command(ScintillaTwin::TOGGLE_WRAP); \
		return true;

#define SCINTILLA_SHARED_METHODS(Editor, Base)                               \
	void Editor::host_save_state_changed() {                                 \
		if (edited_res.is_valid()) {                                         \
			_saved_update();                                                 \
		}                                                                    \
	}                                                                        \
	void Editor::host_context_menu(const Point2 &p_position) {               \
		const Point2 at = twin->view->get_global_position() - get_global_position() + p_position; \
		_make_context_menu(code_editor->get_text_editor()->has_selection(), false, at); \
	}                                                                        \
	bool Editor::is_unsaved() {                                              \
		return edited_res.is_valid() && (edited_res->get_path().is_empty() || twin->is_modified()); \
	}                                                                        \
	void Editor::tag_saved_version() {                                       \
		twin->mark_saved();                                                  \
		Base::tag_saved_version();                                           \
	}                                                                        \
	void Editor::reload_text() {                                             \
		Base::reload_text();                                                 \
		twin->mark_saved();                                                  \
	}                                                                        \
	void Editor::update_settings() {                                         \
		Base::update_settings();                                             \
		if (twin) {                                                          \
			twin->restyle();                                                 \
		}                                                                    \
	}                                                                        \
	void Editor::goto_line(int p_line, int p_column) {                       \
		Base::goto_line(p_line, p_column);                                   \
		twin->show_caret(false);                                             \
	}                                                                        \
	void Editor::goto_line_without_history(int p_line, int p_column) {       \
		Base::goto_line_without_history(p_line, p_column);                   \
		twin->show_caret(false);                                             \
	}                                                                        \
	void Editor::goto_line_selection(int p_line, int p_begin, int p_end) {   \
		Base::goto_line_selection(p_line, p_begin, p_end);                   \
		twin->show_caret(false);                                             \
	}                                                                        \
	void Editor::goto_line_centered(int p_line, int p_column) {              \
		Base::goto_line_centered(p_line, p_column);                          \
		twin->show_caret(true);                                              \
	}                                                                        \
	void Editor::goto_line_and_center_if_necessary(int p_line, int p_column) { \
		Base::goto_line_and_center_if_necessary(p_line, p_column);           \
		twin->show_caret(true);                                              \
	}                                                                        \
	Variant Editor::get_edit_state() {                                       \
		Dictionary state = Base::get_edit_state();                           \
		state["scroll_position"] = twin->get_first_visible_line();           \
		return state;                                                        \
	}                                                                        \
	void Editor::set_edit_state(const Variant &p_state, bool p_grab_focus) { \
		Base::set_edit_state(p_state, p_grab_focus);                         \
		twin->sync();                                                        \
		const Dictionary state = p_state;                                    \
		twin->set_first_visible_line(state.get("scroll_position", 0));       \
	}                                                                        \
	Editor::~Editor() {                                                      \
		memdelete(twin);                                                     \
	}

SCINTILLA_SHARED_METHODS(ScintillaScriptEditor, ScriptTextEditor)
SCINTILLA_SHARED_METHODS(ScintillaTextEditor, TextEditor)

ScintillaScriptEditor::ScintillaScriptEditor() {
	twin = memnew(ScintillaTwin);
	twin->attach(this, code_editor, true);
	for (int i = 0; i < editor_box->get_child_count(true); i++) {
		RichTextLabel *label = Object::cast_to<RichTextLabel>(editor_box->get_child(i, true));
		if (label && label != warnings_panel) {
			server_errors = label;
		}
	}
}

void ScintillaScriptEditor::host_diagnostics_changed() {
	code_editor->validate_script();
}

void ScintillaScriptEditor::host_hover(int p_line, int p_column) {
	const Ref<Script> script = edited_res;
	if (script.is_valid() && script->get_language()->get_editor_language()) {
		_show_symbol_tooltip(code_editor->get_text_editor()->get_lookup_word(p_line, p_column), p_line, p_column, false);
	}
}

// The node of the open scene that has the script, which hints about node paths
// and exported properties are read from.
static Node *_node_with_script(Node *p_root, Node *p_current, const Ref<Script> &p_script) {
	if (p_current->get_owner() != p_root && p_current != p_root) {
		return nullptr;
	}
	if (Ref<Script>(p_current->get_script()) == p_script) {
		return p_current;
	}
	for (int i = 0; i < p_current->get_child_count(); i++) {
		Node *found = _node_with_script(p_root, p_current->get_child(i), p_script);
		if (found) {
			return found;
		}
	}
	return nullptr;
}

String ScintillaScriptEditor::host_call_hint() {
	const Ref<Script> script = edited_res;
	if (script.is_null() || !script->get_language()->get_editor_language()) {
		return String();
	}
	Node *base = get_tree()->get_edited_scene_root();
	if (base) {
		base = _node_with_script(base, base, script);
	}
	List<EditorLanguage::CompletionOption> options;
	bool force = false;
	String hint;
	const String code = code_editor->get_text_editor()->get_text_for_code_completion();
	if (script->get_language()->get_editor_language()->complete_code(code, script->get_path(), base, &options, force, hint) != OK) {
		return String();
	}
	return hint;
}

// Godot's own check runs first; a language server's findings go on top of it in
// the same places: the status line, the counts and the lists.
void ScintillaScriptEditor::_validate_script() {
	ScriptTextEditor::_validate_script();
	if (!twin->has_language_server()) {
		return;
	}
	Vector<LspClient::Diagnostic> found_errors;
	Vector<LspClient::Diagnostic> found_warnings;
	for (const LspClient::Diagnostic &d : twin->get_diagnostics()) {
		(d.severity == 1 ? found_errors : found_warnings).push_back(d);
	}

	if (found_errors.is_empty()) {
		code_editor->set_error("");
	} else {
		const Point2i at = twin->diagnostic_start(found_errors[0]);
		code_editor->set_error_pos(at.y, at.x);
		code_editor->set_error(vformat("Error at (%d, %d): %s", at.y + 1, at.x + 1, found_errors[0].message.replace("[", "[lb]")));
	}
	code_editor->set_error_count(found_errors.size());

	auto fill = [&](RichTextLabel *p_list, const Vector<LspClient::Diagnostic> &p_found, const StringName &p_color) {
		p_list->push_table(2);
		for (const LspClient::Diagnostic &d : p_found) {
			p_list->push_cell();
			p_list->push_meta(d.start_line);
			p_list->push_color(p_list->get_theme_color(p_color, EditorStringName(Editor)));
			p_list->add_text(vformat("Line %d:", d.start_line + 1));
			p_list->pop(); // color
			p_list->pop(); // meta
			p_list->pop(); // cell
			p_list->push_cell();
			p_list->add_text(d.message);
			p_list->pop(); // cell
		}
		p_list->pop(); // table
	};
	if (server_errors) {
		server_errors->clear();
		fill(server_errors, found_errors, SNAME("error_color"));
	}
	if (!found_warnings.is_empty()) {
		code_editor->set_warning_count(found_warnings.size());
		warnings_panel->clear();
		fill(warnings_panel, found_warnings, SNAME("warning_color"));
	}
}

void ScintillaScriptEditor::set_edited_resource(const Ref<Resource> &p_res) {
	ScriptTextEditor::set_edited_resource(p_res);
	String extension = p_res->get_path().get_extension();
	const Ref<Script> script = p_res;
	if (extension.is_empty() || p_res->get_path().contains("::")) {
		// Built-in scripts have no file of their own.
		extension = script.is_valid() ? script->get_language()->get_extension() : String("gd");
	}
	twin->load(extension);
	if (!p_res->get_path().contains("::")) {
		twin->connect_language(p_res->get_path());
	}
}

void ScintillaScriptEditor::set_breakpoint(int p_line, bool p_enabled) {
	ScriptTextEditor::set_breakpoint(p_line, p_enabled);
	twin->refresh_markers();
}

void ScintillaScriptEditor::set_executing_line(int p_line) {
	ScriptTextEditor::set_executing_line(p_line);
	twin->refresh_markers();
}

void ScintillaScriptEditor::clear_executing_line() {
	ScriptTextEditor::clear_executing_line();
	twin->refresh_markers();
}

bool ScintillaScriptEditor::_edit_option(int p_op) {
	switch (p_op) {
		SCINTILLA_COMMON_OPTIONS
		case EDIT_COMPLETE:
			twin->command(ScintillaTwin::COMPLETE);
			return true;
		default:
			break;
	}
	twin->sync();
	const bool handled = ScriptTextEditor::_edit_option(p_op);
	twin->sync();
	return handled;
}

ScintillaTextEditor::ScintillaTextEditor() {
	twin = memnew(ScintillaTwin);
	twin->attach(this, code_editor, false);
}

void ScintillaTextEditor::set_edited_resource(const Ref<Resource> &p_res) {
	TextEditor::set_edited_resource(p_res);
	twin->load(p_res->get_path().get_extension());
}

bool ScintillaTextEditor::_edit_option(int p_op) {
	switch (p_op) {
		SCINTILLA_COMMON_OPTIONS
		default:
			break;
	}
	twin->sync();
	const bool handled = TextEditor::_edit_option(p_op);
	twin->sync();
	return handled;
}

// ---- registration ----

ScriptEditorBase *ScintillaScriptEditor::create(const Ref<Resource> &p_resource) {
	const Ref<Script> script = p_resource;
	if (script.is_null() || !bool(EDITOR_GET("text_editor/scintilla/enabled"))) {
		return nullptr; // Godot's editor takes it
	}
	return memnew(ScintillaScriptEditor);
}

ScriptEditorBase *ScintillaTextEditor::create(const Ref<Resource> &p_resource) {
	const bool text = Object::cast_to<TextFile>(*p_resource) || Object::cast_to<JSON>(*p_resource);
	if (!text || !bool(EDITOR_GET("text_editor/scintilla/enabled"))) {
		return nullptr;
	}
	return memnew(ScintillaTextEditor);
}

void ScintillaEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE:
			set_process(true);
			break;
		case NOTIFICATION_PROCESS:
			poll_language_servers();
			break;
	}
}

ScintillaEditorPlugin::ScintillaEditorPlugin() {
	EDITOR_DEF_BASIC("text_editor/scintilla/enabled", true);
	EDITOR_DEF_BASIC("text_editor/scintilla/language_servers", true);
	// The last one registered is asked first, and this plugin loads after Godot's.
	ScriptEditor::register_create_script_editor_function(ScintillaScriptEditor::create);
	ScriptEditor::register_create_script_editor_function(ScintillaTextEditor::create);
}
