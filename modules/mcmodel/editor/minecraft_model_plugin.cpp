#include "minecraft_model_plugin.h"

#include "../minecraft_model.h"

#include "core/object/callable_mp.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_toaster.h"

static bool _looks_like_model(const String &p_path) {
	if (p_path.get_extension().to_lower() != "json") {
		return false;
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(FileAccess::get_file_as_string(p_path)) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary data = json->get_data();
	return data.get("elements", Variant()).get_type() == Variant::ARRAY || data.get("parent", Variant()).get_type() == Variant::STRING || data.get("textures", Variant()).get_type() == Variant::DICTIONARY;
}

void MinecraftModelContextMenu::get_options(const OptionsData &p_data) {
	// The base remembers the data that the callback is later handed.
	EditorContextMenuPlugin::get_options(p_data);
	const PackedStringArray files = p_data.get("selected_files", PackedStringArray());
	// Reading them all to show a menu would be slow for a very large selection.
	if (files.is_empty() || files.size() > 64) {
		return;
	}
	for (const String &file : files) {
		if (!_looks_like_model(file)) {
			return;
		}
	}
	add_context_menu_item("Create Mesh from Minecraft Model", callable_mp(this, &MinecraftModelContextMenu::_chosen), Ref<Texture2D>());
}

void MinecraftModelContextMenu::_chosen(const Variant &p_data) {
	const Dictionary data = p_data;
	const PackedStringArray files = data.get("selected_files", PackedStringArray());
	for (const String &file : files) {
		const String target = file.get_basename() + ".mesh";
		// A mesh made here before is rebuilt in place, so that scenes using it
		// change with it. Anything else of that name is not ours to replace.
		Ref<ArrayMesh> mesh;
		if (FileAccess::exists(target)) {
			mesh = ResourceLoader::load(target);
			if (mesh.is_null() || !mesh->has_meta("minecraft_source")) {
				EditorToaster::get_singleton()->popup_str(vformat(TTR("%s already exists and was not made from a Minecraft model. Move it first."), target), EditorToaster::SEVERITY_ERROR);
				continue;
			}
		} else {
			mesh.instantiate();
		}
		String error;
		if (MinecraftModel::build(mesh, file, Color(1, 1, 1), error) != OK) {
			EditorToaster::get_singleton()->popup_str(vformat("%s: %s", file.get_file(), error), EditorToaster::SEVERITY_ERROR);
			ERR_PRINT(vformat("MinecraftModel: %s: %s", file, error));
			continue;
		}
		if (ResourceSaver::save(mesh, target, ResourceSaver::FLAG_CHANGE_PATH) != OK) {
			EditorToaster::get_singleton()->popup_str(vformat(TTR("Could not save %s."), target), EditorToaster::SEVERITY_ERROR);
			continue;
		}
		EditorFileSystem::get_singleton()->update_file(target);
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Created %s"), target.get_file()));
	}
}

void MinecraftModelPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			context_menu.instantiate();
			add_context_menu_plugin(EditorContextMenuPlugin::CONTEXT_SLOT_FILESYSTEM, context_menu);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			remove_context_menu_plugin(context_menu);
			context_menu.unref();
		} break;
	}
}
