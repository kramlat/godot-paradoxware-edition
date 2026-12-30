#include "language_servers.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "editor/settings/editor_settings.h"

#include "modules/modules_enabled.gen.h"
#ifdef MODULE_BLOOD_ENABLED
#include "../blood/blood_runtime.h"
#endif

namespace {

struct Server {
	LspClient *client = nullptr;
	bool failed = false;
};

Server csharp;
Server blood;

// A server that died is started again, unless it never got going.
bool wants_start(Server &r_server) {
	if (r_server.failed) {
		return false;
	}
	if (r_server.client && !r_server.client->is_alive()) {
		if (OS::get_singleton()->get_ticks_msec() - r_server.client->get_started_at() < 30000) {
			r_server.failed = true;
		}
		// Editors still point at the old client, so it is restarted in place.
		return !r_server.failed;
	}
	return !r_server.client;
}

void start(Server &r_server, const String &p_name, const String &p_root, const String &p_log, const Vector<String> &p_command) {
	if (!r_server.client) {
		r_server.client = memnew(LspClient);
	} else {
		*r_server.client = LspClient();
	}
	if (!r_server.client->start(p_name, p_root, p_log, p_command)) {
		r_server.failed = true;
	}
}

bool has_project_file(const String &p_dir) {
	for (const String &file : DirAccess::get_files_at(p_dir)) {
		const String extension = file.get_extension();
		if (extension == "sln" || extension == "slnx" || extension == "csproj") {
			return true;
		}
	}
	return false;
}

// The copy installed next to the editor, or one the user points at.
String csharp_server() {
	const String env = OS::get_singleton()->get_environment("CSHARP_LS");
	if (!env.is_empty()) {
		return env;
	}
	const String bundled = OS::get_singleton()->get_executable_path().get_base_dir().path_join("csharp-ls/csharp-ls");
	return FileAccess::exists(bundled) ? bundled : String("csharp-ls");
}

} // namespace

LanguageDocument language_document(const String &p_res_path, const String &p_extension) {
	LanguageDocument document;
	if (!bool(EDITOR_GET("text_editor/scintilla/language_servers"))) {
		return document;
	}
	const String project = ProjectSettings::get_singleton()->globalize_path("res://").trim_suffix("/");

	if (p_extension == "cs") {
		// Without a project file there is nothing to check the script against.
		if (wants_start(csharp) && has_project_file(project)) {
			start(csharp, "C#", project, project.path_join(".godot/lsp_csharp.log"), { csharp_server() });
		}
		if (csharp.client && csharp.client->is_alive()) {
			document.server = csharp.client;
			document.path = ProjectSettings::get_singleton()->globalize_path(p_res_path);
			document.language = "csharp";
		}
	}
#ifdef MODULE_BLOOD_ENABLED
	if (p_extension == "blood" && BloodRuntime::get_singleton()) {
		const String work = BloodRuntime::get_singleton()->write_workspace();
		if (wants_start(blood)) {
			start(blood, "Blood", work, work.get_base_dir().path_join("lsp.log"), { BloodRuntime::find_compiler(), "lsp", "--stdio" });
		}
		if (blood.client && blood.client->is_alive()) {
			document.server = blood.client;
			document.path = work.path_join("game").path_join(p_res_path.trim_prefix("res://"));
			document.language = "blood";
		}
	}
#endif
	return document;
}

void language_file_saved(const String &p_extension) {
#ifdef MODULE_BLOOD_ENABLED
	if (p_extension == "blood" && blood.client && BloodRuntime::get_singleton()) {
		(void)BloodRuntime::get_singleton()->write_workspace();
	}
#endif
}

void poll_language_servers() {
	if (csharp.client) {
		csharp.client->poll();
	}
	if (blood.client) {
		blood.client->poll();
	}
}

void stop_language_servers() {
	for (Server *server : { &csharp, &blood }) {
		if (server->client) {
			memdelete(server->client);
		}
		*server = Server();
	}
}
