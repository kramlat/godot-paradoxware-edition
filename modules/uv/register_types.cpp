#include "register_types.h"

#include "editor/uv_editor_plugin.h"
#include "mesh_uvs.h"

#include "core/object/class_db.h"

void initialize_uv_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		// For tool scripts. The plugin itself must not be registered: the C#
		// glue generator makes one of every registered class, without a window.
		GDREGISTER_CLASS(MeshUVs);
		EditorPlugins::add_by_type<UVEditorPlugin>();
	}
}

void uninitialize_uv_module(ModuleInitializationLevel p_level) {
}
