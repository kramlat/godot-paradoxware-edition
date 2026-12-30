#include "lsp_client.h"

#include "core/io/json.h"
#include "core/os/os.h"
#include "core/string/print_string.h"

String LspClient::path_to_uri(const String &p_path) {
	const Vector<String> parts = p_path.split("/");
	String uri = "file://";
	for (int i = 0; i < parts.size(); i++) {
		if (i > 0) {
			uri += "/";
		}
		uri += parts[i].uri_encode();
	}
	return uri;
}

String LspClient::uri_to_path(const String &p_uri) {
	return p_uri.trim_prefix("file://").uri_file_decode();
}

bool LspClient::start(const String &p_name, const String &p_root, const String &p_log, const Vector<String> &p_command) {
	name = p_name;
	root = p_root;
	log_path = p_log;

	// The shell only changes folder and keeps the server's chatter in a log, so
	// that an unread stderr pipe can never stall it.
	List<String> args;
	args.push_back("-c");
	args.push_back("cd \"$1\" || exit 1; log=$2; shift 2; exec \"$@\" 2>\"$log\"");
	args.push_back("sh");
	args.push_back(root);
	args.push_back(log_path);
	for (const String &part : p_command) {
		args.push_back(part);
	}
	const Dictionary process = OS::get_singleton()->execute_with_pipe("/bin/sh", args, false);
	if (process.is_empty()) {
		return false;
	}
	pipe = process["stdio"];
	pid = process["pid"];
	started_at = OS::get_singleton()->get_ticks_msec();

	Dictionary completion_item;
	completion_item["snippetSupport"] = false;
	Dictionary completion;
	completion["completionItem"] = completion_item;
	Dictionary hover;
	hover["contentFormat"] = Array({ "plaintext", "markdown" });
	Dictionary text_document;
	text_document["completion"] = completion;
	text_document["hover"] = hover;
	text_document["signatureHelp"] = Dictionary();
	text_document["publishDiagnostics"] = Dictionary();
	text_document["diagnostic"] = Dictionary();
	Dictionary workspace;
	workspace["configuration"] = true;
	workspace["workspaceFolders"] = true;
	Dictionary capabilities;
	capabilities["textDocument"] = text_document;
	capabilities["workspace"] = workspace;

	Dictionary folder;
	folder["uri"] = path_to_uri(root);
	folder["name"] = root.get_file();
	Dictionary params;
	params["processId"] = OS::get_singleton()->get_process_id();
	params["rootUri"] = path_to_uri(root);
	params["workspaceFolders"] = Array({ folder });
	params["capabilities"] = capabilities;
	initialize_id = _request("initialize", params, true);
	_flush();
	return true;
}

void LspClient::stop() {
	if (pid == 0) {
		return;
	}
	if (initialized) {
		_request("shutdown", Variant(), true);
		_notify("exit", Dictionary(), true);
		_flush();
	}
	pipe.unref(); // end of input: the server should leave by itself
	OS::get_singleton()->kill(pid);
	pid = 0;
}

// Set LSP_TRACE to see the conversation with the servers.
void LspClient::_trace(const char *p_way, const String &p_message) const {
	static const bool tracing = OS::get_singleton()->has_environment("LSP_TRACE");
	if (tracing) {
		print_line(name + " " + p_way + p_message.left(300));
	}
}

// ---- sending ----

void LspClient::_send(const Dictionary &p_message, bool p_now) {
	if (pid == 0) {
		return;
	}
	if (!initialized && !p_now) {
		waiting.push_back(p_message);
		return;
	}
	_trace("-> ", JSON::stringify(p_message, "", false));
	const CharString body = JSON::stringify(p_message, "", false).utf8();
	const CharString head = vformat("Content-Length: %d\r\n\r\n", body.length()).utf8();
	const uint32_t at = outbox.size();
	outbox.resize(at + head.length() + body.length());
	memcpy(outbox.ptr() + at, head.get_data(), head.length());
	memcpy(outbox.ptr() + at + head.length(), body.get_data(), body.length());
}

void LspClient::_notify(const String &p_method, const Dictionary &p_params, bool p_now) {
	Dictionary message;
	message["jsonrpc"] = "2.0";
	message["method"] = p_method;
	message["params"] = p_params;
	_send(message, p_now);
}

int LspClient::_request(const String &p_method, const Variant &p_params, bool p_now) {
	const int id = next_id++;
	Dictionary message;
	message["jsonrpc"] = "2.0";
	message["id"] = id;
	message["method"] = p_method;
	if (p_params.get_type() != Variant::NIL) {
		message["params"] = p_params;
	}
	_send(message, p_now);
	return id;
}

void LspClient::_flush() {
	// Writes of at most PIPE_BUF bytes either happen whole or not at all, so a
	// full pipe just means trying again next frame.
	while (pipe.is_valid() && sent < outbox.size()) {
		const uint32_t chunk = MIN(outbox.size() - sent, 4096u);
		if (!pipe->store_buffer(outbox.ptr() + sent, chunk)) {
			return;
		}
		sent += chunk;
	}
	outbox.clear();
	sent = 0;
}

// ---- receiving ----

void LspClient::poll() {
	if (pid == 0) {
		return;
	}
	_flush();
	for (int round = 0; round < 64; round++) {
		const uint64_t available = pipe->get_length();
		if (available == 0) {
			break;
		}
		const uint32_t at = inbox.size();
		inbox.resize(at + available);
		const uint64_t got = pipe->get_buffer(inbox.ptr() + at, available);
		inbox.resize(at + got);
	}

	uint32_t used = 0;
	while (true) {
		// A header block, a blank line, then that many bytes of JSON.
		int body = -1;
		for (uint32_t i = used; i + 3 < inbox.size(); i++) {
			if (memcmp(inbox.ptr() + i, "\r\n\r\n", 4) == 0) {
				body = i + 4;
				break;
			}
		}
		if (body < 0) {
			break;
		}
		const String head = String::utf8((const char *)inbox.ptr() + used, body - used);
		const int field = head.findn("content-length:");
		if (field < 0) {
			used = body; // not a message; skip it
			continue;
		}
		const int length = head.substr(field + 15, head.find("\r\n", field) - field - 15).strip_edges().to_int();
		if (inbox.size() < uint32_t(body + length)) {
			break;
		}
		_trace("<- ", String::utf8((const char *)inbox.ptr() + body, length));
		const Variant message = JSON::parse_string(String::utf8((const char *)inbox.ptr() + body, length));
		used = body + length;
		if (message.get_type() == Variant::DICTIONARY) {
			_receive(message);
		}
	}
	if (used > 0) {
		const uint32_t left = inbox.size() - used;
		if (left > 0) {
			memmove(inbox.ptr(), inbox.ptr() + used, left);
		}
		inbox.resize(left);
	}
	_flush();

	if (!OS::get_singleton()->is_process_running(pid)) {
		print_line(vformat("The %s language server stopped; see %s", name, log_path));
		pipe.unref();
		pid = 0;
	}
}

void LspClient::_receive(const Dictionary &p_message) {
	if (p_message.has("method")) {
		if (p_message.has("id")) {
			_server_request(p_message);
		} else if (p_message["method"] == Variant("textDocument/publishDiagnostics")) {
			const Dictionary params = p_message["params"];
			_set_diagnostics(uri_to_path(params["uri"]), params["diagnostics"]);
		}
		return;
	}
	if (!p_message.has("id")) {
		return;
	}
	const int id = int(p_message["id"]);
	const Variant result = p_message.get("result", Variant());

	if (id == initialize_id) {
		const Dictionary capabilities = Dictionary(result).get("capabilities", Dictionary());
		pull_diagnostics = capabilities.has("diagnosticProvider");
		initialized = true;
		_notify("initialized", Dictionary());
		for (const Dictionary &message : waiting) {
			_send(message);
		}
		waiting.clear();
		if (pull_diagnostics) {
			for (const KeyValue<String, Document> &E : documents) {
				_pull(E.key);
			}
		}
		return;
	}

	for (KeyValue<String, Document> &E : documents) {
		if (E.value.pull_id == id) {
			E.value.pull_id = 0;
			const Dictionary report = result;
			if (report.has("items")) {
				_set_diagnostics(E.key, report["items"]);
			}
			return;
		}
	}
	if (pending.erase(id)) {
		responses[id] = result;
	}
}

void LspClient::_server_request(const Dictionary &p_message) {
	const String method = p_message["method"];
	Variant result;
	if (method == "workspace/configuration") {
		Array items = Dictionary(p_message["params"]).get("items", Array());
		Array answers;
		answers.resize(items.size());
		result = answers;
	} else if (method == "workspace/applyEdit") {
		Dictionary refused;
		refused["applied"] = false;
		result = refused;
	}
	Variant id = p_message["id"];
	if (id.get_type() == Variant::FLOAT) {
		id = int64_t(double(id)); // parsed JSON numbers are floats; ids are not
	}
	Dictionary reply;
	reply["jsonrpc"] = "2.0";
	reply["id"] = id;
	reply["result"] = result;
	_send(reply, true);
}

// ---- documents ----

void LspClient::open(const String &p_path, const String &p_language, const String &p_text) {
	documents[p_path] = Document();
	Dictionary document;
	document["uri"] = path_to_uri(p_path);
	document["languageId"] = p_language;
	document["version"] = 1;
	document["text"] = p_text;
	Dictionary params;
	params["textDocument"] = document;
	_notify("textDocument/didOpen", params);
	if (initialized) {
		_pull(p_path);
	}
}

void LspClient::change(const String &p_path, const String &p_text) {
	Document *d = documents.getptr(p_path);
	if (!d) {
		return;
	}
	Dictionary document;
	document["uri"] = path_to_uri(p_path);
	document["version"] = ++d->version;
	Dictionary whole;
	whole["text"] = p_text;
	Dictionary params;
	params["textDocument"] = document;
	params["contentChanges"] = Array({ whole });
	_notify("textDocument/didChange", params);
	if (initialized) {
		_pull(p_path);
	}
}

void LspClient::saved(const String &p_path) {
	if (!documents.has(p_path)) {
		return;
	}
	Dictionary document;
	document["uri"] = path_to_uri(p_path);
	Dictionary params;
	params["textDocument"] = document;
	_notify("textDocument/didSave", params);
}

void LspClient::close(const String &p_path) {
	if (!documents.erase(p_path)) {
		return;
	}
	Dictionary document;
	document["uri"] = path_to_uri(p_path);
	Dictionary params;
	params["textDocument"] = document;
	_notify("textDocument/didClose", params);
}

// Servers that offer it are asked for diagnostics as well as listened to.
void LspClient::_pull(const String &p_path) {
	Document *d = documents.getptr(p_path);
	if (!d || !pull_diagnostics) {
		return;
	}
	Dictionary document;
	document["uri"] = path_to_uri(p_path);
	Dictionary params;
	params["textDocument"] = document;
	d->pull_id = _request("textDocument/diagnostic", params);
}

void LspClient::_set_diagnostics(const String &p_path, const Array &p_items) {
	Document *d = documents.getptr(p_path);
	if (!d) {
		return;
	}
	Vector<Diagnostic> found;
	for (int i = 0; i < p_items.size(); i++) {
		const Dictionary item = p_items[i];
		const Dictionary range = item.get("range", Dictionary());
		const Dictionary from = range.get("start", Dictionary());
		const Dictionary to = range.get("end", Dictionary());
		Diagnostic diagnostic;
		diagnostic.start_line = from.get("line", 0);
		diagnostic.start_character = from.get("character", 0);
		diagnostic.end_line = to.get("line", 0);
		diagnostic.end_character = to.get("character", 0);
		diagnostic.severity = item.get("severity", 1);
		diagnostic.message = item.get("message", String());
		if (diagnostic.severity <= 2) { // style hints would bury the real problems
			found.push_back(diagnostic);
		}
	}
	d->diagnostics = found;
	d->diagnostics_version++;
}

uint32_t LspClient::get_diagnostics_version(const String &p_path) const {
	const Document *d = documents.getptr(p_path);
	return d ? d->diagnostics_version : 0;
}

Vector<LspClient::Diagnostic> LspClient::get_diagnostics(const String &p_path) const {
	const Document *d = documents.getptr(p_path);
	return d ? d->diagnostics : Vector<Diagnostic>();
}

// ---- requests ----

int LspClient::request_at(const String &p_method, const String &p_path, int p_line, int p_character, const Dictionary &p_extra) {
	Dictionary document;
	document["uri"] = path_to_uri(p_path);
	Dictionary position;
	position["line"] = p_line;
	position["character"] = p_character;
	Dictionary params = p_extra.duplicate();
	params["textDocument"] = document;
	params["position"] = position;
	const int id = _request(p_method, params);
	pending.insert(id);
	return id;
}

bool LspClient::take_response(int p_id, Variant &r_result) {
	const Variant *found = responses.getptr(p_id);
	if (!found) {
		return false;
	}
	r_result = *found;
	responses.erase(p_id);
	return true;
}

void LspClient::forget(int p_id) {
	pending.erase(p_id);
	responses.erase(p_id);
}
