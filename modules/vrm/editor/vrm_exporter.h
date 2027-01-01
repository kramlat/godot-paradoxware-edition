#pragma once

// Writes a humanoid scene as a VRM 1.0 model: the reverse of the importer. The
// skeleton has to use the humanoid profile's bone names, as imported and
// retargeted models do. Details come from the same places the importer puts
// them: the "vrm_meta" metadata on the root, expression animations in the
// AnimationPlayer, and the VRM nodes.

#include "core/object/ref_counted.h"
#include "editor/plugins/editor_plugin.h"

class EditorFileDialog;
class Node;

class VRMExporter : public RefCounted {
	GDCLASS(VRMExporter, RefCounted);

protected:
	static void _bind_methods();

public:
	// The scene is copied first, so nothing in it changes.
	Error export_scene(Node *p_root, const String &p_path);
};

// "Scene > Export As > VRM 1.0 Model".
class VRMExportPlugin : public EditorPlugin {
	GDCLASS(VRMExportPlugin, EditorPlugin);

	EditorFileDialog *dialog = nullptr;

	void _ask();
	void _export(const String &p_path);

public:
	virtual String get_plugin_name() const override { return "VRMExport"; }
	VRMExportPlugin();
};

void vrm_register_export_classes();
