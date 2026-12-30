// A chat dock that asks Claude Code about the open project. Each question runs
// the user's own `claude` command, pointed at this editor's MCP server.
#pragma once

#include "core/io/file_access.h"
#include "core/os/os.h"
#include "editor/docks/editor_dock.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"

class Button;
class CheckBox;
class RichTextLabel;
class TextEdit;

class ClaudeChat : public VBoxContainer {
	GDCLASS(ClaudeChat, VBoxContainer);

	RichTextLabel *transcript = nullptr;
	TextEdit *input = nullptr;
	Button *send_button = nullptr;
	Button *new_button = nullptr;
	CheckBox *allow_changes = nullptr;

	Ref<FileAccess> pipe;
	int64_t pid = 0; // 0 when no question is running
	Vector<uint8_t> pending; // output not yet ending in a newline
	String session_id;
	bool streamed_text = false; // the current answer has printed something

	void _send_or_stop();
	void _send();
	void _new_chat();
	void _input_gui(const Ref<InputEvent> &p_event);
	void _read();
	void _handle_line(const String &p_line);
	void _finish();
	void _note(const String &p_text, const Color &p_color);
	bool _write_mcp_config(String &r_path);

protected:
	static void _bind_methods() {}
	void _notification(int p_what);

public:
	ClaudeChat();
};

class ClaudeChatPlugin : public EditorPlugin {
	GDCLASS(ClaudeChatPlugin, EditorPlugin);

	EditorDock *dock = nullptr;

protected:
	static void _bind_methods() {}
	void _notification(int p_what);

public:
	virtual String get_plugin_name() const override { return "ClaudeChat"; }
};
