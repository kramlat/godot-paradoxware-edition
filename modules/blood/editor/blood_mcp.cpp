#include "blood_mcp.h"

#include "../blood_runtime.h"

#include "core/config/project_settings.h"
#include "core/crypto/crypto_core.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "core/variant/variant_parser.h"
#include "core/version.h"
#include "editor/editor_interface.h"
#include "editor/editor_undo_redo_manager.h"
#include "scene/main/node.h"
#include "scene/main/viewport.h"
#include "servers/display/display_server.h"

// ---- helpers ----

static Dictionary _text(const String &p_text, bool p_error = false) {
	Dictionary block;
	block["type"] = "text";
	block["text"] = p_text;
	Array content;
	content.push_back(block);
	Dictionary result;
	result["content"] = content;
	result["isError"] = p_error;
	return result;
}

static Dictionary _fail(const String &p_text) {
	return _text(p_text, true);
}

static Dictionary _tool(const String &p_name, const String &p_description, const Vector<String> &p_params, const Vector<String> &p_required) {
	// Each parameter is "name:description"; all are strings.
	Dictionary properties;
	for (const String &param : p_params) {
		Dictionary p;
		p["type"] = "string";
		p["description"] = param.get_slicec(':', 1);
		properties[param.get_slicec(':', 0)] = p;
	}
	Array required;
	for (const String &r : p_required) {
		required.push_back(r);
	}
	Dictionary schema;
	schema["type"] = "object";
	schema["properties"] = properties;
	schema["required"] = required;
	Dictionary tool;
	tool["name"] = p_name;
	tool["description"] = p_description;
	tool["inputSchema"] = schema;
	return tool;
}

static bool _is_local_origin(const String &p_origin) {
	// Exact hosts only: "http://localhost.example.com" is somebody else.
	for (const char *base : { "http://127.0.0.1", "http://localhost" }) {
		if (p_origin == base || p_origin.begins_with(String(base) + ":")) {
			return true;
		}
	}
	return p_origin.is_empty();
}

static Array _tool_list() {
	const String node = "node:Node path relative to the edited scene's root; \".\" is the root";
	Array t;
	t.push_back(_tool("project_info", "The open project: name, folder, Godot version, main scene, edited scene.", {}, {}));
	t.push_back(_tool("scene_tree", "Every node in the edited scene with its type and script.", {}, {}));
	t.push_back(_tool("open_scene", "Opens a scene in the editor.", { "path:res:// path of a .tscn" }, { "path" }));
	t.push_back(_tool("get_node", "A node's stored properties, in Godot's text form.", { node }, { "node" }));
	t.push_back(_tool("set_property", "Sets a property (undoable).", { node, "property:Property name", "value:Value in Godot's text form, e.g. Vector3(1, 2, 3) or \"a string\". For a resource: a res:// path to load, or new followed by a class, e.g. new BoxMesh" }, { "node", "property", "value" }));
	t.push_back(_tool("add_node", "Adds a node (undoable).", { "parent:Parent node path", "type:Class name, e.g. Node3D", "name:Name for the new node" }, { "parent", "type" }));
	t.push_back(_tool("delete_node", "Deletes a node and its children (undoable).", { node }, { "node" }));
	t.push_back(_tool("attach_script", "Attaches a script file to a node (undoable).", { node, "path:res:// path of the script" }, { "node", "path" }));
	t.push_back(_tool("save_scene", "Saves the edited scene.", {}, {}));
	t.push_back(_tool("build_blood", "Compiles the project's Blood scripts and returns the compiler's diagnostics.", {}, {}));
	t.push_back(_tool("blood_api", "The godot package Blood scripts are written against, with the callback rules. Read before writing a .blood file.", {}, {}));
	t.push_back(_tool("class_info", "Properties, methods and signals of an engine class, for Node.call and set_value.", { "class:Class name" }, { "class" }));
	t.push_back(_tool("run_project", "Runs the main scene, or the given one.", { "scene:Optional res:// scene path" }, {}));
	t.push_back(_tool("stop_project", "Stops the running game.", {}, {}));
	t.push_back(_tool("game_log", "The end of the last run game's log: prints, errors, Blood traps.", {}, {}));
	t.push_back(_tool("editor_log", "Recent lines from the editor's Output panel.", {}, {}));
	t.push_back(_tool("screenshot", "A picture of the editor's 3D viewport.", {}, {}));
	return t;
}

static Node *_find(const String &p_path, String &r_error) {
	Node *root = EditorInterface::get_singleton()->get_edited_scene_root();
	if (!root) {
		r_error = "No scene is open in the editor.";
		return nullptr;
	}
	Node *node = root->get_node_or_null(NodePath(p_path));
	if (!node || (node != root && !root->is_ancestor_of(node))) {
		r_error = "No node \"" + p_path + "\" in the edited scene.";
		return nullptr;
	}
	return node;
}

static String _describe(const Variant &p_value) {
	if (p_value.get_type() == Variant::OBJECT) {
		Resource *res = Object::cast_to<Resource>(p_value.operator Object *());
		if (res) {
			return res->get_class() + (res->get_path().is_empty() ? String() : " " + res->get_path());
		}
		Object *o = p_value;
		return o ? o->get_class() : String("null");
	}
	String s;
	VariantWriter::write_to_string(p_value, s, false);
	return s.length() > 300 ? s.left(300) + "..." : s;
}

static void _walk(Node *p_node, Node *p_root, int p_depth, String &r_out) {
	r_out += String("  ").repeat(p_depth) + String(p_node->get_name()) + " (" + p_node->get_class() + ")";
	Ref<Script> script = p_node->get_script();
	if (script.is_valid()) {
		r_out += " script=" + script->get_path();
	}
	r_out += "\n";
	for (int i = 0; i < p_node->get_child_count(); i++) {
		Node *child = p_node->get_child(i);
		// Children of instanced scenes belong to the instance, not to this scene.
		if (child->get_owner() == p_root) {
			_walk(child, p_root, p_depth + 1, r_out);
		}
	}
}

static String _tail(const String &p_text, int p_lines) {
	const Vector<String> lines = p_text.split("\n");
	const int from = MAX(0, lines.size() - p_lines);
	return String("\n").join(lines.slice(from));
}

// ---- tools ----

Dictionary BloodMCPPlugin::_call_tool(const String &p_name, const Dictionary &p_args) {
	EditorInterface *ei = EditorInterface::get_singleton();
	EditorUndoRedoManager *undo = EditorUndoRedoManager::get_singleton();
	const String node_path = p_args.get("node", ".");
	String error;

	if (p_name == "project_info") {
		Node *root = ei->get_edited_scene_root();
		return _text("name: " + String(GLOBAL_GET("application/config/name")) +
				"\nfolder: " + ProjectSettings::get_singleton()->globalize_path("res://") +
				"\ngodot: " + GODOT_VERSION_FULL_BUILD +
				"\nmain scene: " + String(GLOBAL_GET("application/run/main_scene")) +
				"\nedited scene: " + (root ? root->get_scene_file_path() : String("none")) +
				"\ngame running: " + (ei->is_playing_scene() ? "yes" : "no"));
	}
	if (p_name == "scene_tree") {
		Node *root = ei->get_edited_scene_root();
		if (!root) {
			return _fail("No scene is open in the editor.");
		}
		String out;
		_walk(root, root, 0, out);
		return _text(out);
	}
	if (p_name == "open_scene") {
		const String path = p_args.get("path", "");
		if (!path.begins_with("res://") || !ResourceLoader::exists(path)) {
			return _fail("No such scene: " + path);
		}
		ei->open_scene_from_path(path);
		return _text("Opened " + path);
	}
	if (p_name == "get_node") {
		Node *node = _find(node_path, error);
		if (!node) {
			return _fail(error);
		}
		String out = String(node->get_name()) + " (" + node->get_class() + ")\n";
		List<PropertyInfo> properties;
		node->get_property_list(&properties);
		for (const PropertyInfo &p : properties) {
			if (p.usage & PROPERTY_USAGE_STORAGE) {
				out += p.name + " = " + _describe(node->get(p.name)) + "\n";
			}
		}
		return _text(out);
	}
	if (p_name == "set_property") {
		Node *node = _find(node_path, error);
		if (!node) {
			return _fail(error);
		}
		const String property = p_args.get("property", "");
		bool valid = false;
		const Variant old = node->get(property, &valid);
		if (!valid) {
			return _fail(node->get_class() + " has no property \"" + property + "\".");
		}
		const String text = p_args.get("value", "");
		Variant value;
		if (text.begins_with("res://")) {
			value = ResourceLoader::load(text);
			if (value.get_type() == Variant::NIL) {
				return _fail("Cannot load " + text);
			}
		} else if (text.begins_with("new ")) {
			const StringName type = text.substr(4).strip_edges();
			if (!ClassDB::can_instantiate(type) || !ClassDB::is_parent_class(type, SNAME("Resource"))) {
				return _fail("Not a resource type that can be created: " + String(type));
			}
			value = Ref<Resource>(Object::cast_to<Resource>(ClassDB::instantiate(type)));
		} else {
			VariantParser::StreamString stream;
			stream.s = text;
			String parse_error;
			int line = 0;
			if (VariantParser::parse(&stream, value, parse_error, line) != OK) {
				return _fail("Cannot read the value: " + parse_error);
			}
		}
		undo->create_action("MCP: set " + property);
		undo->add_do_property(node, property, value);
		undo->add_undo_property(node, property, old);
		undo->commit_action();
		return _text(property + " = " + _describe(node->get(property)));
	}
	if (p_name == "add_node") {
		Node *parent = _find(p_args.get("parent", "."), error);
		if (!parent) {
			return _fail(error);
		}
		const StringName type = p_args.get("type", "");
		if (!ClassDB::can_instantiate(type) || !ClassDB::is_parent_class(type, SNAME("Node"))) {
			return _fail("Not a node type that can be created: " + String(type));
		}
		Node *child = Object::cast_to<Node>(ClassDB::instantiate(type));
		const String name = p_args.get("name", "");
		child->set_name(name.is_empty() ? String(type) : name);
		Node *root = ei->get_edited_scene_root();
		undo->create_action("MCP: add node");
		undo->add_do_method(parent, "add_child", child, true);
		undo->add_do_method(child, "set_owner", root);
		undo->add_do_reference(child);
		undo->add_undo_method(parent, "remove_child", child);
		undo->commit_action();
		return _text("Added " + String(root->get_path_to(child)));
	}
	if (p_name == "delete_node") {
		Node *node = _find(node_path, error);
		if (!node) {
			return _fail(error);
		}
		Node *root = ei->get_edited_scene_root();
		if (node == root) {
			return _fail("The scene's root cannot be deleted.");
		}
		Node *parent = node->get_parent();
		undo->create_action("MCP: delete node");
		undo->add_do_method(parent, "remove_child", node);
		undo->add_undo_method(parent, "add_child", node, true);
		undo->add_undo_method(parent, "move_child", node, node->get_index());
		undo->add_undo_method(node, "set_owner", node->get_owner());
		undo->add_undo_reference(node);
		undo->commit_action();
		return _text("Deleted " + node_path);
	}
	if (p_name == "attach_script") {
		Node *node = _find(node_path, error);
		if (!node) {
			return _fail(error);
		}
		const String path = p_args.get("path", "");
		Ref<Script> script = ResourceLoader::load(path);
		if (!path.begins_with("res://") || script.is_null()) {
			return _fail("Cannot load a script from " + path);
		}
		undo->create_action("MCP: attach script");
		undo->add_do_method(node, "set_script", script);
		undo->add_undo_method(node, "set_script", node->get_script());
		undo->commit_action();
		return _text("Attached " + path);
	}
	if (p_name == "save_scene") {
		return ei->save_scene() == OK ? _text("Saved.") : _fail("Could not save the scene.");
	}
	if (p_name == "build_blood") {
		BloodRuntime *rt = BloodRuntime::get_singleton();
		const bool ok = rt->ensure_built(true);
		const String output = rt->get_last_output();
		return ok ? _text("Build succeeded.\n" + output) : _fail(output.is_empty() ? String("There are no .blood files to build.") : output);
	}
	if (p_name == "blood_api") {
		// The copy the last build wrote, or a note if there has been none.
		const String path = "res://.godot/blood/src/godot/godot.blood";
		if (!FileAccess::exists(path)) {
			BloodRuntime::get_singleton()->ensure_built();
		}
		if (!FileAccess::exists(path)) {
			return _fail("Add a .blood file and run build_blood first.");
		}
		return _text(FileAccess::get_file_as_string(path));
	}
	if (p_name == "class_info") {
		const StringName name = p_args.get("class", "");
		if (!ClassDB::class_exists(name)) {
			return _fail("No such class: " + String(name));
		}
		String out = String(name) + " inherits " + String(ClassDB::get_parent_class(name)) + "\n\nProperties:\n";
		List<PropertyInfo> properties;
		ClassDB::get_property_list(name, &properties, true);
		for (const PropertyInfo &p : properties) {
			if (p.type != Variant::NIL) {
				out += "  " + p.name + ": " + Variant::get_type_name(p.type) + "\n";
			}
		}
		out += "\nMethods:\n";
		List<MethodInfo> methods;
		ClassDB::get_method_list(name, &methods, true);
		for (const MethodInfo &m : methods) {
			if (m.name.begins_with("_")) {
				continue;
			}
			Vector<String> params;
			for (const PropertyInfo &a : m.arguments) {
				params.push_back(a.name + ": " + Variant::get_type_name(a.type));
			}
			out += "  " + m.name + "(" + String(", ").join(params) + ") -> " + Variant::get_type_name(m.return_val.type) + "\n";
		}
		out += "\nSignals:\n";
		List<MethodInfo> signals;
		ClassDB::get_signal_list(name, &signals, true);
		for (const MethodInfo &s : signals) {
			out += "  " + s.name + "\n";
		}
		return _text(out);
	}
	if (p_name == "run_project") {
		const String scene = p_args.get("scene", "");
		if (scene.is_empty()) {
			if (String(GLOBAL_GET("application/run/main_scene")).is_empty()) {
				return _fail("The project has no main scene; pass one.");
			}
			ei->play_main_scene();
		} else {
			if (!scene.begins_with("res://") || !ResourceLoader::exists(scene)) {
				return _fail("No such scene: " + scene);
			}
			ei->play_custom_scene(scene);
		}
		return _text("Started. Read game_log after a few seconds.");
	}
	if (p_name == "stop_project") {
		ei->stop_playing_scene();
		return _text("Stopped.");
	}
	if (p_name == "game_log") {
		const String path = OS::get_singleton()->get_user_data_dir().path_join("logs/godot.log");
		if (!FileAccess::exists(path)) {
			return _fail("No game log yet.");
		}
		return _text(_tail(FileAccess::get_file_as_string(path), 200));
	}
	if (p_name == "editor_log") {
		MutexLock lock(log_mutex);
		return _text(String("\n").join(log));
	}
	if (p_name == "screenshot") {
		SubViewport *viewport = ei->get_editor_viewport_3d(0);
		Ref<Image> image = viewport ? viewport->get_texture()->get_image() : Ref<Image>();
		if (image.is_null() || image->is_empty()) {
			return _fail("The 3D viewport has nothing to show.");
		}
		const Vector<uint8_t> png = image->save_png_to_buffer();
		Dictionary block;
		block["type"] = "image";
		block["mimeType"] = "image/png";
		block["data"] = CryptoCore::b64_encode_str(png.ptr(), png.size());
		Array content;
		content.push_back(block);
		Dictionary result;
		result["content"] = content;
		return result;
	}
	return _fail("Unknown tool: " + p_name);
}

// ---- JSON-RPC ----

Variant BloodMCPPlugin::_rpc(const Dictionary &p_request) {
	Variant id = p_request.get("id", Variant());
	if (id.get_type() == Variant::NIL) {
		return Variant(); // a notification: nothing to answer
	}
	if (id.get_type() == Variant::FLOAT && (double)id == (double)(int64_t)id) {
		id = (int64_t)id;
	}
	const String method = p_request.get("method", "");
	const Dictionary params = p_request.get("params", Dictionary());

	Dictionary response;
	response["jsonrpc"] = "2.0";
	response["id"] = id;
	Dictionary result;
	if (method == "initialize") {
		result["protocolVersion"] = params.get("protocolVersion", "2025-06-18");
		Dictionary capabilities;
		capabilities["tools"] = Dictionary();
		result["capabilities"] = capabilities;
		Dictionary info;
		info["name"] = "godot-paradoxware";
		info["version"] = "0.1.0";
		result["serverInfo"] = info;
		result["instructions"] = "Tools for the Godot project open in this editor. Scripts may be GDScript, C# or Blood. "
								 "Call blood_api before writing Blood, and build_blood after changing a .blood file.";
	} else if (method == "ping") {
		// An empty result is the whole answer.
	} else if (method == "tools/list") {
		result["tools"] = _tool_list();
	} else if (method == "tools/call") {
		result = _call_tool(params.get("name", ""), params.get("arguments", Dictionary()));
	} else {
		Dictionary err;
		err["code"] = -32601;
		err["message"] = "Method not found: " + method;
		response["error"] = err;
		return response;
	}
	response["result"] = result;
	return response;
}

// ---- HTTP ----

void BloodMCPPlugin::_respond(Client &p_client, int p_code, const String &p_body) {
	const String status = p_code == 200 ? "200 OK"
			: p_code == 202				? "202 Accepted"
			: p_code == 400				? "400 Bad Request"
			: p_code == 401				? "401 Unauthorized"
			: p_code == 403				? "403 Forbidden"
			: p_code == 404				? "404 Not Found"
										: "405 Method Not Allowed";
	const CharString body = p_body.utf8();
	const CharString head = ("HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\nContent-Length: " + itos(body.length()) + "\r\nConnection: close\r\n\r\n").utf8();
	p_client.peer->put_data((const uint8_t *)head.get_data(), head.length());
	if (body.length() > 0) {
		p_client.peer->put_data((const uint8_t *)body.get_data(), body.length());
	}
}

// Returns true when the connection is finished with.
bool BloodMCPPlugin::_serve(Client &p_client) {
	p_client.peer->poll();
	if (p_client.peer->get_status() != StreamPeerSocket::STATUS_CONNECTED) {
		return true;
	}
	const int available = p_client.peer->get_available_bytes();
	if (available > 0) {
		const int at = p_client.buffer.size();
		p_client.buffer.resize(at + available);
		int received = 0;
		if (p_client.peer->get_partial_data(p_client.buffer.ptrw() + at, available, received) != OK) {
			return true;
		}
		p_client.buffer.resize(at + received);
	}
	if (p_client.buffer.size() > 8 * 1024 * 1024) {
		return true;
	}
	// Only a request that never completes times out, not one that waited its turn.
	const bool stale = OS::get_singleton()->get_ticks_msec() - p_client.since > 10000;

	int head_end = -1;
	const uint8_t *data = p_client.buffer.ptr();
	for (int i = 0; i + 3 < p_client.buffer.size(); i++) {
		if (data[i] == '\r' && data[i + 1] == '\n' && data[i + 2] == '\r' && data[i + 3] == '\n') {
			head_end = i;
			break;
		}
	}
	if (head_end < 0) {
		return stale;
	}
	const Vector<String> lines = String::utf8((const char *)data, head_end).split("\r\n");
	const Vector<String> start = lines[0].split(" ");
	HashMap<String, String> headers;
	for (int i = 1; i < lines.size(); i++) {
		const int colon = lines[i].find_char(':');
		if (colon > 0) {
			headers[lines[i].left(colon).to_lower()] = lines[i].substr(colon + 1).strip_edges();
		}
	}
	const int length = headers.has("content-length") ? headers["content-length"].to_int() : 0;
	const int body_at = head_end + 4;
	if (length < 0 || p_client.buffer.size() - body_at < length) {
		return length < 0 || stale;
	}

	// Web pages can reach 127.0.0.1 too: refuse foreign origins and host names,
	// and require the token.
	const String host = headers.has("host") ? headers["host"] : String();
	const String origin = headers.has("origin") ? headers["origin"] : String();
	const bool local_host = host == "127.0.0.1:" + itos(port) || host == "localhost:" + itos(port);
	if (!local_host || !_is_local_origin(origin)) {
		_respond(p_client, 403, "");
	} else if (start.size() < 2 || start[1] != "/mcp") {
		_respond(p_client, 404, "");
	} else if (!headers.has("authorization") || headers["authorization"] != "Bearer " + token) {
		_respond(p_client, 401, "");
	} else if (start[0] != "POST") {
		_respond(p_client, 405, "");
	} else {
		const Variant request = JSON::parse_string(String::utf8((const char *)data + body_at, length));
		if (request.get_type() != Variant::DICTIONARY) {
			_respond(p_client, 400, "");
		} else {
			const Variant response = _rpc(request);
			if (response.get_type() == Variant::NIL) {
				_respond(p_client, 202, "");
			} else {
				_respond(p_client, 200, JSON::stringify(response, "", false));
			}
		}
	}
	return true;
}

void BloodMCPPlugin::_poll() {
	// Saving or opening a scene shows a progress dialog, which runs another
	// editor frame from inside the request. Do not serve it a second time.
	if (busy) {
		return;
	}
	busy = true;
	while (server->is_connection_available()) {
		Client c;
		c.peer = server->take_connection();
		c.since = OS::get_singleton()->get_ticks_msec();
		clients.push_back(c);
	}
	for (int i = clients.size() - 1; i >= 0; i--) {
		if (_serve(clients.write[i])) {
			clients.write[i].peer->disconnect_from_host();
			clients.remove_at(i);
		}
	}
	busy = false;
}

// ---- lifetime ----

void BloodMCPPlugin::_on_print(void *p_self, const String &p_text, bool p_error, bool p_rich) {
	BloodMCPPlugin *self = (BloodMCPPlugin *)p_self;
	MutexLock lock(self->log_mutex);
	self->log.push_back(p_error ? "ERROR: " + p_text : p_text);
	if (self->log.size() > 300) {
		self->log.remove_at(0);
	}
}

void BloodMCPPlugin::_start() {
	const String want = OS::get_singleton()->get_environment("BLOOD_MCP");
	// Headless runs (imports, exports, CI) get no server unless asked for.
	if (want == "0" || (want != "1" && DisplayServer::get_singleton()->get_name() == "headless")) {
		return;
	}

	const String dir = "res://.godot/blood";
	const String token_path = dir.path_join("mcp_token");
	token = FileAccess::exists(token_path) ? FileAccess::get_file_as_string(token_path).strip_edges() : String();
	if (token.length() != 32) {
		uint8_t raw[16];
		ERR_FAIL_COND_MSG(OS::get_singleton()->get_entropy(raw, 16) != OK, "Blood MCP: no random source for the token.");
		token = String::hex_encode_buffer(raw, 16);
		DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(dir));
		Ref<FileAccess> f = FileAccess::open(token_path, FileAccess::WRITE);
		ERR_FAIL_COND_MSG(f.is_null(), "Blood MCP: cannot write " + token_path);
		f->store_string(token);
		f.unref();
		FileAccess::set_unix_permissions(token_path, FileAccess::UNIX_READ_OWNER | FileAccess::UNIX_WRITE_OWNER);
	}

	// A second editor takes the next free port.
	const int first = OS::get_singleton()->has_environment("BLOOD_MCP_PORT") ? OS::get_singleton()->get_environment("BLOOD_MCP_PORT").to_int() : 6570;
	server.instantiate();
	for (port = first; port < first + 10; port++) {
		if (server->listen(port, IPAddress("127.0.0.1")) == OK) {
			break;
		}
	}
	ERR_FAIL_COND_MSG(!server->is_listening(), "Blood MCP: no free port.");

	const String url = "http://127.0.0.1:" + itos(port) + "/mcp";
	Ref<FileAccess> f = FileAccess::open(dir.path_join("mcp_url"), FileAccess::WRITE);
	if (f.is_valid()) {
		f->store_string(url);
	}
	print_handler.printfunc = _on_print;
	print_handler.userdata = this;
	add_print_handler(&print_handler);
	set_process_internal(true);
	// The installed editor's name; a build run from the checkout counts as godot-blood.
	const String installed = OS::get_singleton()->get_executable_path().get_file();
	const String helper = (installed.begins_with("godot-") ? installed : String("godot-blood")) + "-claude";
	print_line("Blood MCP: listening on " + url + ". To connect Claude Code, run " + helper + " in the project folder.");
}

void BloodMCPPlugin::_stop() {
	if (server.is_valid()) {
		remove_print_handler(&print_handler);
		server->stop();
		server.unref();
	}
	clients.clear();
}

void BloodMCPPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE:
			_start();
			break;
		case NOTIFICATION_INTERNAL_PROCESS:
			_poll();
			break;
		case NOTIFICATION_EXIT_TREE:
			_stop();
			break;
	}
}
