// The "Blood" scripting language as Godot sees it: script resources, their
// instances on nodes, and the loader and saver for .blood files.
#pragma once

#include "blood_runtime.h"

#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/editor_language.h"
#include "core/object/script_instance.h"
#include "core/object/script_language.h"
#include "core/templates/hash_set.h"

class BloodScript : public Script {
	GDCLASS(BloodScript, Script);

	String source;
	BloodScriptInfo info;
	HashSet<PlaceHolderScriptInstance *> placeholders;

protected:
	static void _bind_methods() {}
	virtual void _placeholder_erased(PlaceHolderScriptInstance *p_placeholder) override { placeholders.erase(p_placeholder); }

public:
	const BloodScriptInfo &get_info() const { return info; }
	// "_ready" and "_process" are the engine's names for ready and process.
	static String to_blood_name(const StringName &p_method) { return String(p_method).trim_prefix("_"); }

	virtual bool can_instantiate() const override;
	virtual Ref<Script> get_base_script() const override { return Ref<Script>(); }
	virtual StringName get_global_name() const override { return StringName(); }
	virtual bool inherits_script(const Ref<Script> &p_script) const override { return p_script.ptr() == this; }
	virtual StringName get_instance_base_type() const override { return SNAME("Node"); }
	virtual ScriptInstance *instance_create(Object *p_this) override;
	virtual PlaceHolderScriptInstance *placeholder_instance_create(Object *p_this) override;

	virtual bool has_source_code() const override { return !source.is_empty(); }
	virtual String get_source_code() const override { return source; }
	virtual void set_source_code(const String &p_code) override;
	virtual Error reload(bool p_keep_state = false) override;

#ifdef TOOLS_ENABLED
	virtual StringName get_doc_class_name() const override { return StringName(); }
	virtual Vector<DocData::ClassDoc> get_documentation() const override { return Vector<DocData::ClassDoc>(); }
	virtual String get_class_icon_path() const override { return String(); }
#endif

	virtual bool has_method(const StringName &p_method) const override { return info.find(to_blood_name(p_method)) != nullptr; }
	virtual MethodInfo get_method_info(const StringName &p_method) const override { return has_method(p_method) ? MethodInfo(p_method) : MethodInfo(); }

	virtual bool is_tool() const override { return false; }
	virtual bool is_script_valid() const override { return true; }
	virtual bool is_abstract() const override { return false; }
	virtual ScriptLanguage *get_language() const override;

	virtual bool has_script_signal(const StringName &p_signal) const override { return false; }
	virtual void get_script_signal_list(List<MethodInfo> *r_signals) const override {}
	virtual bool get_property_default_value(const StringName &p_property, Variant &r_value) const override { return false; }
	virtual void get_script_method_list(List<MethodInfo> *r_list) const override;
	virtual void get_script_property_list(List<PropertyInfo> *r_list) const override {}
	virtual const Variant get_rpc_config() const override { return Variant(); }
};

class BloodInstance : public ScriptInstance {
	Object *owner = nullptr;
	Ref<BloodScript> script;
	uint64_t state = 0;
	int generation = 0; // of the library the state belongs to
	HashSet<String> trapped; // callbacks switched off after a trap, until a rebuild

	void _drop_state();

public:
	virtual bool set(const StringName &p_name, const Variant &p_value) override { return false; }
	virtual bool get(const StringName &p_name, Variant &r_ret) const override { return false; }
	virtual void get_property_list(List<PropertyInfo> *r_properties) const override {}
	virtual Variant::Type get_property_type(const StringName &p_name, bool *r_is_valid = nullptr) const override;
	virtual void validate_property(PropertyInfo &p_property) const override {}
	virtual bool property_can_revert(const StringName &p_name) const override { return false; }
	virtual bool property_get_revert(const StringName &p_name, Variant &r_ret) const override { return false; }
	virtual Object *get_owner() override { return owner; }
	virtual void get_method_list(List<MethodInfo> *r_list) const override { script->get_script_method_list(r_list); }
	virtual bool has_method(const StringName &p_method) const override { return script->has_method(p_method); }
	virtual Variant callp(const StringName &p_method, const Variant **p_args, int p_argcount, Callable::CallError &r_error) override;
	virtual void notification(int p_notification, bool p_reversed = false) override {}
	virtual Script *get_script() const override { return script.ptr(); }
	virtual ScriptLanguage *get_language() override;

	BloodInstance(Object *p_owner, const Ref<BloodScript> &p_script) :
			owner(p_owner), script(p_script) {}
	~BloodInstance() { _drop_state(); }
};

#ifdef TOOLS_ENABLED
// What the script editor needs to know about Blood.
class BloodEditorLanguage : public EditorLanguage {
public:
	virtual const Vector<String> get_reserved_words() const override;
	virtual bool is_control_flow_keyword(const String &p_string) const override;
	virtual const Vector<String> get_comment_delimiters() const override { return { "//" }; }
	virtual const Vector<String> get_doc_comment_delimiters() const override { return { "///" }; }
	virtual const Vector<String> get_string_delimiters() const override { return { "\" \"" }; }
};
#endif

class BloodLanguage : public ScriptLanguage {
	static BloodLanguage *singleton;
#ifdef TOOLS_ENABLED
	mutable BloodEditorLanguage editor_language;
#endif

public:
	static BloodLanguage *get_singleton() { return singleton; }
	static String make_source(const String &p_name);

	virtual String get_name() const override { return "Blood"; }
	virtual void init() override {}
	virtual String get_type() const override { return "BloodScript"; }
	virtual String get_extension() const override { return "blood"; }
	virtual void finish() override {}

#ifdef TOOLS_ENABLED
	virtual EditorLanguage *get_editor_language() const override { return &editor_language; }
#endif

	virtual Ref<Script> make_template(const String &p_template, const String &p_class_name, const String &p_base_class_name) const override;
	virtual Vector<ScriptTemplate> get_built_in_templates(const StringName &p_object) override;
	virtual bool is_using_templates() override { return true; }
	virtual bool supports_builtin_mode() const override { return false; }
	virtual String make_function(const String &p_class, const String &p_name, const PackedStringArray &p_args) const override;
	virtual void add_global_constant(const StringName &p_variable, const Variant &p_value) override {}

	virtual String debug_get_error() const override { return String(); }
	virtual int debug_get_stack_level_count() const override { return 0; }
	virtual int debug_get_stack_level_line(int p_level) const override { return 0; }
	virtual String debug_get_stack_level_function(int p_level) const override { return String(); }
	virtual String debug_get_stack_level_source(int p_level) const override { return String(); }
	virtual void debug_get_stack_level_locals(int p_level, List<String> *r_locals, List<Variant> *r_values, int p_max_subitems = -1, int p_max_depth = -1) override {}
	virtual void debug_get_stack_level_members(int p_level, List<String> *r_members, List<Variant> *r_values, int p_max_subitems = -1, int p_max_depth = -1) override {}
	virtual void debug_get_globals(List<String> *r_globals, List<Variant> *r_values, int p_max_subitems = -1, int p_max_depth = -1) override {}
	virtual String debug_parse_stack_level_expression(int p_level, const String &p_expression, int p_max_subitems = -1, int p_max_depth = -1) override { return String(); }

	virtual void reload_all_scripts() override;
	virtual void reload_scripts(const Array &p_scripts) override;
	virtual void reload_tool_script(const Ref<Script> &p_script) override;

	virtual void get_public_functions(List<MethodInfo> *r_functions) const override {}
	virtual void get_public_constants(List<Pair<String, Variant>> *r_constants) const override {}
	virtual void get_public_annotations(List<MethodInfo> *r_annotations) const override {}

	virtual void profiling_start() override {}
	virtual void profiling_stop() override {}
	virtual void profiling_set_save_native_calls(bool p_enable) override {}
	virtual int profiling_get_accumulated_data(ProfilingInfo *r_info_arr, int p_info_max) override { return 0; }
	virtual int profiling_get_frame_data(ProfilingInfo *r_info_arr, int p_info_max) override { return 0; }

	BloodLanguage() { singleton = this; }
	~BloodLanguage() { singleton = nullptr; }
};

class ResourceFormatLoaderBlood : public ResourceFormatLoader {
	GDSOFTCLASS(ResourceFormatLoaderBlood, ResourceFormatLoader);

public:
	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override;
	virtual void get_recognized_extensions(List<String> *p_extensions) const override { p_extensions->push_back("blood"); }
	virtual bool handles_type(const String &p_type) const override { return p_type == "Script" || p_type == "BloodScript"; }
	virtual String get_resource_type(const String &p_path) const override { return p_path.get_extension().to_lower() == "blood" ? "BloodScript" : ""; }
};

class ResourceFormatSaverBlood : public ResourceFormatSaver {
	GDSOFTCLASS(ResourceFormatSaverBlood, ResourceFormatSaver);

public:
	virtual Error save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags = 0) override;
	virtual void get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const override;
	virtual bool recognize(const Ref<Resource> &p_resource) const override;
};
