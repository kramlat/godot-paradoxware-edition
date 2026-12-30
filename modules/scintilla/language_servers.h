// Which language server answers for which script, and their lifetimes.
#pragma once

#include "lsp_client.h"

struct LanguageDocument {
	LspClient *server = nullptr; // null: nothing knows this file
	String path; // the path the server knows it by
	String language; // the protocol's language id
};

// Starts the server for a script the first time one is opened.
LanguageDocument language_document(const String &p_res_path, const String &p_extension);
// A script was saved: the servers that read other files from disk catch up.
void language_file_saved(const String &p_extension);
void poll_language_servers();
void stop_language_servers();
