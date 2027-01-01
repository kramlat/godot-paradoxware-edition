// Colours, fonts and Lexilla lexers for a Scintilla view.
#pragma once

#include "scintilla_view.h"

#include "core/string/ustring.h"

class CodeEdit;

// Markers shown in the symbol margin.
enum ScintillaMarker {
	MARKER_BREAKPOINT = 0,
	MARKER_BOOKMARK = 1,
	MARKER_EXECUTING = 2,
	MARKER_ERROR = 3,
	// In the connection margin: signals connected to, and methods overriding.
	MARKER_SLOT = 4,
	MARKER_OVERRIDE = 5,
	MARKER_OVERRIDE_SLOT = 6,
};

enum ScintillaMargin {
	MARGIN_NUMBERS = 0,
	MARGIN_SYMBOLS = 1,
	MARGIN_CONNECTIONS = 2,
	MARGIN_FOLD = 3,
};

// The lexer to use, by file extension. It is set once per document.
void scintilla_set_lexer(ScintillaView *p_view, const String &p_extension);

// Takes font and colours from the editor settings; safe to call again.
void scintilla_apply_style(ScintillaView *p_view, CodeEdit *p_source, const String &p_extension);
