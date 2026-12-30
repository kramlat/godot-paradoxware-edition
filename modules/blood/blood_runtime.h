// Turns the project's .blood files into one shared library with the Blood
// toolchain, loads it, and offers each script's callbacks as plain C functions.
#pragma once

#include "sdk/shim.h"

#include "core/os/mutex.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"

// What a script file declares, read from its source.
struct BloodScriptInfo {
	struct Method {
		String name; // "ready", "process", "on_pressed"
		bool takes_state = false;
		bool takes_delta = false;
	};

	String ns;
	String state_type; // empty when the script has no init()
	Vector<Method> methods;

	static BloodScriptInfo parse(const String &p_source);
	const Method *find(const String &p_name) const;
};

class BloodRuntime {
public:
	struct Symbols {
		void *init = nullptr;
		void *drop = nullptr;
		HashMap<String, void *> methods;
	};

private:
	static BloodRuntime *singleton;

	Mutex mutex;
	String loaded_hash;
	String failed_hash;
	String last_output;
	int generation = 0;
	bool built_ok = false;

	HashMap<String, Symbols> scripts; // by res:// path
	int32_t (*thread_enter_fn)() = nullptr;
	int32_t (*trap_code_fn)() = nullptr;
	const char *(*trap_msg_fn)() = nullptr;

	Error load_library(const String &p_path, const HashMap<String, BloodScriptInfo> &p_infos, const Vector<String> &p_order);

public:
	static BloodRuntime *get_singleton() { return singleton; }
	static String find_compiler();

	// Builds (if the sources changed) and loads the library. Errors are printed
	// once per source state and kept for get_last_output().
	bool ensure_built(bool p_force = false);
	// Writes the sources the compiler sees, without building; returns the folder.
	String write_workspace();

	int get_generation() const { return generation; }
	String get_last_output() const { return last_output; }
	const Symbols *get_symbols(const String &p_path) const { return scripts.getptr(p_path); }

	void enter_thread();
	// Returns the message of a trap raised by the call just made, or empty.
	String take_trap();

	static const GdbApi *get_api();

	BloodRuntime() { singleton = this; }
	~BloodRuntime() { singleton = nullptr; }
};
