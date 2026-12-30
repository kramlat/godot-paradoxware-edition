#include "register_types.h"

#include "blood_runtime.h"
#include "blood_script.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/blood_export.h"
#include "editor/blood_mcp.h"
#include "editor/claude_chat.h"
#endif

static BloodLanguage *blood_language = nullptr;
static Ref<ResourceFormatLoaderBlood> blood_loader;
static Ref<ResourceFormatSaverBlood> blood_saver;

void initialize_blood_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SERVERS) {
		GDREGISTER_CLASS(BloodScript);

		memnew(BloodRuntime);
		blood_language = memnew(BloodLanguage);
		ScriptServer::register_language(blood_language);

		blood_loader.instantiate();
		ResourceLoader::add_resource_format_loader(blood_loader);
		blood_saver.instantiate();
		ResourceSaver::add_resource_format_saver(blood_saver);
	}
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_INTERNAL_CLASS(BloodMCPPlugin);
		EditorPlugins::add_by_type<BloodMCPPlugin>();
		EditorPlugins::add_by_type<ClaudeChatPlugin>();
		EditorPlugins::add_by_type<BloodExportEditorPlugin>();
	}
#endif
}

void uninitialize_blood_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SERVERS) {
		return;
	}
	ResourceSaver::remove_resource_format_saver(blood_saver);
	blood_saver.unref();
	ResourceLoader::remove_resource_format_loader(blood_loader);
	blood_loader.unref();
	ScriptServer::unregister_language(blood_language);
	memdelete(blood_language);
	blood_language = nullptr;
	memdelete(BloodRuntime::get_singleton());
}
