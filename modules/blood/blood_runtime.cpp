#include "blood_runtime.h"

#include "blood_sdk.gen.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/string/print_string.h"

BloodRuntime *BloodRuntime::singleton = nullptr;

// ---- reading a script's declarations ----

static bool _is_ident(char32_t c) {
	return c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static String _ident_at(const String &p_text, int p_from) {
	int i = p_from;
	while (i < p_text.length() && (p_text[i] == ' ' || p_text[i] == '\t')) {
		i++;
	}
	int start = i;
	while (i < p_text.length() && (_is_ident(p_text[i]) || p_text[i] == '.')) {
		i++;
	}
	return p_text.substr(start, i - start);
}

BloodScriptInfo BloodScriptInfo::parse(const String &p_source) {
	BloodScriptInfo info;
	// Offsets of each line that starts at column 0, so only top-level items count.
	int pos = 0;
	while (pos < p_source.length()) {
		int end = p_source.find_char('\n', pos);
		if (end < 0) {
			end = p_source.length();
		}
		const String line = p_source.substr(pos, end - pos);

		if (info.ns.is_empty() && line.begins_with("namespace ")) {
			info.ns = _ident_at(line, 10);
		} else if (line.begins_with("pub fn ")) {
			const String name = _ident_at(line, 7);
			const int open = p_source.find_char('(', pos);
			const int close = open < 0 ? -1 : p_source.find_char(')', open);
			if (close >= 0) {
				const String params = p_source.substr(open + 1, close - open - 1);
				if (name == "init") {
					const int arrow = p_source.find("->", close);
					if (arrow >= 0 && params.strip_edges().is_empty()) {
						info.state_type = _ident_at(p_source, arrow + 2);
					}
				} else if (name == "ready" || name == "process" || name == "physics_process" || name.begins_with("on_")) {
					Method m;
					m.name = name;
					m.takes_state = params.contains("mut ");
					m.takes_delta = name == "process" || name == "physics_process";
					info.methods.push_back(m);
				}
			}
		}
		pos = end + 1;
	}
	return info;
}

const BloodScriptInfo::Method *BloodScriptInfo::find(const String &p_name) const {
	for (const Method &m : methods) {
		if (m.name == p_name) {
			return &m;
		}
	}
	return nullptr;
}

// ---- building ----

#ifdef TOOLS_ENABLED
static void _collect(const String &p_dir, Vector<String> &r_files) {
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return;
	}
	da->list_dir_begin();
	for (String name = da->get_next(); !name.is_empty(); name = da->get_next()) {
		if (name.begins_with(".")) {
			continue;
		}
		const String path = p_dir.path_join(name);
		if (da->current_is_dir()) {
			_collect(path, r_files);
		} else if (name.get_extension() == "blood") {
			r_files.push_back(path);
		}
	}
}

static Error _write_if_changed(const String &p_path, const String &p_text) {
	if (FileAccess::exists(p_path) && FileAccess::get_file_as_string(p_path) == p_text) {
		return OK;
	}
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	ERR_FAIL_COND_V_MSG(f.is_null(), ERR_CANT_CREATE, "Blood: cannot write " + p_path);
	f->store_string(p_text);
	return OK;
}

// Removes .blood files left over from scripts that were renamed or deleted.
static void _prune(const String &p_dir, const HashSet<String> &p_keep) {
	Vector<String> found;
	_collect(p_dir, found);
	for (const String &path : found) {
		if (!p_keep.has(path)) {
			DirAccess::remove_absolute(path);
		}
	}
}

static String _sdk(const unsigned char *p_data) {
	return String::utf8((const char *)p_data);
}

String BloodRuntime::find_compiler() {
	const String env = OS::get_singleton()->get_environment("BLOOD_BIN");
	if (!env.is_empty()) {
		return env;
	}
	const String home = OS::get_singleton()->get_environment("HOME").path_join(".blood/bin/blood");
	if (FileAccess::exists(home)) {
		return home;
	}
	return "blood";
}

static String _glue(const Vector<String> &p_order, const HashMap<String, BloodScriptInfo> &p_infos) {
	String g = "namespace glue.exports\n\n"
			   "@export(\"gdb_bind\")\n"
			   "pub fn bind(api: u64) needs { godot.Engine } { godot.Engine.set_api(api) }\n";
	for (int i = 0; i < p_order.size(); i++) {
		const BloodScriptInfo &info = p_infos[p_order[i]];
		const String n = itos(i);
		const String state = info.state_type.contains(".") ? info.state_type : info.ns + "." + info.state_type;
		g += "\n// " + p_order[i] + "\n";
		if (!info.state_type.is_empty()) {
			g += "@export(\"gdb_s" + n + "_init\")\n"
				 "pub fn s" + n + "_init() -> u64 {\n"
				 "    match std.hot.try_box_new(" + info.ns + ".init()) { .Ok(h) => h, .Err(_) => 0 }\n"
				 "}\n";
			g += "@export(\"gdb_s" + n + "_drop\")\n"
				 "pub fn s" + n + "_drop(h: u64) -> bool { std.hot.try_box_drop<" + state + ">(h) }\n";
		}
		for (const BloodScriptInfo::Method &m : info.methods) {
			const bool with_state = m.takes_state && !info.state_type.is_empty();
			g += "@export(\"gdb_s" + n + "_" + m.name + "\")\n";
			g += "pub fn s" + n + "_" + m.name + "(h: u64, node: u64" + (m.takes_delta ? ", delta: f64" : "") + ") -> i32 needs { godot.Engine } {\n";
			if (with_state) {
				g += "    let .Some(state) = std.hot.try_box_take<" + state + ">(h) else { return 2 }\n";
			}
			g += "    " + info.ns + "." + m.name + "(godot.Node { id: node }";
			g += with_state ? ", mut state" : "";
			g += m.takes_delta ? ", delta" : "";
			g += ")\n";
			if (with_state) {
				g += "    let _ = std.hot.try_box_put(h, move state)\n";
			}
			g += "    1\n}\n";
		}
	}
	return g;
}

// The compiler's view of the project: the engine package and a copy of every
// script. The editor's language server reads it too.
String BloodRuntime::write_workspace() {
	MutexLock lock(mutex);
	const String work = ProjectSettings::get_singleton()->globalize_path("res://.godot/blood/src");
	Vector<String> files;
	_collect("res://", files);

	_write_if_changed(work.path_join("workspace.blood"), "Workspace { members: [\"godot\", \"game\", \"glue\"] }\n");
	_write_if_changed(work.path_join("godot/package.blood"),
			"Package {\n    name: \"godot\"\n    src: \".\"\n    deps: []\n    ffi: Ffi {\n        symbols: [\"gdb_*\"]\n"
			"        common: Link { include_dirs: [\".\"] }\n"
			"        linux: Link { c_sources: [\"shim.c\"], c_flags: [\"-std=c11\", \"-Wall\"] }\n    }\n}\n");
	_write_if_changed(work.path_join("godot/godot.blood"), _sdk(BLOOD_SDK_GODOT_BLOOD));
	_write_if_changed(work.path_join("godot/shim.c"), _sdk(BLOOD_SDK_SHIM_C));
	_write_if_changed(work.path_join("godot/shim.h"), _sdk(BLOOD_SDK_SHIM_H));
	_write_if_changed(work.path_join("game/package.blood"),
			"Package { name: \"game\", src: \".\", deps: [Dep { name: \"godot\", allow_ffi: true }] }\n");
	_write_if_changed(work.path_join("glue/package.blood"),
			"Package {\n    name: \"glue\"\n    src: \".\"\n"
			"    deps: [Dep { name: \"godot\", allow_ffi: true }, Dep { name: \"game\", allow_ffi: true }]\n"
			"    ffi: Ffi { symbols: [\"gdb_*\"] }\n}\n");

	HashSet<String> keep;
	keep.insert(work.path_join("game/package.blood")); // the manifest is ours, not a stale script
	for (const String &path : files) {
		const String copy = work.path_join("game").path_join(path.trim_prefix("res://"));
		keep.insert(copy);
		_write_if_changed(copy, FileAccess::get_file_as_string(path));
	}
	_prune(work.path_join("game"), keep);
	return work;
}

// Every script with something to call, and a hash of all that goes into the
// library. False when the project has no .blood files at all.
static bool _read_scripts(HashMap<String, BloodScriptInfo> &r_infos, Vector<String> &r_order, String &r_hash) {
	Vector<String> files;
	_collect("res://", files);
	files.sort();
	if (files.is_empty()) {
		return false;
	}

	String all = _sdk(BLOOD_SDK_GODOT_BLOOD) + _sdk(BLOOD_SDK_SHIM_C) + _sdk(BLOOD_SDK_SHIM_H);
	for (const String &path : files) {
		const String text = FileAccess::get_file_as_string(path);
		all += path + "\n" + text;
		const BloodScriptInfo info = BloodScriptInfo::parse(text);
		if (!info.ns.is_empty() && (!info.methods.is_empty() || !info.state_type.is_empty())) {
			r_infos[path] = info;
			r_order.push_back(path);
		}
	}
	r_hash = all.sha256_text().substr(0, 16);
	return true;
}

// Runs the toolchain on the workspace. r_output gets what the compiler said,
// with the paths turned back into the project's.
static Error _compile(const String &p_lib, const Vector<String> &p_options, String &r_output) {
	const String root = ProjectSettings::get_singleton()->globalize_path("res://.godot/blood");
	const String work = root.path_join("src");
	DirAccess::make_dir_recursive_absolute(p_lib.get_base_dir());

	// OS::execute has no working directory, so a tiny shell changes into it.
	// It also collects the output: asking OS::execute for a pipe would send
	// the arguments through a second shell that expands "$1" and friends.
	const String log = root.path_join("build.log");
	List<String> args;
	args.push_back("-c");
	args.push_back("cd \"$1\" || exit 1; log=$2; shift 2; exec \"$@\" >\"$log\" 2>&1");
	args.push_back("sh");
	args.push_back(work);
	args.push_back(log);
	args.push_back(BloodRuntime::find_compiler());
	args.push_back("build");
	args.push_back("glue.exports");
	args.push_back("--emit");
	args.push_back("cdylib");
	for (const String &option : p_options) {
		args.push_back(option);
	}
	args.push_back("-o");
	args.push_back(p_lib);

	int exit_code = -1;
	const Error err = OS::get_singleton()->execute("/bin/sh", args, nullptr, &exit_code);
	const String output = FileAccess::get_file_as_string(log);
	r_output = output.replace("--> game/", "--> res://").replace(" game/", " res://").replace("(game/", "(res://").strip_edges();
	if (err != OK || exit_code != 0 || !FileAccess::exists(p_lib)) {
		if (exit_code == 127) {
			r_output += "\nThe Blood toolchain was not found. Install it from blood-lang.org, or set BLOOD_BIN.";
		}
		return FAILED;
	}
	return OK;
}

bool BloodRuntime::has_scripts() {
	Vector<String> files;
	_collect("res://", files);
	return !files.is_empty();
}

bool BloodRuntime::ensure_built(bool p_force) {
	MutexLock lock(mutex);

	HashMap<String, BloodScriptInfo> infos;
	Vector<String> order; // scripts that have something to call
	String hash;
	if (!_read_scripts(infos, order, hash)) {
		return false;
	}
	if (!p_force) {
		if (hash == loaded_hash) {
			return true;
		}
		if (hash == failed_hash) {
			return false;
		}
	}

	const String root = ProjectSettings::get_singleton()->globalize_path("res://.godot/blood");
	const String lib = root.path_join("lib").path_join("scripts_" + hash + ".so");

	if (!FileAccess::exists(lib) || p_force) {
		(void)write_workspace();
		_write_if_changed(root.path_join("src/glue/exports.blood"), _glue(order, infos));
		if (_compile(lib, { "--dev" }, last_output) != OK) {
			failed_hash = hash;
			built_ok = false;
			ERR_PRINT("Blood build failed:\n" + last_output);
			return false;
		}
	}

	if (load_library(lib, infos, order) != OK) {
		failed_hash = hash;
		built_ok = false;
		return false;
	}
	loaded_hash = hash;
	failed_hash = String();
	built_ok = true;
	print_line(vformat("Blood: built %d script(s).", order.size()));
	return true;
}

Error BloodRuntime::build_for_export(const String &p_target, bool p_release, String &r_library, Vector<String> &r_scripts, String &r_output) {
	MutexLock lock(mutex);

	HashMap<String, BloodScriptInfo> infos;
	String hash;
	if (!_read_scripts(infos, r_scripts, hash)) {
		return ERR_FILE_NOT_FOUND;
	}

	const String prefix = p_target.begins_with("windows") ? "" : "lib";
	const String suffix = p_target.begins_with("windows") ? ".dll" : (p_target.begins_with("macos") ? ".dylib" : ".so");
	const String mode = p_release ? "release" : "dev";
	const String root = ProjectSettings::get_singleton()->globalize_path("res://.godot/blood");
	r_library = root.path_join("export").path_join(p_target + "-" + mode).path_join(prefix + "blood_scripts_" + hash + suffix);

	(void)write_workspace();
	_write_if_changed(root.path_join("src/glue/exports.blood"), _glue(r_scripts, infos));
	return _compile(r_library, { "--" + mode, "--target", p_target }, r_output);
}
#else
bool BloodRuntime::ensure_built(bool p_force) {
	MutexLock lock(mutex);
	if (built_ok) {
		return true;
	}
	// One try: nothing can change in an exported game.
	if (!failed_hash.is_empty() || !FileAccess::exists(BLOOD_EXPORT_MANIFEST)) {
		return false;
	}
	failed_hash = "export";

	Vector<String> lines = FileAccess::get_file_as_string(BLOOD_EXPORT_MANIFEST).split("\n", false);
	ERR_FAIL_COND_V_MSG(lines.is_empty(), false, "Blood: the export's list of scripts is empty.");
	const String lib = lines[0];
	lines.remove_at(0);

	HashMap<String, BloodScriptInfo> infos;
	for (const String &path : lines) {
		infos[path] = BloodScriptInfo::parse(FileAccess::get_file_as_string(path));
	}
	// A bare file name: the engine looks beside the game, where exports put it.
	if (load_library(lib, infos, lines) != OK) {
		return false;
	}
	failed_hash = String();
	built_ok = true;
	return true;
}
#endif

Error BloodRuntime::load_library(const String &p_path, const HashMap<String, BloodScriptInfo> &p_infos, const Vector<String> &p_order) {
	// Old libraries stay loaded: their runtime may still own threads and memory.
	void *handle = nullptr;
	const Error err = OS::get_singleton()->open_dynamic_library(p_path, handle);
	ERR_FAIL_COND_V_MSG(err != OK, err, "Blood: cannot load " + p_path);

	auto symbol = [&](const String &p_name) -> void * {
		void *s = nullptr;
		OS::get_singleton()->get_dynamic_library_symbol_handle(handle, p_name, s, true);
		return s;
	};

	void (*bind)(uint64_t) = (void (*)(uint64_t))symbol("gdb_bind");
	ERR_FAIL_NULL_V_MSG(bind, ERR_CANT_RESOLVE, "Blood: the library has no gdb_bind.");
	thread_enter_fn = (int32_t (*)())symbol("blood_thread_enter");
	trap_code_fn = (int32_t (*)())symbol("blood_last_trap_code");
	trap_msg_fn = (const char *(*)())symbol("blood_last_trap_msg");

	scripts.clear();
	for (int i = 0; i < p_order.size(); i++) {
		const BloodScriptInfo &info = p_infos[p_order[i]];
		const String prefix = "gdb_s" + itos(i) + "_";
		Symbols s;
		s.init = symbol(prefix + "init");
		s.drop = symbol(prefix + "drop");
		for (const BloodScriptInfo::Method &m : info.methods) {
			s.methods[m.name] = symbol(prefix + m.name);
		}
		scripts[p_order[i]] = s;
	}

	generation++;
	enter_thread();
	bind((uint64_t)(uintptr_t)get_api());
	return OK;
}

void BloodRuntime::enter_thread() {
	static thread_local int entered = 0;
	if (entered != generation && thread_enter_fn) {
		thread_enter_fn();
		entered = generation;
	}
}

String BloodRuntime::take_trap() {
	if (!trap_code_fn || trap_code_fn() == 0) {
		return String();
	}
	const char *msg = trap_msg_fn ? trap_msg_fn() : nullptr;
	return msg ? String::utf8(msg) : "trap " + itos(trap_code_fn());
}
