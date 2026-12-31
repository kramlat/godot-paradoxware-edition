#include "claude_chat.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/os/keyboard.h"
#include "editor/editor_interface.h"
#include "editor/script/script_editor_base.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/text_edit.h"
#include "scene/main/node.h"

// Tools that only look. build_blood writes nothing but build output.
static const char *READ_TOOLS = "mcp__godot__project_info,mcp__godot__scene_tree,mcp__godot__get_node,mcp__godot__blood_api,"
								"mcp__godot__class_info,mcp__godot__game_log,mcp__godot__editor_log,mcp__godot__screenshot,"
								"mcp__godot__build_blood,Read(./**)";
static const char *CHANGE_TOOLS = "mcp__godot__open_scene,mcp__godot__set_property,mcp__godot__add_node,mcp__godot__delete_node,"
								  "mcp__godot__attach_script,mcp__godot__save_scene,mcp__godot__run_project,mcp__godot__stop_project";

static const char *SYSTEM_PROMPT = "You are the assistant in a sidebar of the Godot editor (the godot-paradoxware build). "
								   "Use the godot tools to look at the open project before answering questions about it. "
								   "The sidebar shows plain text without Markdown, so keep answers short and plain. "
								   "If a change is wanted and you have no tool for it, say that \"Allow changes\" is off.";

ClaudeChat::ClaudeChat() {
	set_custom_minimum_size(Size2(220, 200) * EDSCALE);

	transcript = memnew(RichTextLabel);
	transcript->set_v_size_flags(SIZE_EXPAND_FILL);
	transcript->set_selection_enabled(true);
	transcript->set_context_menu_enabled(true);
	transcript->set_scroll_follow(true);
	transcript->set_focus_mode(FOCUS_CLICK);
	add_child(transcript);

	input = memnew(TextEdit);
	input->set_custom_minimum_size(Size2(0, 70) * EDSCALE);
	input->set_line_wrapping_mode(TextEdit::LINE_WRAPPING_BOUNDARY);
	input->set_placeholder("Ask about this project. Enter sends, Shift+Enter adds a line.");
	input->connect(SceneStringName(gui_input), callable_mp(this, &ClaudeChat::_input_gui));
	add_child(input);

	allow_changes = memnew(CheckBox);
	allow_changes->set_text("Allow changes");
	allow_changes->set_tooltip_text("Off: Claude can only look.\nOn: it may edit scenes and project files and run the game.");
	add_child(allow_changes);

	HBoxContainer *buttons = memnew(HBoxContainer);
	add_child(buttons);
	send_button = memnew(Button);
	send_button->set_text("Send");
	send_button->set_h_size_flags(SIZE_EXPAND_FILL);
	send_button->connect(SceneStringName(pressed), callable_mp(this, &ClaudeChat::_send_or_stop));
	buttons->add_child(send_button);
	new_button = memnew(Button);
	new_button->set_text("New chat");
	new_button->connect(SceneStringName(pressed), callable_mp(this, &ClaudeChat::_new_chat));
	buttons->add_child(new_button);
}

void ClaudeChat::_note(const String &p_text, const Color &p_color) {
	transcript->push_color(p_color);
	transcript->add_text(p_text);
	transcript->pop();
}

void ClaudeChat::_input_gui(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && (key->get_keycode() == Key::ENTER || key->get_keycode() == Key::KP_ENTER) && !key->is_shift_pressed()) {
		input->accept_event();
		if (pid == 0) {
			_send();
		}
	}
}

void ClaudeChat::_send_or_stop() {
	if (pid != 0) {
		OS::get_singleton()->kill(pid);
		_note("\n(stopped)\n", get_theme_color(SNAME("warning_color"), SNAME("Editor")));
		_finish();
	} else {
		_send();
	}
}

void ClaudeChat::_new_chat() {
	if (pid != 0) {
		_send_or_stop();
	}
	session_id = String();
	transcript->clear();
}

// The editor's MCP server and its token, in the form claude reads.
bool ClaudeChat::_write_mcp_config(String &r_path) {
	const String dir = "res://.godot/blood";
	if (!FileAccess::exists(dir.path_join("mcp_url")) || !FileAccess::exists(dir.path_join("mcp_token"))) {
		return false;
	}
	const String url = FileAccess::get_file_as_string(dir.path_join("mcp_url")).strip_edges();
	const String token = FileAccess::get_file_as_string(dir.path_join("mcp_token")).strip_edges();
	if (url.is_empty() || token.is_empty()) {
		return false;
	}
	Dictionary headers;
	headers["Authorization"] = "Bearer " + token;
	Dictionary server;
	server["type"] = "http";
	server["url"] = url;
	server["headers"] = headers;
	Dictionary servers;
	servers["godot"] = server;
	Dictionary config;
	config["mcpServers"] = servers;

	const String path = dir.path_join("mcp_chat.json");
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	if (f.is_null()) {
		return false;
	}
	f->store_string(JSON::stringify(config));
	f.unref();
	FileAccess::set_unix_permissions(path, FileAccess::UNIX_READ_OWNER | FileAccess::UNIX_WRITE_OWNER);
	r_path = ProjectSettings::get_singleton()->globalize_path(path);
	return true;
}

void ClaudeChat::_send() {
	const String question = input->get_text().strip_edges();
	if (question.is_empty()) {
		return;
	}
	String config;
	if (!_write_mcp_config(config)) {
		_note("\nThe editor's MCP server is not running (is BLOOD_MCP=0 set?).\n", get_theme_color(SNAME("error_color"), SNAME("Editor")));
		return;
	}

	// What the user is looking at, so that "this script" means something.
	String context;
	Node *scene = EditorInterface::get_singleton()->get_edited_scene_root();
	if (scene && !scene->get_scene_file_path().is_empty()) {
		context += " Open scene: " + scene->get_scene_file_path() + ".";
	}
	if (ScriptEditor::get_singleton() && ScriptEditor::get_singleton()->get_current_editor()) {
		const Ref<Resource> open = ScriptEditor::get_singleton()->get_current_editor()->get_edited_resource();
		if (open.is_valid()) {
			context += " Open script: " + open->get_path() + ".";
		}
	}
	const String prompt = context.is_empty() ? question : question + "\n\n[Editor:" + context + "]";

	const bool changes = allow_changes->is_pressed();
	List<String> args;
	// Run from the project folder, with no terminal input and errors in the same stream.
	args.push_back("-c");
	args.push_back("cd \"$1\" || exit 1; shift; exec \"${CLAUDE_BIN:-claude}\" \"$@\" </dev/null 2>&1");
	args.push_back("sh");
	args.push_back(ProjectSettings::get_singleton()->globalize_path("res://"));
	for (const char *a : { "-p", "--output-format", "stream-json", "--verbose", "--include-partial-messages", "--strict-mcp-config", "--permission-mode", "dontAsk" }) {
		args.push_back(a);
	}
	args.push_back("--mcp-config");
	args.push_back(config);
	args.push_back("--tools");
	args.push_back(changes ? "Read,Glob,Grep,Edit,Write" : "Read,Glob,Grep");
	args.push_back("--allowedTools");
	args.push_back(changes ? String(READ_TOOLS) + "," + CHANGE_TOOLS + ",Edit(./**)" : String(READ_TOOLS));
	if (!changes) {
		// Whatever the user's own settings allow, this chat only looks.
		args.push_back("--disallowedTools");
		args.push_back(CHANGE_TOOLS);
	}
	args.push_back("--append-system-prompt");
	args.push_back(SYSTEM_PROMPT);
	if (!session_id.is_empty()) {
		args.push_back("--resume");
		args.push_back(session_id);
	}
	args.push_back("--");
	args.push_back(prompt);

	const Dictionary process = OS::get_singleton()->execute_with_pipe("/bin/sh", args, false);
	pipe = process.get("stdio", Variant());
	pid = (int64_t)process.get("pid", 0);
	if (pipe.is_null() || pid == 0) {
		_note("\nCould not start claude.\n", get_theme_color(SNAME("error_color"), SNAME("Editor")));
		pid = 0;
		return;
	}

	_note((transcript->get_parsed_text().is_empty() ? "" : "\n") + question + "\n\n", get_theme_color(SNAME("accent_color"), SNAME("Editor")));
	input->clear();
	pending.clear();
	streamed_text = false;
	send_button->set_text("Stop");
	set_process_internal(true);
}

void ClaudeChat::_handle_line(const String &p_line) {
	if (p_line.strip_edges().is_empty()) {
		return;
	}
	const Color dim = get_theme_color(SNAME("font_disabled_color"), SNAME("Editor"));
	const Color error = get_theme_color(SNAME("error_color"), SNAME("Editor"));
	Ref<JSON> json;
	json.instantiate();
	if (!p_line.begins_with("{") || json->parse(p_line) != OK) {
		_note(p_line + "\n", error); // a message from claude or the shell
		return;
	}
	const Dictionary data = json->get_data();
	const String type = data.get("type", "");
	if (data.has("session_id")) {
		session_id = data["session_id"];
	}

	if (type == "stream_event") {
		const Dictionary event = data.get("event", Dictionary());
		const Dictionary delta = event.get("delta", Dictionary());
		if (String(event.get("type", "")) == "content_block_delta" && String(delta.get("type", "")) == "text_delta") {
			transcript->add_text(delta.get("text", ""));
			streamed_text = true;
		}
	} else if (type == "assistant") {
		const Dictionary message = data.get("message", Dictionary());
		const Array content = message.get("content", Array());
		for (int i = 0; i < content.size(); i++) {
			const Dictionary block = content[i];
			if (String(block.get("type", "")) == "tool_use") {
				_note(String::utf8("\n· ") + String(block.get("name", "tool")).trim_prefix("mcp__godot__") + "\n", dim);
			}
		}
	} else if (type == "result") {
		if (bool(data.get("is_error", false))) {
			_note("\n" + String(data.get("result", data.get("subtype", "error"))) + "\n", error);
		} else if (!streamed_text) {
			transcript->add_text(data.get("result", ""));
		}
		transcript->add_text("\n");
	}
}

void ClaudeChat::_read() {
	// Never block: the answer may need this very editor to serve a tool call.
	const bool running = OS::get_singleton()->is_process_running(pid);
	uint64_t available = pipe->get_length();
	while (available > 0) {
		const int at = pending.size();
		pending.resize(at + available);
		const uint64_t got = pipe->get_buffer(pending.ptrw() + at, available);
		pending.resize(at + got);
		if (got == 0) {
			break;
		}
		available = pipe->get_length();
	}
	int start = 0;
	for (int i = 0; i < pending.size(); i++) {
		if (pending[i] == '\n') {
			_handle_line(String::utf8((const char *)pending.ptr() + start, i - start));
			start = i + 1;
		}
	}
	if (start > 0) {
		pending = pending.slice(start);
	}
	if (!running) {
		if (!pending.is_empty()) {
			_handle_line(String::utf8((const char *)pending.ptr(), pending.size()));
		}
		_finish();
	}
}

void ClaudeChat::_finish() {
	pid = 0;
	pipe.unref();
	pending.clear();
	send_button->set_text("Send");
	set_process_internal(false);
}

void ClaudeChat::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (pid != 0) {
				_read();
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (pid != 0) {
				OS::get_singleton()->kill(pid);
				pid = 0;
			}
		} break;
	}
}

void ClaudeChatPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			dock = memnew(EditorDock);
			dock->set_title("Claude");
			dock->set_layout_key("ClaudeChat");
			dock->set_default_slot(EditorDock::DOCK_SLOT_RIGHT_UL);
			dock->add_child(memnew(ClaudeChat));
			add_dock(dock);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (dock) {
				remove_dock(dock);
				dock->queue_free();
				dock = nullptr;
			}
		} break;
	}
}
