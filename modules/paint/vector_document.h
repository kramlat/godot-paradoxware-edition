// An SVG picture being edited. The XML tree is the document: whatever is not
// edited is written back byte for byte, including what Paint does not know.
#pragma once

#include "core/math/transform_2d.h"
#include "core/object/ref_counted.h"
#include "core/string/string_builder.h"
#include "core/string/ustring.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"

class SvgNode : public RefCounted {
	GDSOFTCLASS(SvgNode, RefCounted);

public:
	struct Attribute {
		String name;
		String value; // Unescaped.
	};

	bool element = false;
	// Text, comments and declarations; for an element its tag as read.
	String raw;
	String name;
	LocalVector<Attribute> attributes;
	bool changed = false; // The tag has to be written anew.
	bool self_closing = false;
	String end_tag;
	Vector<Ref<SvgNode>> children;
	SvgNode *parent = nullptr;

	bool has(const String &p_name) const;
	String get(const String &p_name, const String &p_default = String()) const;
	void set(const String &p_name, const String &p_value);
	void erase(const String &p_name);
	double number(const String &p_name, double p_default = 0.0) const;
	void set_number(const String &p_name, double p_value);
	int index() const; // Among the children of the parent.
	void add_child(const Ref<SvgNode> &p_child, int p_at = -1);
	void write(StringBuilder &r_text) const;
};

// One step of a path, with its points made absolute.
struct SvgSegment {
	char32_t command = 'M'; // M, L, C, Q, A or Z.
	Vector2 control[2];
	Vector2 to;
	Vector2 radius;
	double rotation = 0;
	bool large = false;
	bool sweep = false;
};

// A point that can be dragged to reshape a shape, in the shape's own units.
struct SvgHandle {
	Vector2 at;
	Vector2 anchor; // For a control point: what it is drawn joined to.
	bool control = false;
};

class VectorDocument {
	struct Step {
		String text;
		uint64_t serial = 0;
	};

	LocalVector<Step> undo_steps;
	LocalVector<Step> redo_steps;
	uint64_t serial = 0;
	uint64_t current = 0;
	uint64_t saved = 0;
	String before;

	Error _parse(const String &p_text);
	void _reset_history();

public:
	Vector<Ref<SvgNode>> top; // The root element and what surrounds it.
	Ref<SvgNode> root;

	static bool is_vector_path(const String &p_path);
	static String blank_text(int p_width, int p_height);

	Error load_text(const String &p_text);
	Error load(const String &p_path);
	Error save(const String &p_path);
	String text() const;

	// Around every change, so that it can be undone.
	void begin();
	bool commit(); // False if nothing changed after all.
	void cancel();
	bool undo();
	bool redo();
	bool is_modified() const { return current != saved; }
	void mark_unsaved() { saved = UINT64_MAX; }

	// Where a node is, as child numbers from the root, to find it again after
	// the tree has been read anew.
	Vector<int> path_of(const Ref<SvgNode> &p_node) const;
	Ref<SvgNode> node_at(const Vector<int> &p_path) const;

	// Shapes that are drawn, from the back to the front.
	void list_shapes(LocalVector<Ref<SvgNode>> &r_shapes) const;
	static bool is_shape(const Ref<SvgNode> &p_node);

	// From the units of viewBox to those of width and height.
	Transform2D view_transform(const Size2 &p_page) const;
	// From the units of a node's own coordinates, and of its parent's, to the
	// root's.
	static Transform2D local_transform(const SvgNode *p_node);
	static Transform2D parent_transform(const SvgNode *p_node);
	static Transform2D parse_transform(const String &p_text);
	static String transform_text(const Transform2D &p_transform);

	// The lines that make up a shape, in its own units.
	static void outline(const Ref<SvgNode> &p_node, LocalVector<PackedVector2Array> &r_lines);
	static void handles(const Ref<SvgNode> &p_node, LocalVector<SvgHandle> &r_handles);
	static void move_handle(const Ref<SvgNode> &p_node, int p_handle, const Vector2 &p_to);
	static bool remove_handle(const Ref<SvgNode> &p_node, int p_handle);

	static Vector<SvgSegment> parse_path(const String &p_data);
	static String path_text(const Vector<SvgSegment> &p_segments);
	static PackedVector2Array parse_points(const String &p_text);
	static String points_text(const PackedVector2Array &p_points);

	// A presentation property such as "fill", from the style or the attribute.
	static String property(const SvgNode *p_node, const String &p_name);
	void set_property(const Ref<SvgNode> &p_node, const String &p_name, const String &p_value);
	static bool parse_colour(const String &p_text, Color &r_colour);
};
