// An MCP server inside the editor, so Claude Code can inspect and change the
// open project. Streamable HTTP on 127.0.0.1, guarded by a per-project token.
#pragma once

#include "core/io/stream_peer_tcp.h"
#include "core/io/tcp_server.h"
#include "core/os/mutex.h"
#include "core/string/print_string.h"
#include "editor/plugins/editor_plugin.h"

class BloodMCPPlugin : public EditorPlugin {
	GDCLASS(BloodMCPPlugin, EditorPlugin);

	struct Client {
		Ref<StreamPeerTCP> peer;
		PackedByteArray buffer;
		uint64_t since = 0;
	};

	Ref<TCPServer> server;
	Vector<Client> clients;
	String token;
	int port = 0;

	bool busy = false; // inside _poll

	PrintHandlerList print_handler;
	Mutex log_mutex;
	Vector<String> log;

	static void _on_print(void *p_self, const String &p_text, bool p_error, bool p_rich);

	void _start();
	void _stop();
	void _poll();
	bool _serve(Client &p_client);
	void _respond(Client &p_client, int p_code, const String &p_body);
	Variant _rpc(const Dictionary &p_request);
	Dictionary _call_tool(const String &p_name, const Dictionary &p_args);

protected:
	static void _bind_methods() {}
	void _notification(int p_what);

public:
	virtual String get_plugin_name() const override { return "BloodMCP"; }
};
