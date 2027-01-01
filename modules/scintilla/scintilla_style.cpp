#include "scintilla_style.h"

#include "core/object/class_db.h"
#include "core/object/editor_language.h"
#include "core/object/script_language.h"
#include "editor/editor_string_names.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/code_edit.h"

#include "ILexer.h"
#include "LexerModule.h"
#include "SciLexer.h"
#include "Scintilla.h"

extern const Lexilla::LexerModule lmBash;
extern const Lexilla::LexerModule lmCPP;
extern const Lexilla::LexerModule lmDiff;
extern const Lexilla::LexerModule lmHTML;
extern const Lexilla::LexerModule lmJSON;
extern const Lexilla::LexerModule lmLua;
extern const Lexilla::LexerModule lmMarkdown;
extern const Lexilla::LexerModule lmPerl;
extern const Lexilla::LexerModule lmProps;
extern const Lexilla::LexerModule lmPython;
extern const Lexilla::LexerModule lmRust;
extern const Lexilla::LexerModule lmSQL;
extern const Lexilla::LexerModule lmTOML;
extern const Lexilla::LexerModule lmXML;
extern const Lexilla::LexerModule lmYAML;

enum Family {
	FAMILY_PLAIN,
	FAMILY_C, // C#, C, C++, shaders
	FAMILY_GDSCRIPT,
	FAMILY_BLOOD,
	FAMILY_JSON,
	FAMILY_SHELL,
	FAMILY_PERL,
	FAMILY_PROPS,
	FAMILY_MARKDOWN,
	FAMILY_YAML,
	FAMILY_TOML,
	FAMILY_LUA,
	FAMILY_SQL,
	FAMILY_MARKUP, // XML and HTML
	FAMILY_DIFF,
};

static const Lexilla::LexerModule *_lexer_for(const String &p_ext, Family &r_family) {
	const String e = p_ext.to_lower();
	r_family = FAMILY_PLAIN;
	if (e == "cs" || e == "c" || e == "h" || e == "cpp" || e == "hpp" || e == "cc" || e == "glsl" || e == "gdshader" || e == "gdshaderinc" || e == "js") {
		r_family = FAMILY_C;
		return &lmCPP;
	}
	if (e == "gd" || e == "gdp") {
		r_family = FAMILY_GDSCRIPT;
		return &lmPython;
	}
	if (e == "blood") {
		r_family = FAMILY_BLOOD;
		return &lmRust;
	}
	if (e == "json") {
		r_family = FAMILY_JSON;
		return &lmJSON;
	}
	if (e == "sh" || e == "bash") {
		r_family = FAMILY_SHELL;
		return &lmBash;
	}
	if (e == "pl" || e == "pm") {
		r_family = FAMILY_PERL;
		return &lmPerl;
	}
	if (e == "cfg" || e == "ini" || e == "godot" || e == "tscn" || e == "tres" || e == "import" || e == "gdextension" || e == "conf" || e == "gitignore" || e == "gitattributes" || e == "editorconfig") {
		r_family = FAMILY_PROPS;
		return &lmProps;
	}
	if (e == "py") {
		r_family = FAMILY_GDSCRIPT;
		return &lmPython;
	}
	if (e == "md") {
		r_family = FAMILY_MARKDOWN;
		return &lmMarkdown;
	}
	if (e == "yaml" || e == "yml") {
		r_family = FAMILY_YAML;
		return &lmYAML;
	}
	if (e == "toml") {
		r_family = FAMILY_TOML;
		return &lmTOML;
	}
	if (e == "lua") {
		r_family = FAMILY_LUA;
		return &lmLua;
	}
	if (e == "sql") {
		r_family = FAMILY_SQL;
		return &lmSQL;
	}
	if (e == "xml" || e == "svg" || e == "html" || e == "htm" || e == "csproj") {
		r_family = FAMILY_MARKUP;
		return e == "html" || e == "htm" ? &lmHTML : &lmXML;
	}
	if (e == "diff" || e == "patch") {
		r_family = FAMILY_DIFF;
		return &lmDiff;
	}
	r_family = FAMILY_PLAIN;
	return nullptr;
}

static void _keywords(ScintillaView *p_view, int p_set, const String &p_words) {
	const CharString words = p_words.utf8();
	p_view->send(SCI_SETKEYWORDS, p_set, (intptr_t)words.get_data());
}

// Keywords come from the script language itself, so they cannot drift from it.
static void _language_words(const String &p_language, String &r_plain, String &r_flow) {
	for (int i = 0; i < ScriptServer::get_language_count(); i++) {
		ScriptLanguage *language = ScriptServer::get_language(i);
		if (language->get_name() != p_language) {
			continue;
		}
		const EditorLanguage *editor_language = language->get_editor_language();
		for (const String &word : editor_language->get_reserved_words()) {
			if (editor_language->is_control_flow_keyword(word)) {
				r_flow += word + " ";
			} else {
				r_plain += word + " ";
			}
		}
		return;
	}
}

static String _engine_classes() {
	static String classes;
	if (classes.is_empty()) {
		LocalVector<StringName> names;
		ClassDB::get_class_list(names);
		PackedStringArray list;
		for (const StringName &name : names) {
			list.push_back(name);
		}
		classes = String(" ").join(list);
	}
	return classes;
}

void scintilla_set_lexer(ScintillaView *p_view, const String &p_extension) {
	Family family;
	const Lexilla::LexerModule *module = _lexer_for(p_extension, family);
	if (!module) {
		return;
	}
	// The document takes ownership of the lexer.
	p_view->send(SCI_SETILEXER, 0, (intptr_t)module->Create());
	p_view->send(SCI_SETPROPERTY, (uintptr_t) "fold", (intptr_t) "1");
	p_view->send(SCI_SETPROPERTY, (uintptr_t) "fold.compact", (intptr_t) "0");
	p_view->send(SCI_SETPROPERTY, (uintptr_t) "fold.comment", (intptr_t) "1");
	p_view->send(SCI_SETPROPERTY, (uintptr_t) "fold.quotes.python", (intptr_t) "1");
	p_view->send(SCI_SETPROPERTY, (uintptr_t) "lexer.cpp.track.preprocessor", (intptr_t) "0");

	String plain, flow;
	switch (family) {
		case FAMILY_C: {
			if (p_extension == "js") {
				_keywords(p_view, 0, "async await class const enum export extends function import let new static super this typeof var void yield true false null undefined instanceof of in");
				_keywords(p_view, 1, "break case catch continue default do else finally for if return switch throw try while");
			} else if (p_extension == "cs") {
				_language_words("C#", plain, flow);
				_keywords(p_view, 0, plain);
				_keywords(p_view, 1, flow);
				_keywords(p_view, 3, _engine_classes());
			} else {
				_keywords(p_view, 0, "auto bool char class const constexpr double enum extern float friend inline int long namespace new delete operator private protected public short signed sizeof static struct template this typedef typename union unsigned using virtual void volatile nullptr true false in out inout uniform varying shader_type render_mode vec2 vec3 vec4 mat3 mat4 sampler2D");
				_keywords(p_view, 1, "break case continue default do else for goto if return switch while discard");
			}
		} break;
		case FAMILY_GDSCRIPT: {
			_language_words("GDScript", plain, flow);
			if (p_extension == "gdp") {
				// GDScript++, only in the places that use them.
				plain += "struct union operator int8 int16 int32 int64 uint8 uint16 uint32 uint64 float32 float64 ";
			}
			_keywords(p_view, 0, plain + flow);
			_keywords(p_view, 1, _engine_classes());
		} break;
		case FAMILY_BLOOD: {
			_language_words("Blood", plain, flow);
			_keywords(p_view, 0, plain);
			_keywords(p_view, 1, flow);
			_keywords(p_view, 2, "u8 u16 u32 u64 u128 usize i8 i16 i32 i64 i128 isize f32 f64 bool char str String Vec Option Result Box Self self");
		} break;
		case FAMILY_SHELL: {
			_keywords(p_view, 0, "if then else elif fi case esac for select while until do done in function time local export readonly return break continue shift set unset eval exec trap exit cd echo printf read test source");
		} break;
		case FAMILY_LUA: {
			_keywords(p_view, 0, "and break do else elseif end false for function goto if in local nil not or repeat return then true until while");
		} break;
		case FAMILY_SQL: {
			_keywords(p_view, 0, "select from where insert into values update set delete create table drop alter index view join left right inner outer on group by order having limit offset union all distinct as and or not null is in like between primary key foreign references default unique check constraint begin commit rollback");
		} break;
		case FAMILY_YAML: {
			_keywords(p_view, 0, "true false yes no on off null");
		} break;
		case FAMILY_TOML: {
			_keywords(p_view, 0, "true false inf nan");
		} break;
		case FAMILY_PERL: {
			_keywords(p_view, 0, "my our local use require no sub if elsif else unless while until for foreach do last next redo return package die warn print printf say open close chomp chop split join push pop shift unshift grep map sort keys values each exists delete defined ref bless qw q qq qx qr");
		} break;
		default:
			break;
	}
}

static int _bgr(const Color &p_color) {
	return p_color.get_r8() | (p_color.get_g8() << 8) | (p_color.get_b8() << 16);
}

void scintilla_apply_style(ScintillaView *p_view, CodeEdit *p_source, const String &p_extension) {
	auto theme = [](const char *p_name) {
		return Color(EDITOR_GET(String("text_editor/theme/highlighting/") + p_name));
	};
	const Color background = Color(theme("background_color"), 1.0);
	const auto solid = [&](const Color &p_color) {
		return _bgr(background.blend(p_color));
	};
	// Element colours carry their own alpha, as 0xAABBGGRR.
	const auto element = [](const Color &p_color) {
		return (intptr_t)(uint32_t)(_bgr(p_color) | ((uint32_t)p_color.get_a8() << 24));
	};
	const auto fore = [&](int p_style, const char *p_name) {
		p_view->send(SCI_STYLESETFORE, p_style, solid(theme(p_name)));
	};

	const Ref<Font> font = p_source->get_theme_font(SceneStringName(font));
	const int size = p_source->get_theme_font_size(SceneStringName(font_size));
	scintilla_godot_set_code_font(font);

	p_view->send(SCI_STYLESETFONT, STYLE_DEFAULT, (intptr_t) "code");
	// A changed name makes Scintilla drop the fonts it has already made.
	p_view->send(SCI_STYLESETSIZE, STYLE_DEFAULT, size);
	p_view->send(SCI_STYLESETFORE, STYLE_DEFAULT, solid(theme("text_color")));
	p_view->send(SCI_STYLESETBACK, STYLE_DEFAULT, _bgr(background));
	p_view->send(SCI_STYLECLEARALL);

	fore(STYLE_LINENUMBER, "line_number_color");
	fore(STYLE_BRACELIGHT, "function_color");
	p_view->send(SCI_STYLESETBOLD, STYLE_BRACELIGHT, 1);
	fore(STYLE_BRACEBAD, "brace_mismatch_color");

	Family family;
	_lexer_for(p_extension, family);
	const auto set = [&](std::initializer_list<int> p_styles, const char *p_name) {
		for (int style : p_styles) {
			fore(style, p_name);
		}
	};
	switch (family) {
		case FAMILY_C:
			set({ SCE_C_COMMENT, SCE_C_COMMENTLINE }, "comment_color");
			set({ SCE_C_COMMENTDOC, SCE_C_COMMENTLINEDOC }, "doc_comment_color");
			set({ SCE_C_NUMBER }, "number_color");
			set({ SCE_C_STRING, SCE_C_CHARACTER, SCE_C_VERBATIM, SCE_C_STRINGRAW, SCE_C_TRIPLEVERBATIM, SCE_C_ESCAPESEQUENCE }, "string_color");
			set({ SCE_C_WORD }, "keyword_color");
			set({ SCE_C_WORD2 }, "control_flow_keyword_color");
			set({ SCE_C_GLOBALCLASS }, "engine_type_color");
			set({ SCE_C_OPERATOR }, "symbol_color");
			set({ SCE_C_PREPROCESSOR }, "base_type_color");
			break;
		case FAMILY_GDSCRIPT:
			set({ SCE_P_COMMENTLINE, SCE_P_COMMENTBLOCK }, "comment_color");
			set({ SCE_P_NUMBER }, "number_color");
			set({ SCE_P_STRING, SCE_P_CHARACTER, SCE_P_TRIPLE, SCE_P_TRIPLEDOUBLE, SCE_P_FSTRING, SCE_P_FCHARACTER, SCE_P_FTRIPLE, SCE_P_FTRIPLEDOUBLE }, "string_color");
			set({ SCE_P_WORD }, "keyword_color");
			set({ SCE_P_WORD2 }, "engine_type_color");
			set({ SCE_P_DEFNAME }, "function_color");
			set({ SCE_P_CLASSNAME }, "user_type_color");
			set({ SCE_P_OPERATOR }, "symbol_color");
			set({ SCE_P_DECORATOR }, "control_flow_keyword_color");
			break;
		case FAMILY_BLOOD:
			set({ SCE_RUST_COMMENTBLOCK, SCE_RUST_COMMENTLINE }, "comment_color");
			set({ SCE_RUST_COMMENTBLOCKDOC, SCE_RUST_COMMENTLINEDOC }, "doc_comment_color");
			set({ SCE_RUST_NUMBER }, "number_color");
			set({ SCE_RUST_STRING, SCE_RUST_STRINGR, SCE_RUST_CHARACTER, SCE_RUST_BYTESTRING, SCE_RUST_BYTESTRINGR, SCE_RUST_BYTECHARACTER }, "string_color");
			set({ SCE_RUST_WORD }, "keyword_color");
			set({ SCE_RUST_WORD2 }, "control_flow_keyword_color");
			set({ SCE_RUST_WORD3 }, "base_type_color");
			set({ SCE_RUST_OPERATOR }, "symbol_color");
			set({ SCE_RUST_LIFETIME, SCE_RUST_MACRO }, "function_color");
			break;
		case FAMILY_JSON:
			set({ SCE_JSON_NUMBER }, "number_color");
			set({ SCE_JSON_STRING, SCE_JSON_STRINGEOL }, "string_color");
			set({ SCE_JSON_PROPERTYNAME }, "member_variable_color");
			set({ SCE_JSON_KEYWORD }, "keyword_color");
			set({ SCE_JSON_OPERATOR }, "symbol_color");
			set({ SCE_JSON_LINECOMMENT, SCE_JSON_BLOCKCOMMENT }, "comment_color");
			break;
		case FAMILY_SHELL:
			set({ SCE_SH_COMMENTLINE }, "comment_color");
			set({ SCE_SH_NUMBER }, "number_color");
			set({ SCE_SH_STRING, SCE_SH_CHARACTER, SCE_SH_HERE_Q }, "string_color");
			set({ SCE_SH_WORD }, "keyword_color");
			set({ SCE_SH_OPERATOR }, "symbol_color");
			set({ SCE_SH_SCALAR, SCE_SH_PARAM }, "member_variable_color");
			break;
		case FAMILY_PERL:
			set({ SCE_PL_COMMENTLINE, SCE_PL_POD }, "comment_color");
			set({ SCE_PL_NUMBER }, "number_color");
			set({ SCE_PL_STRING, SCE_PL_CHARACTER, SCE_PL_STRING_Q, SCE_PL_STRING_QQ, SCE_PL_STRING_QW }, "string_color");
			set({ SCE_PL_WORD }, "keyword_color");
			set({ SCE_PL_OPERATOR }, "symbol_color");
			set({ SCE_PL_SCALAR, SCE_PL_ARRAY, SCE_PL_HASH }, "member_variable_color");
			break;
		case FAMILY_PROPS:
			set({ SCE_PROPS_COMMENT }, "comment_color");
			set({ SCE_PROPS_SECTION }, "keyword_color");
			set({ SCE_PROPS_KEY }, "member_variable_color");
			break;
		case FAMILY_MARKDOWN:
			set({ SCE_MARKDOWN_HEADER1, SCE_MARKDOWN_HEADER2, SCE_MARKDOWN_HEADER3, SCE_MARKDOWN_HEADER4, SCE_MARKDOWN_HEADER5, SCE_MARKDOWN_HEADER6 }, "keyword_color");
			set({ SCE_MARKDOWN_STRONG1, SCE_MARKDOWN_STRONG2 }, "user_type_color");
			set({ SCE_MARKDOWN_EM1, SCE_MARKDOWN_EM2 }, "member_variable_color");
			set({ SCE_MARKDOWN_ULIST_ITEM, SCE_MARKDOWN_OLIST_ITEM, SCE_MARKDOWN_HRULE }, "control_flow_keyword_color");
			set({ SCE_MARKDOWN_CODE, SCE_MARKDOWN_CODE2, SCE_MARKDOWN_CODEBK, SCE_MARKDOWN_PRECHAR }, "string_color");
			set({ SCE_MARKDOWN_LINK }, "function_color");
			set({ SCE_MARKDOWN_BLOCKQUOTE, SCE_MARKDOWN_STRIKEOUT }, "comment_color");
			for (int style = SCE_MARKDOWN_HEADER1; style <= SCE_MARKDOWN_HEADER6; style++) {
				p_view->send(SCI_STYLESETBOLD, style, 1);
			}
			p_view->send(SCI_STYLESETBOLD, SCE_MARKDOWN_STRONG1, 1);
			p_view->send(SCI_STYLESETBOLD, SCE_MARKDOWN_STRONG2, 1);
			p_view->send(SCI_STYLESETITALIC, SCE_MARKDOWN_EM1, 1);
			p_view->send(SCI_STYLESETITALIC, SCE_MARKDOWN_EM2, 1);
			break;
		case FAMILY_YAML:
			set({ SCE_YAML_COMMENT }, "comment_color");
			set({ SCE_YAML_IDENTIFIER }, "member_variable_color");
			set({ SCE_YAML_KEYWORD }, "keyword_color");
			set({ SCE_YAML_NUMBER }, "number_color");
			set({ SCE_YAML_REFERENCE, SCE_YAML_DOCUMENT }, "function_color");
			set({ SCE_YAML_OPERATOR }, "symbol_color");
			break;
		case FAMILY_TOML:
			set({ SCE_TOML_COMMENT }, "comment_color");
			set({ SCE_TOML_TABLE }, "keyword_color");
			set({ SCE_TOML_KEY }, "member_variable_color");
			set({ SCE_TOML_KEYWORD }, "control_flow_keyword_color");
			set({ SCE_TOML_NUMBER, SCE_TOML_DATETIME }, "number_color");
			set({ SCE_TOML_STRING_SQ, SCE_TOML_STRING_DQ, SCE_TOML_TRIPLE_STRING_SQ, SCE_TOML_TRIPLE_STRING_DQ, SCE_TOML_ESCAPECHAR }, "string_color");
			set({ SCE_TOML_OPERATOR }, "symbol_color");
			break;
		case FAMILY_LUA:
			set({ SCE_LUA_COMMENT, SCE_LUA_COMMENTLINE, SCE_LUA_COMMENTDOC }, "comment_color");
			set({ SCE_LUA_NUMBER }, "number_color");
			set({ SCE_LUA_STRING, SCE_LUA_CHARACTER, SCE_LUA_LITERALSTRING }, "string_color");
			set({ SCE_LUA_WORD }, "keyword_color");
			set({ SCE_LUA_OPERATOR }, "symbol_color");
			break;
		case FAMILY_SQL:
			set({ SCE_SQL_COMMENT, SCE_SQL_COMMENTLINE, SCE_SQL_COMMENTDOC }, "comment_color");
			set({ SCE_SQL_NUMBER }, "number_color");
			set({ SCE_SQL_STRING, SCE_SQL_CHARACTER }, "string_color");
			set({ SCE_SQL_WORD }, "keyword_color");
			set({ SCE_SQL_OPERATOR }, "symbol_color");
			break;
		case FAMILY_MARKUP:
			set({ SCE_H_COMMENT }, "comment_color");
			set({ SCE_H_TAG, SCE_H_TAGEND, SCE_H_TAGUNKNOWN, SCE_H_XMLSTART, SCE_H_XMLEND }, "keyword_color");
			set({ SCE_H_ATTRIBUTE, SCE_H_ATTRIBUTEUNKNOWN }, "member_variable_color");
			set({ SCE_H_NUMBER }, "number_color");
			set({ SCE_H_DOUBLESTRING, SCE_H_SINGLESTRING, SCE_H_CDATA }, "string_color");
			set({ SCE_H_ENTITY }, "function_color");
			break;
		case FAMILY_DIFF:
			set({ SCE_DIFF_COMMENT }, "comment_color");
			set({ SCE_DIFF_COMMAND, SCE_DIFF_HEADER }, "keyword_color");
			set({ SCE_DIFF_POSITION }, "function_color");
			set({ SCE_DIFF_DELETED }, "brace_mismatch_color");
			set({ SCE_DIFF_ADDED }, "string_color");
			set({ SCE_DIFF_CHANGED }, "member_variable_color");
			break;
		default: {
			// Plain text.
		} break;
	}

	p_view->send(SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_BACK, element(theme("selection_color")));
	p_view->send(SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_ADDITIONAL_BACK, element(theme("selection_color")));
	p_view->send(SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_INACTIVE_BACK, element(theme("selection_color")));
	p_view->send(SCI_SETSELECTIONLAYER, SC_LAYER_UNDER_TEXT);
	p_view->send(SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET, element(theme("caret_color")));
	p_view->send(SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK, element(theme("current_line_color")));
	p_view->send(SCI_SETCARETLINELAYER, SC_LAYER_UNDER_TEXT);
	p_view->send(SCI_SETCARETWIDTH, MAX(1, (int)Math::round(EDSCALE)));

	// Margins.
	p_view->send(SCI_SETMARGINS, 4);
	p_view->send(SCI_SETMARGINTYPEN, MARGIN_NUMBERS, SC_MARGIN_NUMBER);
	p_view->send(SCI_SETMARGINTYPEN, MARGIN_SYMBOLS, SC_MARGIN_SYMBOL);
	p_view->send(SCI_SETMARGINMASKN, MARGIN_SYMBOLS, (1 << MARKER_BREAKPOINT) | (1 << MARKER_BOOKMARK) | (1 << MARKER_EXECUTING));
	p_view->send(SCI_SETMARGINWIDTHN, MARGIN_SYMBOLS, size + 2);
	p_view->send(SCI_SETMARGINSENSITIVEN, MARGIN_SYMBOLS, 1);
	// Its width is set with the markers, as only scripts have these.
	p_view->send(SCI_SETMARGINTYPEN, MARGIN_CONNECTIONS, SC_MARGIN_SYMBOL);
	p_view->send(SCI_SETMARGINMASKN, MARGIN_CONNECTIONS, (1 << MARKER_SLOT) | (1 << MARKER_OVERRIDE) | (1 << MARKER_OVERRIDE_SLOT));
	p_view->send(SCI_SETMARGINSENSITIVEN, MARGIN_CONNECTIONS, 1);
	const char *connection_icons[] = { "Slot", "MethodOverride", "MethodOverrideAndSlot" };
	for (int i = 0; i < 3; i++) {
		const Ref<Texture2D> icon = p_source->get_theme_icon(StringName(connection_icons[i]), EditorStringName(EditorIcons));
		Ref<Image> image = icon.is_valid() ? icon->get_image() : Ref<Image>();
		if (image.is_null() || image->is_empty()) {
			continue;
		}
		image = image->duplicate();
		image->convert(Image::FORMAT_RGBA8);
		image->resize(size, size, Image::INTERPOLATE_LANCZOS);
		const Vector<uint8_t> pixels = image->get_data();
		p_view->send(SCI_RGBAIMAGESETWIDTH, size);
		p_view->send(SCI_RGBAIMAGESETHEIGHT, size);
		p_view->send(SCI_RGBAIMAGESETSCALE, 100);
		p_view->send(SCI_MARKERDEFINERGBAIMAGE, MARKER_SLOT + i, (intptr_t)pixels.ptr());
	}
	p_view->send(SCI_SETMARGINTYPEN, MARGIN_FOLD, SC_MARGIN_SYMBOL);
	p_view->send(SCI_SETMARGINMASKN, MARGIN_FOLD, (intptr_t)SC_MASK_FOLDERS);
	p_view->send(SCI_SETMARGINWIDTHN, MARGIN_FOLD, size + 2);
	p_view->send(SCI_SETMARGINSENSITIVEN, MARGIN_FOLD, 1);
	p_view->send(SCI_SETAUTOMATICFOLD, SC_AUTOMATICFOLD_SHOW | SC_AUTOMATICFOLD_CLICK | SC_AUTOMATICFOLD_CHANGE);
	p_view->send(SCI_SETFOLDMARGINCOLOUR, 1, _bgr(background));
	p_view->send(SCI_SETFOLDMARGINHICOLOUR, 1, _bgr(background));

	const int fold_marks[][2] = {
		{ SC_MARKNUM_FOLDEROPEN, SC_MARK_BOXMINUS },
		{ SC_MARKNUM_FOLDER, SC_MARK_BOXPLUS },
		{ SC_MARKNUM_FOLDERSUB, SC_MARK_VLINE },
		{ SC_MARKNUM_FOLDERTAIL, SC_MARK_LCORNER },
		{ SC_MARKNUM_FOLDEREND, SC_MARK_BOXPLUSCONNECTED },
		{ SC_MARKNUM_FOLDEROPENMID, SC_MARK_BOXMINUSCONNECTED },
		{ SC_MARKNUM_FOLDERMIDTAIL, SC_MARK_TCORNER },
	};
	for (const auto &mark : fold_marks) {
		p_view->send(SCI_MARKERDEFINE, mark[0], mark[1]);
		p_view->send(SCI_MARKERSETFORE, mark[0], _bgr(background));
		p_view->send(SCI_MARKERSETBACK, mark[0], solid(theme("line_number_color")));
	}
	p_view->send(SCI_MARKERDEFINE, MARKER_BREAKPOINT, SC_MARK_CIRCLE);
	p_view->send(SCI_MARKERSETFORE, MARKER_BREAKPOINT, solid(theme("breakpoint_color")));
	p_view->send(SCI_MARKERSETBACK, MARKER_BREAKPOINT, solid(theme("breakpoint_color")));
	p_view->send(SCI_MARKERDEFINE, MARKER_BOOKMARK, SC_MARK_BOOKMARK);
	p_view->send(SCI_MARKERSETFORE, MARKER_BOOKMARK, solid(theme("bookmark_color")));
	p_view->send(SCI_MARKERSETBACK, MARKER_BOOKMARK, solid(theme("bookmark_color")));
	p_view->send(SCI_MARKERDEFINE, MARKER_EXECUTING, SC_MARK_SHORTARROW);
	p_view->send(SCI_MARKERSETBACK, MARKER_EXECUTING, solid(theme("executing_line_color")));
	p_view->send(SCI_MARKERDEFINE, MARKER_ERROR, SC_MARK_BACKGROUND);
	p_view->send(SCI_MARKERSETBACK, MARKER_ERROR, solid(Color(theme("brace_mismatch_color"), 0.25)));

	// Behaviour that follows the editor settings.
	const int indent = EDITOR_GET("text_editor/behavior/indent/size");
	p_view->send(SCI_SETTABWIDTH, indent);
	p_view->send(SCI_SETINDENT, indent);
	p_view->send(SCI_SETUSETABS, int(EDITOR_GET("text_editor/behavior/indent/type")) == 0);
	p_view->send(SCI_SETTABINDENTS, 1);
	p_view->send(SCI_SETBACKSPACEUNINDENTS, 1);
	p_view->send(SCI_SETWRAPMODE, int(EDITOR_GET("text_editor/appearance/lines/word_wrap")) ? SC_WRAP_WORD : SC_WRAP_NONE);
	p_view->send(SCI_SETMULTIPLESELECTION, 1);
	p_view->send(SCI_SETADDITIONALSELECTIONTYPING, 1);
	p_view->send(SCI_SETMULTIPASTE, SC_MULTIPASTE_EACH);
	p_view->send(SCI_SETSCROLLWIDTH, 200);
	p_view->send(SCI_SETSCROLLWIDTHTRACKING, 1);

	p_view->send(SCI_SETEDGECOLUMN, int(EDITOR_GET("text_editor/appearance/guidelines/line_length_guideline_hard_column")));
	p_view->send(SCI_SETEDGECOLOUR, solid(theme("line_length_guideline_color")));
	p_view->send(SCI_SETEDGEMODE, bool(EDITOR_GET("text_editor/appearance/guidelines/show_line_length_guidelines")) ? EDGE_LINE : EDGE_NONE);
	p_view->queue_redraw();
}
