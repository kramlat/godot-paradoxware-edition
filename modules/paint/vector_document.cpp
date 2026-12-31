#include "vector_document.h"

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "scene/resources/dpi_texture.h"

static const int MAX_UNDO_STEPS = 100;

static String _num(double p_value) {
	const String text = String::num(p_value, 3);
	return text == "-0" ? String("0") : text;
}

static bool _is_space(char32_t p_char) {
	return p_char == ' ' || p_char == '\t' || p_char == '\n' || p_char == '\r';
}

// ---- nodes ----

bool SvgNode::has(const String &p_name) const {
	for (const Attribute &attribute : attributes) {
		if (attribute.name == p_name) {
			return true;
		}
	}
	return false;
}

String SvgNode::get(const String &p_name, const String &p_default) const {
	for (const Attribute &attribute : attributes) {
		if (attribute.name == p_name) {
			return attribute.value;
		}
	}
	return p_default;
}

void SvgNode::set(const String &p_name, const String &p_value) {
	for (Attribute &attribute : attributes) {
		if (attribute.name == p_name) {
			if (attribute.value != p_value) {
				attribute.value = p_value;
				changed = true;
			}
			return;
		}
	}
	attributes.push_back({ p_name, p_value });
	changed = true;
}

void SvgNode::erase(const String &p_name) {
	for (uint32_t i = 0; i < attributes.size(); i++) {
		if (attributes[i].name == p_name) {
			attributes.remove_at(i);
			changed = true;
			return;
		}
	}
}

double SvgNode::number(const String &p_name, double p_default) const {
	const String value = get(p_name).strip_edges();
	return value.is_empty() ? p_default : value.to_float();
}

void SvgNode::set_number(const String &p_name, double p_value) {
	set(p_name, _num(p_value));
}

int SvgNode::index() const {
	if (parent) {
		for (int i = 0; i < parent->children.size(); i++) {
			if (parent->children[i].ptr() == this) {
				return i;
			}
		}
	}
	return -1;
}

void SvgNode::add_child(const Ref<SvgNode> &p_child, int p_at) {
	p_child->parent = this;
	children.insert(p_at < 0 ? children.size() : MIN(p_at, children.size()), p_child);
	if (self_closing) {
		self_closing = false;
		changed = true;
		end_tag = "</" + name + ">";
	}
}

void SvgNode::write(StringBuilder &r_text) const {
	if (!element) {
		r_text.append(raw);
		return;
	}
	if (changed) {
		r_text.append("<" + name);
		for (const Attribute &attribute : attributes) {
			r_text.append(" " + attribute.name + "=\"" + attribute.value.xml_escape(true) + "\"");
		}
		r_text.append(self_closing ? "/>" : ">");
	} else {
		r_text.append(raw);
	}
	for (const Ref<SvgNode> &child : children) {
		child->write(r_text);
	}
	if (!self_closing) {
		r_text.append(end_tag);
	}
}

// ---- reading and writing ----

Error VectorDocument::_parse(const String &p_text) {
	top.clear();
	root.unref();
	LocalVector<SvgNode *> open;
	const int length = p_text.length();
	int at = 0;

	const auto add = [&](const Ref<SvgNode> &p_node) {
		if (open.is_empty()) {
			top.push_back(p_node);
		} else {
			open[open.size() - 1]->add_child(p_node);
		}
	};
	const auto add_raw = [&](int p_from, int p_to) {
		Ref<SvgNode> node;
		node.instantiate();
		node->raw = p_text.substr(p_from, p_to - p_from);
		add(node);
	};

	while (at < length) {
		if (p_text[at] != '<') {
			int end = p_text.find_char('<', at);
			end = end < 0 ? length : end;
			add_raw(at, end);
			at = end;
			continue;
		}
		// Comments, CDATA and processing instructions are kept whole.
		const char *closer = nullptr;
		if (p_text.substr(at, 4) == "<!--") {
			closer = "-->";
		} else if (p_text.substr(at, 9) == "<![CDATA[") {
			closer = "]]>";
		} else if (p_text.substr(at, 2) == "<?") {
			closer = "?>";
		}
		if (closer) {
			const int end = p_text.find(closer, at + 2);
			if (end < 0) {
				return ERR_PARSE_ERROR;
			}
			const int after = end + String(closer).length();
			add_raw(at, after);
			at = after;
			continue;
		}
		if (p_text.substr(at, 2) == "<!") { // A DOCTYPE, which may nest.
			int depth = 0;
			int end = at + 2;
			for (; end < length; end++) {
				if (p_text[end] == '[') {
					depth++;
				} else if (p_text[end] == ']') {
					depth--;
				} else if (p_text[end] == '>' && depth <= 0) {
					break;
				}
			}
			if (end >= length) {
				return ERR_PARSE_ERROR;
			}
			add_raw(at, end + 1);
			at = end + 1;
			continue;
		}
		if (p_text.substr(at, 2) == "</") {
			const int end = p_text.find_char('>', at);
			if (end < 0 || open.is_empty()) {
				return ERR_PARSE_ERROR;
			}
			SvgNode *node = open[open.size() - 1];
			if (p_text.substr(at + 2, end - at - 2).strip_edges() != node->name) {
				return ERR_PARSE_ERROR;
			}
			node->end_tag = p_text.substr(at, end + 1 - at);
			open.resize(open.size() - 1);
			at = end + 1;
			continue;
		}

		// An opening tag.
		Ref<SvgNode> node;
		node.instantiate();
		node->element = true;
		int i = at + 1;
		const auto skip_space = [&]() {
			while (i < length && _is_space(p_text[i])) {
				i++;
			}
		};
		const auto read_name = [&]() {
			const int from = i;
			while (i < length && !_is_space(p_text[i]) && p_text[i] != '=' && p_text[i] != '/' && p_text[i] != '>') {
				i++;
			}
			return p_text.substr(from, i - from);
		};
		node->name = read_name();
		while (true) {
			skip_space();
			if (i >= length) {
				return ERR_PARSE_ERROR;
			}
			if (p_text[i] == '>') {
				i++;
				break;
			}
			if (p_text.substr(i, 2) == "/>") {
				node->self_closing = true;
				i += 2;
				break;
			}
			const String key = read_name();
			skip_space();
			if (key.is_empty() || i >= length || p_text[i] != '=') {
				return ERR_PARSE_ERROR;
			}
			i++;
			skip_space();
			if (i >= length || (p_text[i] != '"' && p_text[i] != '\'')) {
				return ERR_PARSE_ERROR;
			}
			const int end = p_text.find_char(p_text[i], i + 1);
			if (end < 0) {
				return ERR_PARSE_ERROR;
			}
			node->attributes.push_back({ key, p_text.substr(i + 1, end - i - 1).xml_unescape() });
			i = end + 1;
		}
		node->raw = p_text.substr(at, i - at);
		at = i;
		add(node);
		if (!node->self_closing) {
			open.push_back(node.ptr());
		}
	}

	for (const Ref<SvgNode> &node : top) {
		if (node->element) {
			root = node;
		}
	}
	return open.is_empty() && root.is_valid() && root->name == "svg" ? OK : ERR_PARSE_ERROR;
}

String VectorDocument::text() const {
	StringBuilder result;
	for (const Ref<SvgNode> &node : top) {
		node->write(result);
	}
	return result.as_string();
}

bool VectorDocument::is_vector_path(const String &p_path) {
	if (p_path.has_extension("svg")) {
		return true;
	}
	return (p_path.has_extension("tres") || p_path.has_extension("res")) && ResourceLoader::get_resource_type(p_path) == "DPITexture";
}

String VectorDocument::blank_text(int p_width, int p_height) {
	return vformat("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" height=\"%d\" viewBox=\"0 0 %d %d\">\n</svg>\n", p_width, p_height, p_width, p_height);
}

void VectorDocument::_reset_history() {
	undo_steps.clear();
	redo_steps.clear();
	serial = current = saved = 0;
}

Error VectorDocument::load_text(const String &p_text) {
	const Error err = _parse(p_text);
	_reset_history();
	return err;
}

Error VectorDocument::load(const String &p_path) {
	if (p_path.has_extension("svg")) {
		Error err = OK;
		const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(p_path, &err);
		if (err != OK) {
			return err;
		}
		String content;
		if (content.append_utf8((const char *)bytes.ptr(), bytes.size()) != OK) {
			return ERR_FILE_CORRUPT;
		}
		return load_text(content);
	}
	const Ref<DPITexture> texture = ResourceLoader::load(p_path);
	return texture.is_null() ? ERR_FILE_UNRECOGNIZED : load_text(texture->get_source());
}

Error VectorDocument::save(const String &p_path) {
	Error err = OK;
	if (p_path.has_extension("svg")) {
		Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
		if (file.is_null()) {
			return err == OK ? ERR_FILE_CANT_WRITE : err;
		}
		file->store_string(text());
		err = file->get_error() == OK ? OK : ERR_FILE_CANT_WRITE;
	} else {
		Ref<DPITexture> texture;
		if (FileAccess::exists(p_path)) {
			texture = ResourceLoader::load(p_path);
			if (texture.is_null()) {
				return ERR_ALREADY_EXISTS; // Something else: leave it alone.
			}
		} else {
			texture.instantiate();
		}
		texture->set_source(text());
		texture->emit_changed();
		err = ResourceSaver::save(texture, p_path);
	}
	if (err == OK) {
		saved = current;
	}
	return err;
}

// ---- history ----

void VectorDocument::begin() {
	before = text();
}

bool VectorDocument::commit() {
	if (before.is_empty() || text() == before) {
		before = String();
		return false;
	}
	undo_steps.push_back({ before, current });
	if ((int)undo_steps.size() > MAX_UNDO_STEPS) {
		undo_steps.remove_at(0);
	}
	redo_steps.clear();
	current = ++serial;
	before = String();
	return true;
}

void VectorDocument::cancel() {
	if (!before.is_empty()) {
		_parse(before);
		before = String();
	}
}

bool VectorDocument::undo() {
	if (undo_steps.is_empty()) {
		return false;
	}
	const Step step = undo_steps[undo_steps.size() - 1];
	undo_steps.remove_at(undo_steps.size() - 1);
	redo_steps.push_back({ text(), current });
	_parse(step.text);
	current = step.serial;
	return true;
}

bool VectorDocument::redo() {
	if (redo_steps.is_empty()) {
		return false;
	}
	const Step step = redo_steps[redo_steps.size() - 1];
	redo_steps.remove_at(redo_steps.size() - 1);
	undo_steps.push_back({ text(), current });
	_parse(step.text);
	current = step.serial;
	return true;
}

// ---- finding shapes ----

Vector<int> VectorDocument::path_of(const Ref<SvgNode> &p_node) const {
	Vector<int> path;
	for (const SvgNode *node = p_node.ptr(); node && node != root.ptr(); node = node->parent) {
		path.insert(0, node->index());
	}
	return path;
}

Ref<SvgNode> VectorDocument::node_at(const Vector<int> &p_path) const {
	Ref<SvgNode> node = root;
	for (int index : p_path) {
		if (node.is_null() || index < 0 || index >= node->children.size()) {
			return Ref<SvgNode>();
		}
		node = node->children[index];
	}
	return node;
}

bool VectorDocument::is_shape(const Ref<SvgNode> &p_node) {
	static const char *names[] = { "rect", "circle", "ellipse", "line", "polyline", "polygon", "path", "text", "image", "use" };
	if (p_node.is_null() || !p_node->element) {
		return false;
	}
	for (const char *name : names) {
		if (p_node->name == name) {
			return true;
		}
	}
	return false;
}

static void _list(const Ref<SvgNode> &p_node, LocalVector<Ref<SvgNode>> &r_shapes) {
	for (const Ref<SvgNode> &child : p_node->children) {
		if (!child->element || VectorDocument::property(child.ptr(), "display") == "none") {
			continue;
		}
		if (VectorDocument::is_shape(child)) {
			r_shapes.push_back(child);
		} else if (child->name == "g" || child->name == "a" || child->name == "switch" || child->name == "svg") {
			// What is in defs, clipPath, mask and the like is not drawn itself.
			_list(child, r_shapes);
		}
	}
}

void VectorDocument::list_shapes(LocalVector<Ref<SvgNode>> &r_shapes) const {
	r_shapes.clear();
	if (root.is_valid()) {
		_list(root, r_shapes);
	}
}

// ---- transforms ----

// Reads numbers as SVG writes them: "1.5.5-2e3" is three.
static bool _read_number(const String &p_text, int &r_at, double &r_value) {
	const int length = p_text.length();
	while (r_at < length && (_is_space(p_text[r_at]) || p_text[r_at] == ',')) {
		r_at++;
	}
	const int from = r_at;
	int i = r_at;
	if (i < length && (p_text[i] == '+' || p_text[i] == '-')) {
		i++;
	}
	bool digits = false;
	bool dot = false;
	while (i < length && ((p_text[i] >= '0' && p_text[i] <= '9') || (p_text[i] == '.' && !dot))) {
		dot = dot || p_text[i] == '.';
		digits = digits || p_text[i] != '.';
		i++;
	}
	if (!digits) {
		return false;
	}
	if (i + 1 < length && (p_text[i] == 'e' || p_text[i] == 'E')) {
		int j = i + 1;
		if (p_text[j] == '+' || p_text[j] == '-') {
			j++;
		}
		if (j < length && p_text[j] >= '0' && p_text[j] <= '9') {
			while (j < length && p_text[j] >= '0' && p_text[j] <= '9') {
				j++;
			}
			i = j;
		}
	}
	r_value = p_text.substr(from, i - from).to_float();
	r_at = i;
	return true;
}

static LocalVector<double> _numbers(const String &p_text) {
	LocalVector<double> values;
	int at = 0;
	double value = 0;
	while (_read_number(p_text, at, value)) {
		values.push_back(value);
	}
	return values;
}

Transform2D VectorDocument::parse_transform(const String &p_text) {
	Transform2D result;
	int at = 0;
	while (true) {
		const int open = p_text.find_char('(', at);
		const int close = open < 0 ? -1 : p_text.find_char(')', open);
		if (close < 0) {
			break;
		}
		const String kind = p_text.substr(at, open - at).replace(",", " ").strip_edges();
		const LocalVector<double> v = _numbers(p_text.substr(open + 1, close - open - 1));
		at = close + 1;
		const int n = v.size();
		Transform2D step;
		if (kind == "matrix" && n >= 6) {
			step = Transform2D(v[0], v[1], v[2], v[3], v[4], v[5]);
		} else if (kind == "translate" && n >= 1) {
			step = Transform2D(1, 0, 0, 1, v[0], n > 1 ? v[1] : 0);
		} else if (kind == "scale" && n >= 1) {
			step = Transform2D(v[0], 0, 0, n > 1 ? v[1] : v[0], 0, 0);
		} else if (kind == "rotate" && n >= 1) {
			const double angle = Math::deg_to_rad(v[0]);
			step = Transform2D(Math::cos(angle), Math::sin(angle), -Math::sin(angle), Math::cos(angle), 0, 0);
			if (n >= 3) {
				const Vector2 centre(v[1], v[2]);
				step = Transform2D(1, 0, 0, 1, centre.x, centre.y) * step * Transform2D(1, 0, 0, 1, -centre.x, -centre.y);
			}
		} else if (kind == "skewX" && n >= 1) {
			step = Transform2D(1, 0, Math::tan(Math::deg_to_rad(v[0])), 1, 0, 0);
		} else if (kind == "skewY" && n >= 1) {
			step = Transform2D(1, Math::tan(Math::deg_to_rad(v[0])), 0, 1, 0, 0);
		}
		result = result * step;
	}
	return result;
}

String VectorDocument::transform_text(const Transform2D &p_transform) {
	const Vector2 x = p_transform.columns[0];
	const Vector2 y = p_transform.columns[1];
	const Vector2 origin = p_transform.columns[2];
	if (x.is_equal_approx(Vector2(1, 0)) && y.is_equal_approx(Vector2(0, 1))) {
		if (origin.length() < 0.0005) {
			return String();
		}
		return "translate(" + _num(origin.x) + " " + _num(origin.y) + ")";
	}
	return "matrix(" + String::num(x.x, 6) + " " + String::num(x.y, 6) + " " + String::num(y.x, 6) + " " + String::num(y.y, 6) + " " + _num(origin.x) + " " + _num(origin.y) + ")";
}

Transform2D VectorDocument::view_transform(const Size2 &p_page) const {
	const LocalVector<double> box = _numbers(root.is_valid() ? root->get("viewBox") : String());
	if (box.size() < 4 || box[2] <= 0 || box[3] <= 0) {
		return Transform2D();
	}
	const String aspect = root->get("preserveAspectRatio");
	Vector2 scale(p_page.x / box[2], p_page.y / box[3]);
	if (!aspect.begins_with("none")) {
		scale.x = scale.y = aspect.ends_with("slice") ? MAX(scale.x, scale.y) : MIN(scale.x, scale.y);
	}
	// Centred, which is what nearly every file asks for.
	const Vector2 offset = (p_page - Vector2(box[2], box[3]) * scale) / 2 - Vector2(box[0], box[1]) * scale;
	return Transform2D(scale.x, 0, 0, scale.y, offset.x, offset.y);
}

Transform2D VectorDocument::local_transform(const SvgNode *p_node) {
	return parent_transform(p_node) * parse_transform(p_node->get("transform"));
}

Transform2D VectorDocument::parent_transform(const SvgNode *p_node) {
	Transform2D result;
	for (const SvgNode *node = p_node->parent; node && node->parent; node = node->parent) {
		result = parse_transform(node->get("transform")) * result;
	}
	return result;
}

// ---- paths ----

Vector<SvgSegment> VectorDocument::parse_path(const String &p_data) {
	Vector<SvgSegment> segments;
	const int length = p_data.length();
	int at = 0;
	char32_t command = 0;
	Vector2 pen, start, last_control;
	char32_t last = 0;

	while (at < length) {
		if (_is_space(p_data[at]) || p_data[at] == ',') {
			at++;
			continue;
		}
		if (is_ascii_alphabet_char(p_data[at])) {
			command = p_data[at++];
		} else if (command == 0) {
			break;
		}
		const bool relative = command >= 'a';
		const char32_t kind = relative ? command - 32 : command;
		const Vector2 base = relative ? pen : Vector2();

		const auto number = [&](double &r_value) { return _read_number(p_data, at, r_value); };
		const auto point = [&](Vector2 &r_point) {
			double x = 0, y = 0;
			if (!number(x) || !number(y)) {
				return false;
			}
			r_point = base + Vector2(x, y);
			return true;
		};

		SvgSegment segment;
		bool good = true;
		if (kind == 'Z') {
			segment.command = 'Z';
			segment.to = start;
			command = 0;
		} else if (kind == 'M' || kind == 'L') {
			segment.command = kind;
			good = point(segment.to);
		} else if (kind == 'H' || kind == 'V') {
			double value = 0;
			good = number(value);
			segment.command = 'L';
			segment.to = pen;
			if (kind == 'H') {
				segment.to.x = relative ? pen.x + value : value;
			} else {
				segment.to.y = relative ? pen.y + value : value;
			}
		} else if (kind == 'C' || kind == 'S') {
			segment.command = 'C';
			if (kind == 'C') {
				good = point(segment.control[0]);
			} else {
				segment.control[0] = last == 'C' ? pen * 2 - last_control : pen;
			}
			good = good && point(segment.control[1]) && point(segment.to);
		} else if (kind == 'Q' || kind == 'T') {
			segment.command = 'Q';
			if (kind == 'Q') {
				good = point(segment.control[0]);
			} else {
				segment.control[0] = last == 'Q' ? pen * 2 - last_control : pen;
			}
			good = good && point(segment.to);
		} else if (kind == 'A') {
			segment.command = 'A';
			double rx = 0, ry = 0, rotation = 0;
			good = number(rx) && number(ry) && number(rotation);
			// The two flags need no space between them.
			const auto flag = [&](bool &r_flag) {
				while (at < length && (_is_space(p_data[at]) || p_data[at] == ',')) {
					at++;
				}
				if (at >= length || (p_data[at] != '0' && p_data[at] != '1')) {
					return false;
				}
				r_flag = p_data[at++] == '1';
				return true;
			};
			good = good && flag(segment.large) && flag(segment.sweep) && point(segment.to);
			segment.radius = Vector2(Math::abs(rx), Math::abs(ry));
			segment.rotation = rotation;
		} else {
			break;
		}
		if (!good) {
			break;
		}

		segments.push_back(segment);
		pen = segment.to;
		last = segment.command;
		if (segment.command == 'C') {
			last_control = segment.control[1];
		} else if (segment.command == 'Q') {
			last_control = segment.control[0];
		}
		if (kind == 'M') {
			start = pen;
			// Further pairs after a move are lines.
			command = relative ? 'l' : 'L';
		}
	}
	return segments;
}

String VectorDocument::path_text(const Vector<SvgSegment> &p_segments) {
	StringBuilder result;
	const auto point = [&](const Vector2 &p_point) { result.append(" " + _num(p_point.x) + " " + _num(p_point.y)); };
	for (int i = 0; i < p_segments.size(); i++) {
		const SvgSegment &segment = p_segments[i];
		result.append((i ? " " : "") + String::chr(segment.command));
		if (segment.command == 'C') {
			point(segment.control[0]);
			point(segment.control[1]);
		} else if (segment.command == 'Q') {
			point(segment.control[0]);
		} else if (segment.command == 'A') {
			point(segment.radius);
			result.append(" " + _num(segment.rotation) + " " + itos(segment.large) + " " + itos(segment.sweep));
		}
		if (segment.command != 'Z') {
			point(segment.to);
		}
	}
	return result.as_string();
}

PackedVector2Array VectorDocument::parse_points(const String &p_text) {
	const LocalVector<double> values = _numbers(p_text);
	PackedVector2Array points;
	for (uint32_t i = 0; i + 1 < values.size(); i += 2) {
		points.push_back(Vector2(values[i], values[i + 1]));
	}
	return points;
}

String VectorDocument::points_text(const PackedVector2Array &p_points) {
	StringBuilder result;
	for (int i = 0; i < p_points.size(); i++) {
		result.append((i ? " " : "") + _num(p_points[i].x) + "," + _num(p_points[i].y));
	}
	return result.as_string();
}

// ---- outlines ----

static void _ellipse(const Vector2 &p_centre, const Vector2 &p_radius, double p_rotation, double p_from, double p_sweep, PackedVector2Array &r_points) {
	const int steps = MAX(2, (int)Math::ceil(Math::abs(p_sweep) / Math::TAU * 64));
	const Vector2 axis(Math::cos(p_rotation), Math::sin(p_rotation));
	for (int i = 0; i <= steps; i++) {
		const double angle = p_from + p_sweep * i / steps;
		const Vector2 local(Math::cos(angle) * p_radius.x, Math::sin(angle) * p_radius.y);
		r_points.push_back(p_centre + axis * local.x + axis.orthogonal() * -local.y);
	}
}

// An SVG arc is given by its ends; this finds the ellipse it lies on.
static void _arc(const Vector2 &p_from, const SvgSegment &p_segment, PackedVector2Array &r_points) {
	Vector2 radius = p_segment.radius;
	if (radius.x <= 0 || radius.y <= 0 || p_from.is_equal_approx(p_segment.to)) {
		r_points.push_back(p_segment.to);
		return;
	}
	const double rotation = Math::deg_to_rad(p_segment.rotation);
	const Vector2 half = ((p_from - p_segment.to) / 2).rotated(-rotation);
	const double excess = (half.x * half.x) / (radius.x * radius.x) + (half.y * half.y) / (radius.y * radius.y);
	if (excess > 1) {
		radius *= Math::sqrt(excess);
	}
	const double rx2 = radius.x * radius.x, ry2 = radius.y * radius.y;
	const double below = rx2 * half.y * half.y + ry2 * half.x * half.x;
	double factor = below > 0 ? Math::sqrt(MAX(0.0, (rx2 * ry2 - below) / below)) : 0;
	if (p_segment.large == p_segment.sweep) {
		factor = -factor;
	}
	const Vector2 centre_turned(factor * radius.x * half.y / radius.y, -factor * radius.y * half.x / radius.x);
	const Vector2 centre = centre_turned.rotated(rotation) + (p_from + p_segment.to) / 2;
	const double start = Math::atan2((half.y - centre_turned.y) / radius.y, (half.x - centre_turned.x) / radius.x);
	const double end = Math::atan2((-half.y - centre_turned.y) / radius.y, (-half.x - centre_turned.x) / radius.x);
	double sweep = end - start;
	if (p_segment.sweep && sweep < 0) {
		sweep += Math::TAU;
	} else if (!p_segment.sweep && sweep > 0) {
		sweep -= Math::TAU;
	}
	_ellipse(centre, radius, rotation, start, sweep, r_points);
}

void VectorDocument::outline(const Ref<SvgNode> &p_node, LocalVector<PackedVector2Array> &r_lines) {
	r_lines.clear();
	const String &kind = p_node->name;
	PackedVector2Array line;
	const auto box = [&](const Rect2 &p_rect) {
		line.push_back(p_rect.position);
		line.push_back(p_rect.position + Vector2(p_rect.size.x, 0));
		line.push_back(p_rect.get_end());
		line.push_back(p_rect.position + Vector2(0, p_rect.size.y));
		line.push_back(p_rect.position);
	};

	if (kind == "rect" || kind == "image" || kind == "use") {
		box(Rect2(p_node->number("x"), p_node->number("y"), p_node->number("width", 16), p_node->number("height", 16)));
	} else if (kind == "circle" || kind == "ellipse") {
		const Vector2 radius = kind == "circle" ? Vector2(p_node->number("r"), p_node->number("r")) : Vector2(p_node->number("rx"), p_node->number("ry"));
		_ellipse(Vector2(p_node->number("cx"), p_node->number("cy")), radius, 0, 0, Math::TAU, line);
	} else if (kind == "line") {
		line.push_back(Vector2(p_node->number("x1"), p_node->number("y1")));
		line.push_back(Vector2(p_node->number("x2"), p_node->number("y2")));
	} else if (kind == "polyline" || kind == "polygon") {
		line = parse_points(p_node->get("points"));
		if (kind == "polygon" && !line.is_empty()) {
			line.push_back(line[0]);
		}
	} else if (kind == "text") {
		// The letters themselves are not measured: a box about the right size.
		int letters = 0;
		for (const Ref<SvgNode> &child : p_node->children) {
			letters += child->element ? 4 : child->raw.strip_edges().length();
		}
		const double size = property(p_node.ptr(), "font-size").is_empty() ? 16.0 : property(p_node.ptr(), "font-size").to_float();
		const double width = MAX(1, letters) * size * 0.6;
		const String anchor = property(p_node.ptr(), "text-anchor");
		const double shift = anchor == "middle" ? width / 2 : (anchor == "end" ? width : 0);
		box(Rect2(p_node->number("x") - shift, p_node->number("y") - size * 0.8, width, size));
	} else if (kind == "path") {
		Vector2 pen;
		for (const SvgSegment &segment : parse_path(p_node->get("d"))) {
			if (segment.command == 'M') {
				if (line.size() > 1) {
					r_lines.push_back(line);
				}
				line.clear();
				line.push_back(segment.to);
			} else if (segment.command == 'C' || segment.command == 'Q') {
				for (int i = 1; i <= 16; i++) {
					const double t = i / 16.0, u = 1 - t;
					line.push_back(segment.command == 'C'
									? pen * (u * u * u) + segment.control[0] * (3 * u * u * t) + segment.control[1] * (3 * u * t * t) + segment.to * (t * t * t)
									: pen * (u * u) + segment.control[0] * (2 * u * t) + segment.to * (t * t));
				}
			} else if (segment.command == 'A') {
				_arc(pen, segment, line);
			} else {
				line.push_back(segment.to);
			}
			pen = segment.to;
		}
	}
	if (line.size() > 1) {
		r_lines.push_back(line);
	}
}

// ---- reshaping ----

void VectorDocument::handles(const Ref<SvgNode> &p_node, LocalVector<SvgHandle> &r_handles) {
	r_handles.clear();
	const String &kind = p_node->name;
	const auto add = [&](const Vector2 &p_at) { r_handles.push_back({ p_at, p_at, false }); };

	if (kind == "rect" || kind == "image") {
		const Rect2 rect(p_node->number("x"), p_node->number("y"), p_node->number("width"), p_node->number("height"));
		add(rect.position);
		add(rect.position + Vector2(rect.size.x, 0));
		add(rect.get_end());
		add(rect.position + Vector2(0, rect.size.y));
	} else if (kind == "circle" || kind == "ellipse") {
		const Vector2 centre(p_node->number("cx"), p_node->number("cy"));
		add(centre);
		add(centre + Vector2(p_node->number(kind == "circle" ? "r" : "rx"), 0));
		if (kind == "ellipse") {
			add(centre + Vector2(0, p_node->number("ry")));
		}
	} else if (kind == "line") {
		add(Vector2(p_node->number("x1"), p_node->number("y1")));
		add(Vector2(p_node->number("x2"), p_node->number("y2")));
	} else if (kind == "polyline" || kind == "polygon") {
		for (const Vector2 &point : parse_points(p_node->get("points"))) {
			add(point);
		}
	} else if (kind == "path") {
		// For each segment its control points, then its end.
		Vector2 pen;
		for (const SvgSegment &segment : parse_path(p_node->get("d"))) {
			if (segment.command == 'C') {
				r_handles.push_back({ segment.control[0], pen, true });
				r_handles.push_back({ segment.control[1], segment.to, true });
			} else if (segment.command == 'Q') {
				r_handles.push_back({ segment.control[0], segment.to, true });
			}
			if (segment.command != 'Z') {
				add(segment.to);
			}
			pen = segment.to;
		}
	} else if (kind == "text" || kind == "use") {
		add(Vector2(p_node->number("x"), p_node->number("y")));
	}
}

void VectorDocument::move_handle(const Ref<SvgNode> &p_node, int p_handle, const Vector2 &p_to) {
	const String &kind = p_node->name;
	if (kind == "rect" || kind == "image") {
		Vector2 from(p_node->number("x"), p_node->number("y"));
		Vector2 to = from + Vector2(p_node->number("width"), p_node->number("height"));
		// The corners are clockwise from the top left.
		(p_handle == 0 || p_handle == 3 ? from.x : to.x) = p_to.x;
		(p_handle < 2 ? from.y : to.y) = p_to.y;
		p_node->set_number("x", MIN(from.x, to.x));
		p_node->set_number("y", MIN(from.y, to.y));
		p_node->set_number("width", Math::abs(to.x - from.x));
		p_node->set_number("height", Math::abs(to.y - from.y));
	} else if (kind == "circle" || kind == "ellipse") {
		const Vector2 centre(p_node->number("cx"), p_node->number("cy"));
		if (p_handle == 0) {
			p_node->set_number("cx", p_to.x);
			p_node->set_number("cy", p_to.y);
		} else if (kind == "circle") {
			p_node->set_number("r", centre.distance_to(p_to));
		} else if (p_handle == 1) {
			p_node->set_number("rx", Math::abs(p_to.x - centre.x));
		} else {
			p_node->set_number("ry", Math::abs(p_to.y - centre.y));
		}
	} else if (kind == "line") {
		p_node->set_number(p_handle == 0 ? "x1" : "x2", p_to.x);
		p_node->set_number(p_handle == 0 ? "y1" : "y2", p_to.y);
	} else if (kind == "polyline" || kind == "polygon") {
		PackedVector2Array points = parse_points(p_node->get("points"));
		ERR_FAIL_INDEX(p_handle, points.size());
		points.set(p_handle, p_to);
		p_node->set("points", points_text(points));
	} else if (kind == "path") {
		Vector<SvgSegment> segments = parse_path(p_node->get("d"));
		int index = 0;
		for (int i = 0; i < segments.size(); i++) {
			SvgSegment &segment = segments.write[i];
			const int controls = segment.command == 'C' ? 2 : (segment.command == 'Q' ? 1 : 0);
			if (p_handle < index + controls) {
				segment.control[p_handle - index] = p_to;
				break;
			}
			index += controls;
			if (segment.command == 'Z') {
				continue;
			}
			if (p_handle == index) {
				// An anchor takes the control points beside it along.
				const Vector2 by = p_to - segment.to;
				segment.to = p_to;
				if (segment.command == 'C') {
					segment.control[1] += by;
				}
				if (i + 1 < segments.size() && segments[i + 1].command == 'C') {
					segments.write[i + 1].control[0] += by;
				}
				break;
			}
			index++;
		}
		p_node->set("d", path_text(segments));
	} else if (kind == "text" || kind == "use") {
		p_node->set_number("x", p_to.x);
		p_node->set_number("y", p_to.y);
	}
}

bool VectorDocument::remove_handle(const Ref<SvgNode> &p_node, int p_handle) {
	const String &kind = p_node->name;
	if (kind == "polyline" || kind == "polygon") {
		PackedVector2Array points = parse_points(p_node->get("points"));
		if (p_handle < 0 || p_handle >= points.size() || points.size() < 3) {
			return false;
		}
		points.remove_at(p_handle);
		p_node->set("points", points_text(points));
		return true;
	}
	if (kind != "path") {
		return false;
	}
	Vector<SvgSegment> segments = parse_path(p_node->get("d"));
	int index = 0;
	for (int i = 0; i < segments.size(); i++) {
		index += segments[i].command == 'C' ? 2 : (segments[i].command == 'Q' ? 1 : 0);
		if (segments[i].command == 'Z') {
			continue;
		}
		if (p_handle == index) {
			if (segments.size() < 3) {
				return false;
			}
			// Without its first point, the next one starts the path.
			if (segments[i].command == 'M' && i + 1 < segments.size()) {
				segments.write[i + 1].command = 'M';
			}
			segments.remove_at(i);
			p_node->set("d", path_text(segments));
			return true;
		}
		index++;
	}
	return false;
}

// ---- style ----

String VectorDocument::property(const SvgNode *p_node, const String &p_name) {
	for (const String &part : p_node->get("style").split(";", false)) {
		if (part.get_slice(":", 0).strip_edges() == p_name) {
			return part.substr(part.find_char(':') + 1).strip_edges();
		}
	}
	return p_node->get(p_name);
}

void VectorDocument::set_property(const Ref<SvgNode> &p_node, const String &p_name, const String &p_value) {
	// A style sheet outranks attributes, but not the style attribute.
	bool sheet = false;
	LocalVector<const SvgNode *> look;
	look.push_back(root.ptr());
	for (uint32_t i = 0; i < look.size() && !sheet; i++) {
		sheet = look[i]->name == "style";
		for (const Ref<SvgNode> &child : look[i]->children) {
			if (child->element) {
				look.push_back(child.ptr());
			}
		}
	}

	Vector<String> parts = p_node->get("style").split(";", false);
	bool found = false;
	for (int i = 0; i < parts.size(); i++) {
		if (parts[i].get_slice(":", 0).strip_edges() == p_name) {
			parts.write[i] = p_name + ":" + p_value;
			found = true;
		}
	}
	if (found || sheet) {
		if (!found) {
			parts.push_back(p_name + ":" + p_value);
		}
		p_node->set("style", String(";").join(parts));
	} else {
		p_node->set(p_name, p_value);
	}
}

bool VectorDocument::parse_colour(const String &p_text, Color &r_colour) {
	const String text = p_text.strip_edges().to_lower();
	if (text.is_empty() || text == "none" || text.begins_with("url(")) {
		return false;
	}
	if (text.begins_with("rgb")) {
		const LocalVector<double> v = _numbers(text.substr(text.find_char('(') + 1).replace("%", " "));
		if (v.size() < 3) {
			return false;
		}
		const double full = text.contains_char('%') ? 100.0 : 255.0;
		r_colour = Color(v[0] / full, v[1] / full, v[2] / full);
		return true;
	}
	// Names whose SVG meaning is not Godot's.
	const char *names[][2] = { { "green", "008000" }, { "gray", "808080" }, { "grey", "808080" }, { "maroon", "800000" }, { "purple", "800080" } };
	for (const auto &name : names) {
		if (text == name[0]) {
			r_colour = Color::html(name[1]);
			return true;
		}
	}
	const Color unknown(-1, -1, -1);
	const Color colour = Color::from_string(text, unknown);
	if (colour == unknown) {
		return false;
	}
	r_colour = colour;
	return true;
}
