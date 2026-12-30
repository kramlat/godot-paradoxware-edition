// Compiles a project's Blood scripts for an export and ships the library with
// the game, which has no toolchain of its own.
#pragma once

#include "editor/export/editor_export_plugin.h"
#include "editor/plugins/editor_plugin.h"

class BloodExportPlugin : public EditorExportPlugin {
	GDCLASS(BloodExportPlugin, EditorExportPlugin);

	void _message(const String &p_text);

protected:
	virtual void _export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) override;

public:
	virtual String get_name() const override { return "Blood"; }
};

class BloodExportEditorPlugin : public EditorPlugin {
	GDCLASS(BloodExportEditorPlugin, EditorPlugin);

	Ref<BloodExportPlugin> exporter;

protected:
	void _notification(int p_what);
};
