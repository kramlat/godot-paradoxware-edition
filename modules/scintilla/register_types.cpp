#include "register_types.h"

#include "core/object/class_db.h"
#include "godot_platform.h"
#include "language_servers.h"
#include "scintilla_editors.h"
#include "scintilla_minimap.h"
#include "scintilla_view.h"

void initialize_scintilla_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_INTERNAL_CLASS(ScintillaView);
		GDREGISTER_INTERNAL_CLASS(ScintillaMinimap);
		EditorPlugins::add_by_type<ScintillaEditorPlugin>();
	}
}

void uninitialize_scintilla_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		// Let go of the font while the text server still exists.
		scintilla_godot_set_code_font(Ref<Font>());
		// The editors are gone by now, so nothing still points at a server.
		stop_language_servers();
	}
}
