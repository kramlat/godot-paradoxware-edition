// Godot's script and text editors with Scintilla as the thing you type into.
//
// Godot's own CodeEdit stays in each editor, hidden, as a twin of the Scintilla
// document. Saving, find and replace, breakpoints, the debugger, validation and
// completion keep working on the twin; this mirrors the two.
#pragma once

#include "editor/plugins/editor_plugin.h"
#include "language_servers.h"
#include "editor/script/script_text_editor.h"
#include "editor/script/text_editor.h"
#include "scintilla_view.h"

class ScintillaHost {
public:
	virtual void host_save_state_changed() = 0;
	virtual void host_context_menu(const Point2 &p_position) = 0;
	virtual void host_diagnostics_changed() {}
	// For scripts without a language server: Godot's own documentation box
	// and parameter hint.
	virtual void host_hover(int p_line, int p_column) {}
	virtual String host_call_hint() { return String(); }
	virtual ~ScintillaHost() {}
};

class ScintillaTwin : public Object, public ScintillaViewListener {
	GDCLASS(ScintillaTwin, Object);

	ScintillaHost *host = nullptr;
	CodeTextEditor *code_editor = nullptr;
	CodeEdit *te = nullptr;
	String extension;

	bool te_edited = false; // the twin's text changed under us
	bool mirroring = false; // we are changing one side right now
	bool completion_wanted = false;
	bool breakpoints = false;
	Vector<int> te_caret; // the twin's caret as we last saw it
	int styled_size = 0;
	int number_digits = 0;
	uint64_t next_marker_check = 0;
	uint32_t marker_hash = 0;

	void _te_lines_edited(int p_from, int p_to);
	void _te_focused();
	Vector<int> _te_caret_state() const;
	int _position(int p_line, int p_column) const;
	void _line_column(int p_position, int &r_line, int &r_column) const;
	void _push_text(); // Scintilla to twin
	void _push_caret();
	void _pull_text(); // twin to Scintilla
	void _pull_caret();
	void _update_number_margin();
	void _show_completion();

	// ---- what the language server adds; see scintilla_language.cpp ----
	struct Suggestion {
		String label;
		String insert;
		String filter;
		String sort;
		int kind = 0;
	};
	enum TipKind {
		TIP_NONE,
		TIP_HOVER,
		TIP_SIGNATURE,
	};

	LanguageDocument language;
	bool language_dirty = false;
	uint64_t language_dirty_at = 0;
	uint32_t diagnostics_seen = 0;
	Vector<LspClient::Diagnostic> diagnostics;

	int completion_request = 0;
	int completion_word = -1; // where the word being asked about starts
	int suggestions_word = -1; // where the word the suggestions belong to starts
	bool suggestions_incomplete = false;
	bool server_list = false; // the list on screen is the server's
	LocalVector<Suggestion> suggestions;
	LocalVector<uint32_t> shown;

	PanelContainer *tip = nullptr;
	Label *tip_label = nullptr;
	TipKind tip_kind = TIP_NONE;
	int tip_line = -1; // the line a signature was asked on
	int signature_request = 0;
	int hover_request = 0;
	int hover_position = -1;

	void _language_changed();
	void _language_flush();
	void _language_process();
	void _language_typed(int p_char);
	void _language_complete(bool p_forced, int p_trigger);
	void _receive_suggestions(const Variant &p_result);
	void _show_suggestions();
	bool _choose_suggestion(int p_index);
	int _request_at(const String &p_method, int p_position, const Dictionary &p_extra = Dictionary());
	int _lsp_position(int p_line, int p_character) const;
	bool _in_comment_or_string(int p_position) const;
	void _receive_signature(const Variant &p_result);
	void _receive_hover(const Variant &p_result);
	void _show_tip(TipKind p_kind, const String &p_text, int p_position);
	void _hide_tip();
	void _show_call_hint();
	bool _inside_brackets() const;
	void _apply_diagnostics();

protected:
	static void _bind_methods() {}

public:
	ScintillaView *view = nullptr;

	void attach(ScintillaHost *p_host, CodeTextEditor *p_code_editor, bool p_breakpoints);
	void load(const String &p_extension);
	void sync();
	void restyle();
	void refresh_markers();
	void show_caret(bool p_center);
	void set_first_visible_line(int p_line);
	int get_first_visible_line() const;
	bool is_modified();
	void mark_saved();
	void complete(bool p_forced);

	// Edit menu entries that belong to the Scintilla side.
	enum Command {
		UNDO,
		REDO,
		CUT,
		COPY,
		PASTE,
		SELECT_ALL,
		TOGGLE_FOLD,
		FOLD_ALL,
		UNFOLD_ALL,
		TOGGLE_WRAP,
		COMPLETE,
	};
	void command(Command p_command);

	// Hands the script to its language server, if it has one.
	void connect_language(const String &p_res_path);
	bool has_language_server() const { return language.server; }
	const Vector<LspClient::Diagnostic> &get_diagnostics() const { return diagnostics; }
	// Zero-based line and column, in characters, of a diagnostic's start.
	Point2i diagnostic_start(const LspClient::Diagnostic &p_diagnostic) const;
	~ScintillaTwin();

	virtual void view_before_input() override;
	virtual void view_escape() override { _hide_tip(); }
	virtual void view_dwell_start(int p_position) override;
	virtual void view_dwell_end() override;
	virtual void view_after_input() override;
	virtual void view_process(double p_delta) override;
	virtual void view_modified() override;
	virtual void view_selection_changed() override;
	virtual void view_save_point_changed() override;
	virtual void view_char_added(int p_char) override;
	virtual void view_margin_clicked(int p_margin, int p_line) override;
	virtual void view_completion_chosen(int p_index) override;
	virtual void view_context_menu(const Point2 &p_position) override;
	virtual void view_symbol_clicked(int p_position) override;
	virtual void view_zoom(int p_step) override;
	virtual void view_theme_changed() override { restyle(); }
	virtual bool view_can_drop(const Variant &p_data) const override;
	virtual void view_drop(const Point2 &p_position, const Variant &p_data) override;
};

class ScintillaScriptEditor : public ScriptTextEditor, public ScintillaHost {
	GDCLASS(ScintillaScriptEditor, ScriptTextEditor);

	ScintillaTwin *twin = nullptr;
	RichTextLabel *server_errors = nullptr; // Godot's error list, which we fill

protected:
	virtual bool _edit_option(int p_op) override;
	virtual void _validate_script() override;

public:
	static ScriptEditorBase *create(const Ref<Resource> &p_resource);

	virtual void host_save_state_changed() override;
	virtual void host_context_menu(const Point2 &p_position) override;
	virtual void host_diagnostics_changed() override;
	virtual void host_hover(int p_line, int p_column) override;
	virtual String host_call_hint() override;

	virtual void set_edited_resource(const Ref<Resource> &p_res) override;
	virtual bool is_unsaved() override;
	virtual void tag_saved_version() override;
	virtual void reload_text() override;
	virtual void ensure_focus() override { twin->view->grab_focus(); }
	virtual Control *get_base_editor() const override { return twin->view; }
	virtual void update_settings() override;
	virtual void set_breakpoint(int p_line, bool p_enabled) override;

	virtual void goto_line(int p_line, int p_column = 0) override;
	virtual void goto_line_without_history(int p_line, int p_column = 0) override;
	virtual void goto_line_selection(int p_line, int p_begin, int p_end) override;
	virtual void goto_line_centered(int p_line, int p_column = 0) override;
	virtual void goto_line_and_center_if_necessary(int p_line, int p_column = 0) override;
	virtual void set_executing_line(int p_line) override;
	virtual void clear_executing_line() override;
	virtual Variant get_edit_state() override;
	virtual void set_edit_state(const Variant &p_state, bool p_grab_focus = true) override;

	ScintillaScriptEditor();
	~ScintillaScriptEditor();
};

class ScintillaTextEditor : public TextEditor, public ScintillaHost {
	GDCLASS(ScintillaTextEditor, TextEditor);

	ScintillaTwin *twin = nullptr;

protected:
	virtual bool _edit_option(int p_op) override;

public:
	static ScriptEditorBase *create(const Ref<Resource> &p_resource);

	virtual void host_save_state_changed() override;
	virtual void host_context_menu(const Point2 &p_position) override;

	virtual void set_edited_resource(const Ref<Resource> &p_res) override;
	virtual bool is_unsaved() override;
	virtual void tag_saved_version() override;
	virtual void reload_text() override;
	virtual void ensure_focus() override { twin->view->grab_focus(); }
	virtual Control *get_base_editor() const override { return twin->view; }
	virtual void update_settings() override;

	virtual void goto_line(int p_line, int p_column = 0) override;
	virtual void goto_line_without_history(int p_line, int p_column = 0) override;
	virtual void goto_line_selection(int p_line, int p_begin, int p_end) override;
	virtual void goto_line_centered(int p_line, int p_column = 0) override;
	virtual void goto_line_and_center_if_necessary(int p_line, int p_column = 0) override;
	virtual Variant get_edit_state() override;
	virtual void set_edit_state(const Variant &p_state, bool p_grab_focus = true) override;

	ScintillaTextEditor();
	~ScintillaTextEditor();
};

class ScintillaEditorPlugin : public EditorPlugin {
	GDCLASS(ScintillaEditorPlugin, EditorPlugin);

protected:
	void _notification(int p_what);

public:
	virtual String get_plugin_name() const override { return "Scintilla"; }
	ScintillaEditorPlugin();
};
