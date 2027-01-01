#include "register_types.h"

#include "minecraft_model.h"

#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/minecraft_model_plugin.h"
#endif // TOOLS_ENABLED

void initialize_mcmodel_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(MinecraftModel);
	}
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_INTERNAL_CLASS(MinecraftModelContextMenu);
		EditorPlugins::add_by_type<MinecraftModelPlugin>();
	}
#endif // TOOLS_ENABLED
}

void uninitialize_mcmodel_module(ModuleInitializationLevel p_level) {
}
