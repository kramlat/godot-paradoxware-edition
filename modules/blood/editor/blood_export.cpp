#include "blood_export.h"

#include "../blood_runtime.h"

#include "core/object/class_db.h"
#include "editor/export/editor_export_platform.h"

void BloodExportPlugin::_message(const String &p_text) {
	const Ref<EditorExportPlatform> platform = get_export_platform();
	if (platform.is_valid()) {
		platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_ERROR, "Blood", p_text);
	}
}

void BloodExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	if (!BloodRuntime::has_scripts()) {
		return;
	}

	// The targets the Blood compiler has for Godot's platforms. It has none for
	// 32-bit machines, and macOS and iOS are not wired up yet.
	const bool x86_64 = p_features.has("x86_64");
	const bool arm64 = p_features.has("arm64");
	String target;
	Vector<String> tags;
	if (p_features.has("linux") || p_features.has("linuxbsd")) {
		target = x86_64 ? "linux-x64" : (arm64 ? "linux-arm64" : "");
	} else if (p_features.has("windows")) {
		target = x86_64 ? "windows-x64" : (arm64 ? "windows-arm64" : "");
	} else if (p_features.has("android") && arm64) {
		target = "android-arm64";
		tags.push_back("arm64-v8a");
	}
	if (target.is_empty()) {
		_message("Blood scripts cannot be exported to this platform and architecture yet, so they will not run in this build.");
		return;
	}

	String library;
	String output;
	Vector<String> scripts;
	if (BloodRuntime::get_singleton()->build_for_export(target, !p_debug, library, scripts, output) != OK) {
		ERR_PRINT("Blood build for " + target + " failed:\n" + output);
		_message("The scripts did not compile for " + target + "; the Output panel has the compiler's messages. Building for another system needs that system's linker and libraries.");
		return;
	}

	String manifest = library.get_file() + "\n";
	for (const String &path : scripts) {
		manifest += path + "\n";
	}
	add_file(BLOOD_EXPORT_MANIFEST, manifest.to_utf8_buffer(), false);
	add_shared_object(library, tags);
}

void BloodExportEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			exporter.instantiate();
			add_export_plugin(exporter);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			remove_export_plugin(exporter);
			exporter.unref();
		} break;
	}
}
