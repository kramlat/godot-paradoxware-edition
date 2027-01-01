#pragma once

// "Create Mesh from Minecraft Model" on .json files in the FileSystem dock.

#include "editor/inspector/editor_context_menu_plugin.h"
#include "editor/plugins/editor_plugin.h"

class MinecraftModelContextMenu : public EditorContextMenuPlugin {
	GDCLASS(MinecraftModelContextMenu, EditorContextMenuPlugin);

	void _chosen(const Variant &p_data);

protected:
	static void _bind_methods() {}

public:
	virtual void get_options(const OptionsData &p_data) override;
};

class MinecraftModelPlugin : public EditorPlugin {
	GDCLASS(MinecraftModelPlugin, EditorPlugin);

	Ref<MinecraftModelContextMenu> context_menu;

protected:
	void _notification(int p_what);

public:
	virtual String get_plugin_name() const override { return "MinecraftModel"; }
};
