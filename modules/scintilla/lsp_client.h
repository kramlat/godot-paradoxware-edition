// A small Language Server Protocol client: one server process per language,
// spoken to over pipes and pumped once a frame. Nothing here blocks.
//
// Editors poll it: they keep the id a request returns and ask for the answer
// later, and compare a document's diagnostics version with the one they showed.
#pragma once

#include "core/io/file_access.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

class LspClient {
public:
	struct Diagnostic {
		// Zero-based; characters are UTF-16 units, as the protocol counts them.
		int start_line = 0;
		int start_character = 0;
		int end_line = 0;
		int end_character = 0;
		int severity = 1; // 1 error, 2 warning, 3 information, 4 hint
		String message;
	};

	static String path_to_uri(const String &p_path);
	static String uri_to_path(const String &p_uri);

	bool start(const String &p_name, const String &p_root, const String &p_log, const Vector<String> &p_command);
	void stop();
	void poll();
	bool is_alive() const { return pid != 0; }
	uint64_t get_started_at() const { return started_at; }
	const String &get_root() const { return root; }

	void open(const String &p_path, const String &p_language, const String &p_text);
	void change(const String &p_path, const String &p_text);
	void saved(const String &p_path);
	void close(const String &p_path);

	// Requests about a position in an open document. They return an id.
	int request_at(const String &p_method, const String &p_path, int p_line, int p_character, const Dictionary &p_extra = Dictionary());
	// True once the answer is in; it is handed over only once.
	bool take_response(int p_id, Variant &r_result);
	void forget(int p_id);

	uint32_t get_diagnostics_version(const String &p_path) const;
	Vector<Diagnostic> get_diagnostics(const String &p_path) const;

	~LspClient() { stop(); }

private:
	struct Document {
		int version = 1;
		int pull_id = 0;
		uint32_t diagnostics_version = 0;
		Vector<Diagnostic> diagnostics;
	};

	String name;
	String root;
	String log_path;
	int64_t pid = 0;
	uint64_t started_at = 0;
	Ref<FileAccess> pipe;
	LocalVector<uint8_t> inbox;
	LocalVector<uint8_t> outbox;
	uint32_t sent = 0; // bytes of the outbox already written
	bool initialized = false;
	bool pull_diagnostics = false;
	LocalVector<Dictionary> waiting; // messages held until the server is ready
	int next_id = 1;
	int initialize_id = 0;
	HashSet<int> pending;
	HashMap<int, Variant> responses;
	HashMap<String, Document> documents; // by file path

	void _trace(const char *p_way, const String &p_message) const;
	void _send(const Dictionary &p_message, bool p_now = false);
	void _notify(const String &p_method, const Dictionary &p_params, bool p_now = false);
	int _request(const String &p_method, const Variant &p_params, bool p_now = false);
	void _receive(const Dictionary &p_message);
	void _server_request(const Dictionary &p_message);
	void _set_diagnostics(const String &p_path, const Array &p_items);
	void _pull(const String &p_path);
	void _flush();
};
