#include "blood_script.h"

#include "core/config/engine.h"
#include "core/io/file_access.h"
#include "core/string/print_string.h"

BloodLanguage *BloodLanguage::singleton = nullptr;

// ---- script ----

bool BloodScript::can_instantiate() const {
	// Game code does not run inside the editor; nodes there get a placeholder.
	return !Engine::get_singleton()->is_editor_hint();
}

ScriptInstance *BloodScript::instance_create(Object *p_this) {
	BloodRuntime::get_singleton()->ensure_built();
	BloodInstance *instance = memnew(BloodInstance(p_this, Ref<BloodScript>(this)));
	p_this->set_script_instance(instance);
	return instance;
}

PlaceHolderScriptInstance *BloodScript::placeholder_instance_create(Object *p_this) {
	PlaceHolderScriptInstance *p = memnew(PlaceHolderScriptInstance(BloodLanguage::get_singleton(), Ref<Script>(this), p_this));
	placeholders.insert(p);
	return p;
}

void BloodScript::set_source_code(const String &p_code) {
	source = p_code;
	info = BloodScriptInfo::parse(source);
}

Error BloodScript::reload(bool p_keep_state) {
	info = BloodScriptInfo::parse(source);
	return OK;
}

ScriptLanguage *BloodScript::get_language() const {
	return BloodLanguage::get_singleton();
}

void BloodScript::get_script_method_list(List<MethodInfo> *r_list) const {
	for (const BloodScriptInfo::Method &m : info.methods) {
		const bool engine_callback = m.name == "ready" || m.name == "process" || m.name == "physics_process";
		r_list->push_back(MethodInfo(engine_callback ? "_" + m.name : m.name));
	}
}

// ---- instance ----

Variant::Type BloodInstance::get_property_type(const StringName &p_name, bool *r_is_valid) const {
	if (r_is_valid) {
		*r_is_valid = false;
	}
	return Variant::NIL;
}

ScriptLanguage *BloodInstance::get_language() {
	return BloodLanguage::get_singleton();
}

void BloodInstance::_drop_state() {
	BloodRuntime *rt = BloodRuntime::get_singleton();
	// State made by an older library cannot be handed to the new one.
	if (state != 0 && rt && generation == rt->get_generation()) {
		const BloodRuntime::Symbols *s = rt->get_symbols(script->get_path());
		if (s && s->drop) {
			((bool (*)(uint64_t))s->drop)(state);
		}
	}
	state = 0;
}

Variant BloodInstance::callp(const StringName &p_method, const Variant **p_args, int p_argcount, Callable::CallError &r_error) {
	const String name = BloodScript::to_blood_name(p_method);
	const BloodScriptInfo::Method *method = script->get_info().find(name);
	if (!method) {
		r_error.error = Callable::CallError::CALL_ERROR_INVALID_METHOD;
		return Variant();
	}
	r_error.error = Callable::CallError::CALL_OK;

	BloodRuntime *rt = BloodRuntime::get_singleton();
	const BloodRuntime::Symbols *s = rt->get_symbols(script->get_path());
	if (!s) {
		return Variant(); // the build failed; that was reported already
	}
	if (generation != rt->get_generation()) {
		generation = rt->get_generation();
		state = 0;
		trapped.clear();
	}
	if (trapped.has(name)) {
		return Variant();
	}
	void *const *fn = s->methods.getptr(name);
	if (!fn || !*fn) {
		return Variant();
	}
	rt->enter_thread();
	if (method->takes_state && state == 0 && s->init) {
		state = ((uint64_t (*)())s->init)();
		const String trap = rt->take_trap();
		if (!trap.is_empty()) {
			trapped.insert(name);
			ERR_PRINT(vformat("Blood trap in %s init(): %s", script->get_path(), trap));
			return Variant();
		}
	}

	const uint64_t id = (uint64_t)owner->get_instance_id();
	const String path = script->get_path();
	// Anything the call does may free this node and this instance with it.
	const ObjectID self = owner->get_instance_id();
	int32_t result;
	if (method->takes_delta) {
		const double delta = p_argcount > 0 ? (double)*p_args[0] : 0.0;
		result = ((int32_t (*)(uint64_t, uint64_t, double))*fn)(state, id, delta);
	} else {
		result = ((int32_t (*)(uint64_t, uint64_t))*fn)(state, id);
	}

	if (result == 0) {
		const String trap = rt->take_trap();
		if (!trap.is_empty()) {
			ERR_PRINT(vformat("Blood trap in %s %s(): %s", path, name, trap));
			if (ObjectDB::get_instance(self)) {
				trapped.insert(name);
				state = 0;
			}
		}
	}
	return Variant();
}

// ---- language ----

#ifdef TOOLS_ENABLED
const Vector<String> BloodEditorLanguage::get_reserved_words() const {
	return { "namespace", "pub", "priv", "fn", "struct", "enum", "let", "if", "else", "match", "for", "while", "loop",
		"in", "is", "return", "break", "continue", "needs", "fails", "fail", "provide", "service", "layer", "extern",
		"trait", "impl", "move", "mut", "test", "type", "where", "requires", "ensures", "try", "catch", "defer",
		"errdefer", "true", "false", "linear", "shareable", "default", "from", "view", "with" };
}

bool BloodEditorLanguage::is_control_flow_keyword(const String &p_string) const {
	return p_string == "if" || p_string == "else" || p_string == "match" || p_string == "for" || p_string == "while" ||
			p_string == "loop" || p_string == "return" || p_string == "break" || p_string == "continue";
}
#endif

String BloodLanguage::make_source(const String &p_name) {
	return "namespace game." + p_name.to_snake_case().validate_ascii_identifier() + "\n\n"
			"pub fn ready(node: godot.Node) needs { godot.Engine } {\n"
			"    godot.print(\"ready\")\n"
			"}\n\n"
			"pub fn process(node: godot.Node, delta: f64) needs { godot.Engine } {\n"
			"}\n";
}

Ref<Script> BloodLanguage::make_template(const String &p_template, const String &p_class_name, const String &p_base_class_name) const {
	Ref<BloodScript> script;
	script.instantiate();
	script->set_source_code(make_source(p_class_name));
	return script;
}

Vector<ScriptLanguage::ScriptTemplate> BloodLanguage::get_built_in_templates(const StringName &p_object) {
	Vector<ScriptTemplate> templates;
	if (p_object == SNAME("Node")) {
		ScriptTemplate t;
		t.inherit = "Node";
		t.name = "Default";
		t.description = "ready and process callbacks";
		templates.push_back(t);
	}
	return templates;
}

String BloodLanguage::make_function(const String &p_class, const String &p_name, const PackedStringArray &p_args) const {
	String name = p_name.trim_prefix("_");
	if (!name.begins_with("on_")) {
		name = "on_" + name;
	}
	return "pub fn " + name + "(node: godot.Node) needs { godot.Engine } {\n}\n";
}

void BloodLanguage::reload_all_scripts() {
	BloodRuntime::get_singleton()->ensure_built();
}

void BloodLanguage::reload_scripts(const Array &p_scripts) {
	for (int i = 0; i < p_scripts.size(); i++) {
		reload_tool_script(p_scripts[i]);
	}
}

void BloodLanguage::reload_tool_script(const Ref<Script> &p_script) {
	Ref<BloodScript> script = p_script;
	if (script.is_valid() && !script->get_path().is_empty()) {
		script->set_source_code(FileAccess::get_file_as_string(script->get_path()));
		BloodRuntime::get_singleton()->ensure_built();
	}
}

// ---- loading and saving ----

Ref<Resource> ResourceFormatLoaderBlood::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	Error err = OK;
	const String source = FileAccess::get_file_as_string(p_path, &err);
	if (r_error) {
		*r_error = err;
	}
	ERR_FAIL_COND_V_MSG(err != OK, Ref<Resource>(), "Blood: cannot read " + p_path);
	Ref<BloodScript> script;
	script.instantiate();
	script->set_path(p_original_path.is_empty() ? p_path : p_original_path);
	script->set_source_code(source);
	return script;
}

Error ResourceFormatSaverBlood::save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags) {
	Ref<BloodScript> script = p_resource;
	ERR_FAIL_COND_V(script.is_null(), ERR_INVALID_PARAMETER);
	{
		Error err = OK;
		Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE, &err);
		ERR_FAIL_COND_V_MSG(err != OK, err, "Blood: cannot save " + p_path);
		f->store_string(script->get_source_code());
	}
	// Building on save puts compile errors in the Output panel right away.
	if (Engine::get_singleton()->is_editor_hint()) {
		BloodRuntime::get_singleton()->ensure_built();
	}
	return OK;
}

void ResourceFormatSaverBlood::get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const {
	if (recognize(p_resource)) {
		p_extensions->push_back("blood");
	}
}

bool ResourceFormatSaverBlood::recognize(const Ref<Resource> &p_resource) const {
	return Object::cast_to<BloodScript>(p_resource.ptr()) != nullptr;
}
