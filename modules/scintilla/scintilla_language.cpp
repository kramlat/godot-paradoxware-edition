// The parts of ScintillaTwin that talk to a language server: keeping its copy of
// the script current, completion, diagnostics, hover text and parameter hints.
#include "scintilla_editors.h"

#include "core/os/os.h"
#include "editor/editor_string_names.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"

#include "Scintilla.h"
#include "SciLexer.h"

// Indicators 0 to 7 belong to lexers.
static const int INDICATOR_ERROR = 8;
static const int INDICATOR_WARNING = 9;

static String _text_of(const ScintillaView *p_view) {
	return String::utf8((const char *)p_view->send(SCI_GETCHARACTERPOINTER), p_view->send(SCI_GETLENGTH));
}

static String _range_of(const ScintillaView *p_view, int p_from, int p_to) {
	if (p_to <= p_from) {
		return String();
	}
	return String::utf8((const char *)p_view->send(SCI_GETRANGEPOINTER, p_from, p_to - p_from), p_to - p_from);
}

// ---- keeping the server's copy ----

void ScintillaTwin::connect_language(const String &p_res_path) {
	if (language.server) {
		language.server->close(language.path);
	}
	language = LanguageDocument();
	diagnostics.clear();
	diagnostics_seen = 0;
	if (extension != "cs" && extension != "blood") {
		return;
	}
	language = language_document(p_res_path, extension);
	if (!language.server) {
		return;
	}
	language.server->open(language.path, language.language, _text_of(view));
	view->send(SCI_SETMOUSEDWELLTIME, 450);
}

ScintillaTwin::~ScintillaTwin() {
	// The view is already gone here; only the server needs telling.
	if (language.server) {
		language.server->forget(completion_request);
		language.server->forget(signature_request);
		language.server->forget(hover_request);
		language.server->close(language.path);
	}
}

void ScintillaTwin::_language_changed() {
	language_dirty = true;
	language_dirty_at = OS::get_singleton()->get_ticks_msec();
}

void ScintillaTwin::_language_flush() {
	if (language.server && language_dirty) {
		language_dirty = false;
		language.server->change(language.path, _text_of(view));
	}
}

// Positions on the wire are a line and a count of UTF-16 units.

int ScintillaTwin::_request_at(const String &p_method, int p_position, const Dictionary &p_extra) {
	_language_flush();
	const int line = view->send(SCI_LINEFROMPOSITION, p_position);
	const String before = _range_of(view, view->send(SCI_POSITIONFROMLINE, line), p_position);
	int character = 0;
	for (int i = 0; i < before.length(); i++) {
		character += before[i] >= 0x10000 ? 2 : 1;
	}
	return language.server->request_at(p_method, language.path, line, character, p_extra);
}

int ScintillaTwin::_lsp_position(int p_line, int p_character) const {
	const int last = view->send(SCI_GETLINECOUNT) - 1;
	if (p_line > last) {
		return view->send(SCI_GETLENGTH);
	}
	const String line = _range_of(view, view->send(SCI_POSITIONFROMLINE, p_line), view->send(SCI_GETLINEENDPOSITION, p_line));
	int column = 0;
	for (int units = 0; column < line.length() && units < p_character; column++) {
		units += line[column] >= 0x10000 ? 2 : 1;
	}
	return _position(p_line, column);
}

Point2i ScintillaTwin::diagnostic_start(const LspClient::Diagnostic &p_diagnostic) const {
	int line, column;
	_line_column(_lsp_position(p_diagnostic.start_line, p_diagnostic.start_character), line, column);
	return Point2i(column, line);
}

// ---- once a frame ----

void ScintillaTwin::_language_process() {
	if (tip_kind == TIP_SIGNATURE && view->send(SCI_LINEFROMPOSITION, view->send(SCI_GETCURRENTPOS)) != tip_line) {
		_hide_tip();
	}
	if (!language.server) {
		return;
	}
	if (language_dirty && OS::get_singleton()->get_ticks_msec() - language_dirty_at > 300) {
		_language_flush();
	}
	if (language.server->get_diagnostics_version(language.path) != diagnostics_seen) {
		diagnostics_seen = language.server->get_diagnostics_version(language.path);
		diagnostics = language.server->get_diagnostics(language.path);
		_apply_diagnostics();
	}
	Variant result;
	if (completion_request && language.server->take_response(completion_request, result)) {
		completion_request = 0;
		_receive_suggestions(result);
	}
	if (signature_request && language.server->take_response(signature_request, result)) {
		signature_request = 0;
		_receive_signature(result);
	}
	if (hover_request && language.server->take_response(hover_request, result)) {
		hover_request = 0;
		_receive_hover(result);
	}
}

void ScintillaTwin::_apply_diagnostics() {
	const Color colors[2] = {
		te->get_theme_color(SNAME("error_color"), EditorStringName(Editor)),
		te->get_theme_color(SNAME("warning_color"), EditorStringName(Editor)),
	};
	const int length = view->send(SCI_GETLENGTH);
	for (int i = 0; i < 2; i++) {
		const int indicator = INDICATOR_ERROR + i;
		const Color &c = colors[i];
		view->send(SCI_INDICSETSTYLE, indicator, INDIC_SQUIGGLE);
		// Scintilla writes colours as 0xBBGGRR.
		view->send(SCI_INDICSETFORE, indicator, (c.get_b8() << 16) | (c.get_g8() << 8) | c.get_r8());
		view->send(SCI_SETINDICATORCURRENT, indicator);
		view->send(SCI_INDICATORCLEARRANGE, 0, length);
	}
	for (const LspClient::Diagnostic &d : diagnostics) {
		int from = _lsp_position(d.start_line, d.start_character);
		int to = _lsp_position(d.end_line, d.end_character);
		if (to <= from) {
			// Nothing to draw under an empty range, so take a neighbour.
			to = view->send(SCI_POSITIONAFTER, from);
			if (to <= from || view->send(SCI_GETCHARAT, from) == '\n') {
				from = view->send(SCI_POSITIONBEFORE, from);
				to = view->send(SCI_POSITIONAFTER, from);
			}
		}
		view->send(SCI_SETINDICATORCURRENT, d.severity == 1 ? INDICATOR_ERROR : INDICATOR_WARNING);
		view->send(SCI_INDICATORFILLRANGE, from, to - from);
	}
	marker_hash = 0;
	refresh_markers();
	host->host_diagnostics_changed();
}

// ---- completion ----

bool ScintillaTwin::_in_comment_or_string(int p_position) const {
	if (p_position <= 0) {
		return false;
	}
	view->send(SCI_COLOURISE, view->send(SCI_GETENDSTYLED), p_position);
	const int style = view->send(SCI_GETSTYLEAT, p_position - 1);
	if (style == SCE_C_STRING || style == SCE_C_VERBATIM || style == SCE_C_STRINGEOL) {
		// Inside the braces of an interpolated string it is code again.
		const int line = view->send(SCI_LINEFROMPOSITION, p_position);
		const String before = _range_of(view, view->send(SCI_POSITIONFROMLINE, line), p_position);
		const int quote = before.rfind("$\"");
		if (quote >= 0 && before.substr(quote).count("{") > before.substr(quote).count("}")) {
			return false;
		}
	}
	return style == SCE_C_COMMENT || style == SCE_C_COMMENTLINE || style == SCE_C_COMMENTDOC || style == SCE_C_COMMENTLINEDOC ||
			style == SCE_C_STRING || style == SCE_C_CHARACTER || style == SCE_C_VERBATIM || style == SCE_C_STRINGEOL;
}

void ScintillaTwin::_language_typed(int p_char) {
	if (extension != "cs") {
		return; // the Blood server offers neither completion nor signatures
	}
	if (p_char == '(' || p_char == ',' || (p_char == ')' && tip_kind == TIP_SIGNATURE)) {
		language.server->forget(signature_request);
		const int caret = view->send(SCI_GETCURRENTPOS);
		tip_line = view->send(SCI_LINEFROMPOSITION, caret);
		signature_request = _request_at("textDocument/signatureHelp", caret);
	}
	if (!bool(EDITOR_GET("text_editor/completion/code_complete_enabled"))) {
		return;
	}
	const bool word = p_char == '_' || p_char > 127 || (p_char >= 0 && is_ascii_alphanumeric_char(p_char));
	if (word || p_char == '.') {
		_language_complete(false, p_char == '.' ? '.' : 0);
	} else {
		view->send(SCI_AUTOCCANCEL);
		suggestions_word = -1;
	}
}

void ScintillaTwin::_language_complete(bool p_forced, int p_trigger) {
	const int caret = view->send(SCI_GETCURRENTPOS);
	const int word = view->send(SCI_WORDSTARTPOSITION, caret, 1);
	if (!p_forced) {
		if (word == caret && p_trigger == 0) {
			return;
		}
		const int first = view->send(SCI_GETCHARAT, word);
		if ((word < caret && first >= '0' && first <= '9') || _in_comment_or_string(caret)) {
			return;
		}
		// The same word as last time: narrow down what we already have, at once.
		// A server that calls its list incomplete is asked again as well, and the
		// old list stays usable until the new one arrives.
		if (p_trigger == 0 && word == suggestions_word) {
			_show_suggestions();
			if (!suggestions_incomplete) {
				return;
			}
		}
		if (p_trigger == 0 && completion_request && word == completion_word) {
			return;
		}
	}
	language.server->forget(completion_request);
	if (word != suggestions_word || p_trigger) {
		suggestions_word = -1;
	}
	completion_word = word;
	Dictionary context;
	context["triggerKind"] = p_trigger ? 2 : 1;
	if (p_trigger) {
		context["triggerCharacter"] = String::chr(p_trigger);
	}
	Dictionary extra;
	extra["context"] = context;
	completion_request = _request_at("textDocument/completion", caret, extra);
}

void ScintillaTwin::_receive_suggestions(const Variant &p_result) {
	suggestions.clear();
	suggestions_incomplete = false;
	Array items;
	if (p_result.get_type() == Variant::ARRAY) {
		items = p_result;
	} else if (p_result.get_type() == Variant::DICTIONARY) {
		const Dictionary list = p_result;
		items = list.get("items", Array());
		suggestions_incomplete = list.get("isIncomplete", false);
	}
	for (int i = 0; i < items.size(); i++) {
		const Dictionary item = items[i];
		Suggestion s;
		s.label = String(item.get("label", "")).replace("\n", " ");
		s.insert = item.get("insertText", s.label);
		if (item.has("textEdit")) {
			s.insert = Dictionary(item["textEdit"]).get("newText", s.insert);
		}
		s.filter = item.get("filterText", s.label);
		s.sort = item.get("sortText", s.label);
		s.kind = item.get("kind", 0);
		suggestions.push_back(s);
	}
	const int caret = view->send(SCI_GETCURRENTPOS);
	if (view->send(SCI_WORDSTARTPOSITION, caret, 1) == completion_word) {
		suggestions_word = completion_word;
		_show_suggestions();
	}
}

void ScintillaTwin::_show_suggestions() {
	const int caret = view->send(SCI_GETCURRENTPOS);
	const String prefix = _range_of(view, suggestions_word, caret);

	// Best first: the typed letters as written, then in any case, then spread
	// through a name that starts with the same letter ("gp" for GetPosition).
	struct Match {
		int rank;
		String sort;
		uint32_t index;
		bool operator<(const Match &p_other) const {
			return rank != p_other.rank ? rank < p_other.rank : sort < p_other.sort;
		}
	};
	LocalVector<Match> matches;
	for (uint32_t i = 0; i < suggestions.size(); i++) {
		const String &name = suggestions[i].filter;
		int rank;
		if (prefix.is_empty() || name.begins_with(prefix)) {
			rank = 0;
		} else if (name.to_lower().begins_with(prefix.to_lower())) {
			rank = 1;
		} else if (name.substr(0, 1).nocasecmp_to(prefix.substr(0, 1)) == 0 && prefix.is_subsequence_ofn(name)) {
			rank = 2;
		} else {
			continue;
		}
		matches.push_back({ rank, suggestions[i].sort, i });
	}
	matches.sort();
	if (matches.is_empty() || (matches.size() == 1 && suggestions[matches[0].index].insert == prefix)) {
		view->send(SCI_AUTOCCANCEL);
		return;
	}

	shown.clear();
	PackedStringArray names;
	for (uint32_t i = 0; i < matches.size() && i < 300; i++) {
		shown.push_back(matches[i].index);
		names.push_back(suggestions[matches[i].index].label);
	}
	const CharString list = String("\n").join(names).utf8();
	server_list = true;
	view->send(SCI_AUTOCSETSEPARATOR, '\n');
	view->send(SCI_AUTOCSETTYPESEPARATOR, 1);
	view->send(SCI_AUTOCSETORDER, SC_ORDER_CUSTOM);
	view->send(SCI_AUTOCSETAUTOHIDE, 0);
	view->send(SCI_AUTOCSETIGNORECASE, 1);
	view->send(SCI_AUTOCSETMAXHEIGHT, 10);
	view->send(SCI_AUTOCSHOW, caret - suggestions_word, (intptr_t)list.get_data());

	// Godot's icons for the protocol's kinds of symbol.
	for (int i = 0; i < view->get_child_count(true); i++) {
		ItemList *widget = Object::cast_to<ItemList>(view->get_child(i, true));
		if (!widget || widget->is_queued_for_deletion()) {
			continue;
		}
		for (uint32_t j = 0; j < MIN(uint32_t(widget->get_item_count()), shown.size()); j++) {
			const char *icon = nullptr;
			switch (suggestions[shown[j]].kind) {
				case 2: // method
				case 3: // function
				case 4: // constructor
					icon = "MemberMethod";
					break;
				case 5: // field
				case 10: // property
					icon = "MemberProperty";
					break;
				case 23: // event
					icon = "MemberSignal";
					break;
				case 20: // enum member
				case 21: // constant
					icon = "MemberConstant";
					break;
				case 7: // class
				case 8: // interface
				case 22: // struct
					icon = "Object";
					break;
				case 13: // enum
					icon = "Enum";
					break;
				case 6: // variable
					icon = "Variant";
					break;
			}
			if (icon) {
				widget->set_item_icon(j, te->get_theme_icon(StringName(icon), EditorStringName(EditorIcons)));
			}
		}
	}
}

bool ScintillaTwin::_choose_suggestion(int p_index) {
	if (!server_list) {
		return false;
	}
	server_list = false;
	const int caret = view->send(SCI_GETCURRENTPOS);
	if (p_index < 0 || uint32_t(p_index) >= shown.size() || suggestions_word < 0 || suggestions_word > caret) {
		return true;
	}
	const CharString text = suggestions[shown[p_index]].insert.utf8();
	view->send(SCI_BEGINUNDOACTION);
	view->send(SCI_SETTARGETRANGE, suggestions_word, caret);
	view->send(SCI_REPLACETARGET, text.length(), (intptr_t)text.get_data());
	view->send(SCI_GOTOPOS, suggestions_word + text.length());
	view->send(SCI_ENDUNDOACTION);
	suggestions_word = -1;
	_push_caret();
	return true;
}

// ---- hover text and parameter hints ----

void ScintillaTwin::view_before_input() {
	sync();
	if (tip_kind == TIP_HOVER) {
		_hide_tip();
	}
}

void ScintillaTwin::view_dwell_start(int p_position) {
	if (tip_kind == TIP_SIGNATURE || p_position < 0) {
		return;
	}
	if (!language.server) {
		sync();
		int line, column;
		_line_column(p_position, line, column);
		host->host_hover(line, column);
		return;
	}
	// What is wrong here matters more than what the name is.
	PackedStringArray problems;
	for (const LspClient::Diagnostic &d : diagnostics) {
		const int from = _lsp_position(d.start_line, d.start_character);
		const int to = MAX(_lsp_position(d.end_line, d.end_character), from + 1);
		if (p_position >= from && p_position < to) {
			problems.push_back(d.message);
		}
	}
	if (!problems.is_empty()) {
		_show_tip(TIP_HOVER, String("\n").join(problems), p_position);
		return;
	}
	if (view->send(SCI_WORDENDPOSITION, p_position, 1) > view->send(SCI_WORDSTARTPOSITION, p_position, 1)) {
		language.server->forget(hover_request);
		hover_position = p_position;
		hover_request = _request_at("textDocument/hover", p_position);
	}
}

void ScintillaTwin::view_dwell_end() {
	hover_position = -1;
	if (tip_kind == TIP_HOVER) {
		_hide_tip();
	}
}

// Servers answer in Markdown; the tip shows plain text.
static String _plain(const Variant &p_contents) {
	if (p_contents.get_type() == Variant::ARRAY) {
		PackedStringArray parts;
		const Array all = p_contents;
		for (int i = 0; i < all.size(); i++) {
			parts.push_back(_plain(all[i]));
		}
		return String("\n").join(parts);
	}
	const String text = p_contents.get_type() == Variant::DICTIONARY ? String(Dictionary(p_contents).get("value", "")) : String(p_contents);
	PackedStringArray lines;
	for (const String &line : text.split("\n")) {
		if (line.begins_with("```") || line.strip_edges() == "---") {
			continue;
		}
		String plain = line.replace("**", "").replace("`", "").replace("&nbsp;", " ");
		for (const char *mark : { "\\", "<", ">", "[", "]", "(", ")", "_", "*", ".", "#", "-", "+", "!" }) {
			plain = plain.replace(String("\\") + mark, mark);
		}
		if (!plain.strip_edges().is_empty()) {
			lines.push_back(plain);
		}
	}
	return String("\n").join(lines);
}

void ScintillaTwin::_receive_hover(const Variant &p_result) {
	if (hover_position < 0 || tip_kind == TIP_SIGNATURE || p_result.get_type() != Variant::DICTIONARY) {
		return;
	}
	const String text = _plain(Dictionary(p_result).get("contents", ""));
	if (!text.is_empty()) {
		_show_tip(TIP_HOVER, text, hover_position);
	}
}

void ScintillaTwin::_receive_signature(const Variant &p_result) {
	const Dictionary help = p_result.get_type() == Variant::DICTIONARY ? Dictionary(p_result) : Dictionary();
	const Array signatures = help.get("signatures", Array());
	if (signatures.is_empty()) {
		if (tip_kind == TIP_SIGNATURE) {
			_hide_tip();
		}
		return;
	}
	const int active = CLAMP(int(help.get("activeSignature", 0)), 0, signatures.size() - 1);
	const Dictionary signature = signatures[active];
	const String label = signature.get("label", "");
	String text = label;
	if (signatures.size() > 1) {
		text += vformat("    (%d of %d)", active + 1, signatures.size());
	}
	const Array parameters = signature.get("parameters", Array());
	const int current = signature.get("activeParameter", help.get("activeParameter", 0));
	if (current >= 0 && current < parameters.size()) {
		const Dictionary parameter = parameters[current];
		const Variant name = parameter.get("label", "");
		String written = name;
		if (name.get_type() == Variant::ARRAY) { // a range inside the label
			const Array range = name;
			written = label.substr(int(range[0]), int(range[1]) - int(range[0]));
		}
		text += "\n" + String::chr(0x25b8) + " " + written;
		const String about = _plain(parameter.get("documentation", ""));
		if (!about.is_empty()) {
			text += ": " + about;
		}
	}
	_show_tip(TIP_SIGNATURE, text, view->send(SCI_GETCURRENTPOS));
}

// Whether a bracket opened on this line is still open at the caret.
bool ScintillaTwin::_inside_brackets() const {
	const int caret = view->send(SCI_GETCURRENTPOS);
	const String before = _range_of(view, view->send(SCI_POSITIONFROMLINE, view->send(SCI_LINEFROMPOSITION, caret)), caret);
	int open = 0;
	char32_t quote = 0;
	for (int i = 0; i < before.length(); i++) {
		const char32_t c = before[i];
		if (quote) {
			if (c == '\\') {
				i++;
			} else if (c == quote) {
				quote = 0;
			}
		} else if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '(') {
			open++;
		} else if (c == ')') {
			open--;
		}
	}
	// A line that closes more than it opens ends a call from further up.
	return open > 0;
}

// Godot's hint marks the argument being typed with U+FFFF on either side.
void ScintillaTwin::_show_call_hint() {
	_push_caret();
	// After a closing bracket there may be no call left to be inside of.
	const String hint = _inside_brackets() ? host->host_call_hint() : String();
	if (hint.is_empty()) {
		if (tip_kind == TIP_SIGNATURE) {
			_hide_tip();
		}
		return;
	}
	const int from = hint.find_char(0xFFFF);
	const int to = from < 0 ? -1 : hint.find_char(0xFFFF, from + 1);
	String text = hint.replace(String::chr(0xFFFF), "");
	if (to > from + 1) {
		text += "\n" + String::chr(0x25b8) + " " + hint.substr(from + 1, to - from - 1);
	}
	const int caret = view->send(SCI_GETCURRENTPOS);
	tip_line = view->send(SCI_LINEFROMPOSITION, caret);
	_show_tip(TIP_SIGNATURE, text, caret);
}

// Breaks long lines at spaces and drops what would not fit on a screen.
static String _wrapped(const String &p_text) {
	PackedStringArray lines;
	for (String line : p_text.split("\n")) {
		while (line.length() > 90 && lines.size() < 16) {
			int at = line.rfind_char(' ', 90);
			if (at <= 0) {
				at = 90;
			}
			lines.push_back(line.substr(0, at));
			line = line.substr(at).strip_edges(true, false);
		}
		if (lines.size() >= 16) {
			lines.push_back(String::chr(0x2026));
			break;
		}
		lines.push_back(line);
	}
	return String("\n").join(lines);
}

void ScintillaTwin::_show_tip(TipKind p_kind, const String &p_text, int p_position) {
	if (!tip) {
		tip = memnew(PanelContainer);
		tip->set_theme_type_variation("TooltipPanel");
		tip->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		tip_label = memnew(Label);
		tip_label->set_theme_type_variation("TooltipLabel");
		tip_label->set_auto_translate_mode(Node::AUTO_TRANSLATE_MODE_DISABLED);
		tip->add_child(tip_label);
		view->add_child(tip, false, Node::INTERNAL_MODE_BACK);
	}
	tip_kind = p_kind;
	tip_label->set_text(_wrapped(p_text));
	tip->show();
	tip->reset_size();

	const Size2 size = tip->get_combined_minimum_size();
	const float x = view->send(SCI_POINTXFROMPOSITION, 0, p_position);
	const float y = view->send(SCI_POINTYFROMPOSITION, 0, p_position);
	const float line = view->send(SCI_TEXTHEIGHT, view->send(SCI_LINEFROMPOSITION, p_position));
	// Hints sit above the line, out of the completion list's way; hover text below.
	float top = p_kind == TIP_SIGNATURE ? y - size.y : y + line;
	if (top < 0) {
		top = y + line;
	} else if (top + size.y > view->get_size().y) {
		top = y - size.y;
	}
	tip->set_position(Point2(CLAMP(x, 0.0f, MAX(0.0f, view->get_size().x - size.x)), MAX(0.0f, top)));
}

void ScintillaTwin::_hide_tip() {
	tip_kind = TIP_NONE;
	if (tip) {
		tip->hide();
	}
}
