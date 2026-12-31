#include "register_types.h"

#include "paint_canvas.h"
#include "paint_editor.h"
#include "paint_noise.h"
#include "vector_editor.h"

#include "core/object/class_db.h"

void initialize_paint_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_INTERNAL_CLASS(PaintCanvas);
		GDREGISTER_INTERNAL_CLASS(PaintPreview);
		GDREGISTER_INTERNAL_CLASS(PaintEditor);
		GDREGISTER_INTERNAL_CLASS(PaintContextMenu);
		GDREGISTER_INTERNAL_CLASS(PaintNoiseInspector);
		GDREGISTER_INTERNAL_CLASS(VectorEditor);
		EditorPlugins::add_by_type<PaintEditorPlugin>();
	}
}

void uninitialize_paint_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		// The clipboard holds an image; let it go while the engine still can.
		PaintCanvas::clear_clipboard();
	}
}
