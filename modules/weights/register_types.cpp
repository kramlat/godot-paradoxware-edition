#include "register_types.h"

#include "editor/weight_paint_plugin.h"
#include "weight_painter.h"

#include "core/object/class_db.h"

void initialize_weights_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		// For tool scripts. The plugin itself must not be registered: the C#
		// glue generator makes one of every registered class, without a window.
		GDREGISTER_CLASS(WeightPainter);
		EditorPlugins::add_by_type<WeightPaintPlugin>();
	}
}

void uninitialize_weights_module(ModuleInitializationLevel p_level) {
}
