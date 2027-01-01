#include "mesh_uvs.h"

#include "core/io/image.h"
#include "core/math/geometry_2d.h"
#include "core/object/class_db.h"
#include "core/templates/hash_map.h"

// Seams are kept with the mesh, as pairs of points.
static const char *SEAMS_META = "uv_seams";

void MeshUVs::_bind_methods() {
	ClassDB::bind_method(D_METHOD("open", "mesh", "surface", "channel"), &MeshUVs::open, DEFVAL(0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_face_count"), &MeshUVs::get_face_count);
	ClassDB::bind_method(D_METHOD("get_uv", "corner"), &MeshUVs::get_uv);
	ClassDB::bind_method(D_METHOD("set_uv", "corner", "uv"), &MeshUVs::set_uv);
	ClassDB::bind_method(D_METHOD("get_position", "corner"), &MeshUVs::get_position);
	ClassDB::bind_method(D_METHOD("is_selected", "corner"), &MeshUVs::is_selected);
	ClassDB::bind_method(D_METHOD("is_face_selected", "face"), &MeshUVs::is_face_selected);
	ClassDB::bind_method(D_METHOD("get_selected_count"), &MeshUVs::get_selected_count);
	ClassDB::bind_method(D_METHOD("clear_selection"), &MeshUVs::clear_selection);
	ClassDB::bind_method(D_METHOD("select_all"), &MeshUVs::select_all);
	ClassDB::bind_method(D_METHOD("select_at", "point", "reach", "mode", "add"), &MeshUVs::select_at);
	ClassDB::bind_method(D_METHOD("select_rect", "rect", "mode", "add"), &MeshUVs::select_rect);
	ClassDB::bind_method(D_METHOD("select_face", "face", "add"), &MeshUVs::select_face);
	ClassDB::bind_method(D_METHOD("select_linked"), &MeshUVs::select_linked);
	ClassDB::bind_method(D_METHOD("transform_selected", "by"), &MeshUVs::transform_selected);
	ClassDB::bind_method(D_METHOD("weld_selected"), &MeshUVs::weld_selected);
	ClassDB::bind_method(D_METHOD("split_selected"), &MeshUVs::split_selected);
	ClassDB::bind_method(D_METHOD("snap_selected", "pixels"), &MeshUVs::snap_selected);
	ClassDB::bind_method(D_METHOD("smart_unwrap", "angle_limit", "margin"), &MeshUVs::smart_unwrap, DEFVAL(1.15), DEFVAL(0.01));
	ClassDB::bind_method(D_METHOD("unwrap", "margin"), &MeshUVs::unwrap, DEFVAL(0.01));
	ClassDB::bind_method(D_METHOD("project", "projection", "view"), &MeshUVs::project, DEFVAL(Transform3D()));
	ClassDB::bind_method(D_METHOD("pack_islands", "margin"), &MeshUVs::pack_islands, DEFVAL(0.01));
	ClassDB::bind_method(D_METHOD("get_island_count"), &MeshUVs::get_island_count);
	ClassDB::bind_method(D_METHOD("set_seam", "corner_a", "corner_b", "on"), &MeshUVs::set_seam);
	ClassDB::bind_method(D_METHOD("is_seam", "corner_a", "corner_b"), &MeshUVs::is_seam);
	ClassDB::bind_method(D_METHOD("clear_seams"), &MeshUVs::clear_seams);
	ClassDB::bind_method(D_METHOD("seams_from_islands"), &MeshUVs::seams_from_islands);
	ClassDB::bind_method(D_METHOD("build_mesh"), &MeshUVs::build_mesh);
	ClassDB::bind_method(D_METHOD("draw_layout", "size"), &MeshUVs::draw_layout);

	BIND_ENUM_CONSTANT(PROJECT_X);
	BIND_ENUM_CONSTANT(PROJECT_Y);
	BIND_ENUM_CONSTANT(PROJECT_Z);
	BIND_ENUM_CONSTANT(PROJECT_BOX);
	BIND_ENUM_CONSTANT(PROJECT_CYLINDER);
	BIND_ENUM_CONSTANT(PROJECT_SPHERE);
	BIND_ENUM_CONSTANT(PROJECT_VIEW);
	BIND_ENUM_CONSTANT(SELECT_VERTEX);
	BIND_ENUM_CONSTANT(SELECT_EDGE);
	BIND_ENUM_CONSTANT(SELECT_FACE);
	BIND_ENUM_CONSTANT(SELECT_ISLAND);
}

Vector2i MeshUVs::_edge(int p_a, int p_b) const {
	const int a = place[corner_vertex[p_a]];
	const int b = place[corner_vertex[p_b]];
	return Vector2i(MIN(a, b), MAX(a, b));
}

Vector2i MeshUVs::_uv_key(int p_corner) const {
	return Vector2i((uv[p_corner] * 100000.0f).round());
}

// Godot's front faces are wound clockwise.
Vector3 MeshUVs::_normal(int p_face) const {
	const Vector3 a = get_position(p_face * 3);
	return (get_position(p_face * 3 + 2) - a).cross(get_position(p_face * 3 + 1) - a);
}

Error MeshUVs::open(const Ref<Mesh> &p_mesh, int p_surface, int p_channel) {
	ERR_FAIL_COND_V(p_mesh.is_null(), ERR_INVALID_PARAMETER);
	ERR_FAIL_INDEX_V(p_surface, p_mesh->get_surface_count(), ERR_INVALID_PARAMETER);
	ERR_FAIL_INDEX_V(p_channel, 2, ERR_INVALID_PARAMETER);
	const ArrayMesh *array_mesh = Object::cast_to<ArrayMesh>(p_mesh.ptr());
	ERR_FAIL_COND_V_MSG(array_mesh && array_mesh->surface_get_primitive_type(p_surface) != Mesh::PRIMITIVE_TRIANGLES, ERR_UNAVAILABLE, "Only triangle surfaces have UVs to edit.");

	const Array arrays = p_mesh->surface_get_arrays(p_surface);
	const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
	PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
	const PackedVector2Array coordinates = arrays[p_channel == 0 ? Mesh::ARRAY_TEX_UV : Mesh::ARRAY_TEX_UV2];
	const int corners = (indices.is_empty() ? vertices.size() : indices.size()) / 3 * 3;
	ERR_FAIL_COND_V_MSG(corners == 0, ERR_UNAVAILABLE, "The surface has no triangles.");

	source = p_mesh;
	surface = p_surface;
	channel = p_channel;
	positions = vertices;
	corner_vertex.resize(corners);
	uv.resize(corners);
	selected.resize(corners);
	for (int i = 0; i < corners; i++) {
		corner_vertex[i] = indices.is_empty() ? i : indices[i];
		uv[i] = coordinates.size() == vertices.size() ? coordinates[corner_vertex[i]] : Vector2();
		selected[i] = false;
	}

	AABB bounds(vertices[0], Vector3());
	for (const Vector3 &vertex : vertices) {
		bounds.expand_to(vertex);
	}
	const float grid = MAX(bounds.size.length(), 0.001f) * 0.00001f;
	HashMap<Vector3i, int> at;
	place.resize(vertices.size());
	for (int i = 0; i < vertices.size(); i++) {
		const Vector3i key = Vector3i((vertices[i] / grid).round());
		if (!at.has(key)) {
			at[key] = at.size();
		}
		place[i] = at[key];
	}

	seams.clear();
	if (source->has_meta(SEAMS_META)) {
		const Dictionary all = source->get_meta(SEAMS_META);
		const PackedVector3Array ends = all.get(surface, PackedVector3Array());
		for (int i = 0; i + 1 < ends.size(); i += 2) {
			const Vector3i a = Vector3i((ends[i] / grid).round());
			const Vector3i b = Vector3i((ends[i + 1] / grid).round());
			if (at.has(a) && at.has(b)) {
				seams.insert(Vector2i(MIN(at[a], at[b]), MAX(at[a], at[b])));
			}
		}
	}
	return OK;
}

Vector2 MeshUVs::get_uv(int p_corner) const {
	ERR_FAIL_INDEX_V(p_corner, (int)uv.size(), Vector2());
	return uv[p_corner];
}

void MeshUVs::set_uv(int p_corner, const Vector2 &p_uv) {
	ERR_FAIL_INDEX(p_corner, (int)uv.size());
	uv[p_corner] = p_uv;
}

Vector3 MeshUVs::get_position(int p_corner) const {
	ERR_FAIL_INDEX_V(p_corner, (int)corner_vertex.size(), Vector3());
	return positions[corner_vertex[p_corner]];
}

bool MeshUVs::is_selected(int p_corner) const {
	ERR_FAIL_INDEX_V(p_corner, (int)selected.size(), false);
	return selected[p_corner];
}

bool MeshUVs::is_face_selected(int p_face) const {
	ERR_FAIL_INDEX_V(p_face, _faces(), false);
	return selected[p_face * 3] && selected[p_face * 3 + 1] && selected[p_face * 3 + 2];
}

int MeshUVs::get_selected_count() const {
	int count = 0;
	for (const bool on : selected) {
		count += on ? 1 : 0;
	}
	return count;
}

void MeshUVs::clear_selection() {
	for (bool &on : selected) {
		on = false;
	}
}

void MeshUVs::select_all() {
	for (bool &on : selected) {
		on = true;
	}
}

// Corners at the same place on the mesh and the same point of the picture are
// one point to whoever is editing.
void MeshUVs::_grouped(LocalVector<int> &r_group, LocalVector<LocalVector<int>> &r_members) const {
	HashMap<Vector4i, int> found;
	r_group.resize(uv.size());
	for (uint32_t i = 0; i < uv.size(); i++) {
		const Vector2i at = _uv_key(i);
		const Vector4i key(place[corner_vertex[i]], at.x, at.y, 0);
		if (!found.has(key)) {
			found[key] = r_members.size();
			r_members.push_back(LocalVector<int>());
		}
		r_group[i] = found[key];
		r_members[r_group[i]].push_back(i);
	}
}

// Faces joined along an edge whose ends are together in the picture.
void MeshUVs::_islands(LocalVector<int> &r_island, int &r_count) const {
	LocalVector<int> group;
	LocalVector<LocalVector<int>> members;
	_grouped(group, members);
	HashMap<Vector2i, LocalVector<int>> sides;
	for (uint32_t i = 0; i < uv.size(); i++) {
		const int a = group[i];
		const int b = group[i - i % 3 + (i + 1) % 3];
		sides[Vector2i(MIN(a, b), MAX(a, b))].push_back(i / 3);
	}
	r_island.resize(_faces());
	for (int &island : r_island) {
		island = -1;
	}
	r_count = 0;
	LocalVector<int> open_faces;
	for (int first = 0; first < _faces(); first++) {
		if (r_island[first] >= 0) {
			continue;
		}
		r_island[first] = r_count;
		open_faces.push_back(first);
		while (!open_faces.is_empty()) {
			const int face = open_faces[open_faces.size() - 1];
			open_faces.resize(open_faces.size() - 1);
			for (int j = 0; j < 3; j++) {
				const int a = group[face * 3 + j];
				const int b = group[face * 3 + (j + 1) % 3];
				for (const int other : sides[Vector2i(MIN(a, b), MAX(a, b))]) {
					if (r_island[other] < 0) {
						r_island[other] = r_count;
						open_faces.push_back(other);
					}
				}
			}
		}
		r_count++;
	}
}

int MeshUVs::get_island_count() const {
	LocalVector<int> island;
	int count = 0;
	_islands(island, count);
	return count;
}

bool MeshUVs::select_at(const Vector2 &p_point, float p_reach, SelectMode p_mode, bool p_add) {
	LocalVector<int> found; // Corners to switch on.
	if (p_mode == SELECT_VERTEX) {
		float best = p_reach;
		int nearest = -1;
		for (uint32_t i = 0; i < uv.size(); i++) {
			if (uv[i].distance_to(p_point) <= best) {
				best = uv[i].distance_to(p_point);
				nearest = i;
			}
		}
		if (nearest >= 0) {
			found.push_back(nearest);
		}
	} else if (p_mode == SELECT_EDGE) {
		float best = p_reach;
		int nearest = -1;
		for (uint32_t i = 0; i < uv.size(); i++) {
			const float distance = Geometry2D::get_closest_point_to_segment(p_point, uv[i], uv[i - i % 3 + (i + 1) % 3]).distance_to(p_point);
			if (distance <= best) {
				best = distance;
				nearest = i;
			}
		}
		if (nearest >= 0) {
			found.push_back(nearest);
			found.push_back(nearest - nearest % 3 + (nearest + 1) % 3);
		}
	} else {
		for (int face = 0; face < _faces(); face++) {
			if (Geometry2D::is_point_in_triangle(p_point, uv[face * 3], uv[face * 3 + 1], uv[face * 3 + 2])) {
				found.push_back(face * 3);
				found.push_back(face * 3 + 1);
				found.push_back(face * 3 + 2);
				break;
			}
		}
	}

	// A click on what is already selected, with Shift, takes it away again.
	bool was_on = !found.is_empty();
	for (const int corner : found) {
		was_on = was_on && selected[corner];
	}
	if (!p_add) {
		clear_selection();
	}
	if (found.is_empty()) {
		return false;
	}
	const bool on = !(p_add && was_on);

	LocalVector<int> group;
	LocalVector<LocalVector<int>> members;
	_grouped(group, members);
	if (p_mode == SELECT_VERTEX || p_mode == SELECT_EDGE) {
		for (const int corner : found) {
			for (const int member : members[group[corner]]) {
				selected[member] = on;
			}
		}
	} else if (p_mode == SELECT_FACE) {
		// Only the face's own corners, so that moving it tears it free.
		for (const int corner : found) {
			selected[corner] = on;
		}
	} else {
		LocalVector<int> island;
		int count = 0;
		_islands(island, count);
		for (uint32_t i = 0; i < uv.size(); i++) {
			if (island[i / 3] == island[found[0] / 3]) {
				selected[i] = on;
			}
		}
	}
	return true;
}

void MeshUVs::select_rect(const Rect2 &p_rect, SelectMode p_mode, bool p_add) {
	if (!p_add) {
		clear_selection();
	}
	const Rect2 rect = p_rect.abs();
	if (p_mode == SELECT_FACE) {
		for (int face = 0; face < _faces(); face++) {
			if (rect.has_point(uv[face * 3]) && rect.has_point(uv[face * 3 + 1]) && rect.has_point(uv[face * 3 + 2])) {
				selected[face * 3] = selected[face * 3 + 1] = selected[face * 3 + 2] = true;
			}
		}
		return;
	}
	for (uint32_t i = 0; i < uv.size(); i++) {
		if (rect.has_point(uv[i])) {
			selected[i] = true;
		}
	}
	if (p_mode == SELECT_ISLAND) {
		select_linked();
	}
}

void MeshUVs::select_face(int p_face, bool p_add) {
	ERR_FAIL_INDEX(p_face, _faces());
	const bool was_on = is_face_selected(p_face);
	if (!p_add) {
		clear_selection();
	}
	for (int j = 0; j < 3; j++) {
		selected[p_face * 3 + j] = !(p_add && was_on);
	}
}

void MeshUVs::select_linked() {
	LocalVector<int> island;
	int count = 0;
	_islands(island, count);
	LocalVector<bool> touched;
	touched.resize(count);
	for (bool &on : touched) {
		on = false;
	}
	for (uint32_t i = 0; i < uv.size(); i++) {
		if (selected[i]) {
			touched[island[i / 3]] = true;
		}
	}
	for (uint32_t i = 0; i < uv.size(); i++) {
		selected[i] = touched[island[i / 3]];
	}
}

void MeshUVs::_target_faces(LocalVector<int> &r_faces) const {
	for (int face = 0; face < _faces(); face++) {
		if (is_face_selected(face)) {
			r_faces.push_back(face);
		}
	}
	if (r_faces.is_empty()) {
		for (int face = 0; face < _faces(); face++) {
			r_faces.push_back(face);
		}
	}
}

void MeshUVs::transform_selected(const Transform2D &p_by) {
	const bool all = get_selected_count() == 0;
	for (uint32_t i = 0; i < uv.size(); i++) {
		if (all || selected[i]) {
			uv[i] = p_by.xform(uv[i]);
		}
	}
}

// Brings the selected corners of each place on the mesh to their middle.
void MeshUVs::weld_selected() {
	HashMap<int, Vector2> sum;
	HashMap<int, int> count;
	for (uint32_t i = 0; i < uv.size(); i++) {
		if (selected[i]) {
			sum[place[corner_vertex[i]]] += uv[i];
			count[place[corner_vertex[i]]]++;
		}
	}
	for (uint32_t i = 0; i < uv.size(); i++) {
		if (selected[i]) {
			uv[i] = sum[place[corner_vertex[i]]] / count[place[corner_vertex[i]]];
		}
	}
}

// Draws each selected face in a little, which parts it from its neighbours.
void MeshUVs::split_selected() {
	for (int face = 0; face < _faces(); face++) {
		if (is_face_selected(face)) {
			const Vector2 middle = (uv[face * 3] + uv[face * 3 + 1] + uv[face * 3 + 2]) / 3.0f;
			for (int j = 0; j < 3; j++) {
				uv[face * 3 + j] = uv[face * 3 + j].lerp(middle, 0.05f);
			}
		}
	}
}

void MeshUVs::snap_selected(const Vector2i &p_pixels) {
	ERR_FAIL_COND(p_pixels.x < 1 || p_pixels.y < 1);
	const bool all = get_selected_count() == 0;
	for (uint32_t i = 0; i < uv.size(); i++) {
		if (all || selected[i]) {
			uv[i] = (uv[i] * Vector2(p_pixels)).round() / Vector2(p_pixels);
		}
	}
}

// Lays faces flat on the plane they mostly face, seen from outside.
void MeshUVs::_flatten(const LocalVector<int> &p_faces, const Vector3 &p_normal) {
	const Vector3 normal = p_normal.is_zero_approx() ? Vector3(0, 0, 1) : p_normal.normalized();
	const Vector3 up = Math::abs(normal.y) > 0.99f ? Vector3(0, 0, -SIGN(normal.y)) : Vector3(0, 1, 0);
	const Vector3 right = up.cross(normal).normalized();
	const Vector3 top = normal.cross(right);
	for (const int face : p_faces) {
		for (int j = 0; j < 3; j++) {
			const Vector3 point = get_position(face * 3 + j);
			uv[face * 3 + j] = Vector2(point.dot(right), -point.dot(top));
		}
	}
}

// Gathers neighbouring faces that face nearly the same way, largest first.
void MeshUVs::_charts_by_angle(const LocalVector<int> &p_faces, float p_limit, LocalVector<LocalVector<int>> &r_charts) const {
	HashMap<Vector2i, LocalVector<int>> sides;
	LocalVector<Vector3> normals;
	normals.resize(_faces());
	HashMap<int, int> wanted; // Face to chart, -1 until given one.
	LocalVector<Pair<float, int>> by_area;
	for (const int face : p_faces) {
		normals[face] = _normal(face);
		by_area.push_back(Pair<float, int>(-normals[face].length(), face));
		wanted[face] = -1;
		for (int j = 0; j < 3; j++) {
			sides[_edge(face * 3 + j, face * 3 + (j + 1) % 3)].push_back(face);
		}
	}
	by_area.sort_custom<PairSort<float, int>>();
	const float least = Math::cos(p_limit);
	LocalVector<int> open_faces;
	for (const Pair<float, int> &seed : by_area) {
		if (wanted[seed.second] >= 0) {
			continue;
		}
		const Vector3 direction = normals[seed.second].normalized();
		LocalVector<int> chart;
		wanted[seed.second] = r_charts.size();
		open_faces.push_back(seed.second);
		while (!open_faces.is_empty()) {
			const int face = open_faces[open_faces.size() - 1];
			open_faces.resize(open_faces.size() - 1);
			chart.push_back(face);
			for (int j = 0; j < 3; j++) {
				for (const int other : sides[_edge(face * 3 + j, face * 3 + (j + 1) % 3)]) {
					if (wanted[other] < 0 && (normals[other].is_zero_approx() || normals[other].normalized().dot(direction) >= least)) {
						wanted[other] = r_charts.size();
						open_faces.push_back(other);
					}
				}
			}
		}
		r_charts.push_back(chart);
	}
}

// Least squares conformal mapping: the flattening that keeps triangles' angles
// as nearly as it can, solved by conjugate gradients. Fails for a piece with no
// edge to open it along.
bool MeshUVs::_conformal(const LocalVector<int> &p_faces) {
	// Corners are one unknown where their faces meet along an uncut edge.
	HashMap<int, int> parent;
	auto root = [&](int p_corner) {
		while (parent[p_corner] != p_corner) {
			parent[p_corner] = parent[parent[p_corner]];
			p_corner = parent[p_corner];
		}
		return p_corner;
	};
	HashMap<Vector2i, LocalVector<int>> sides;
	for (const int face : p_faces) {
		for (int j = 0; j < 3; j++) {
			parent[face * 3 + j] = face * 3 + j;
			sides[_edge(face * 3 + j, face * 3 + (j + 1) % 3)].push_back(face * 3 + j);
		}
	}
	for (const KeyValue<Vector2i, LocalVector<int>> &E : sides) {
		if (E.value.size() != 2 || seams.has(E.key)) {
			continue;
		}
		const int first = E.value[0];
		const int second = E.value[1];
		const int ends_first[2] = { first, first - first % 3 + (first + 1) % 3 };
		const int ends_second[2] = { second, second - second % 3 + (second + 1) % 3 };
		for (const int a : ends_first) {
			for (const int b : ends_second) {
				if (place[corner_vertex[a]] == place[corner_vertex[b]]) {
					parent[root(a)] = root(b);
				}
			}
		}
	}
	HashMap<int, int> number;
	LocalVector<Vector3> points;
	LocalVector<int> unknown; // Three to a face of p_faces.
	for (const int face : p_faces) {
		for (int j = 0; j < 3; j++) {
			const int top = root(face * 3 + j);
			if (!number.has(top)) {
				number[top] = points.size();
				points.push_back(get_position(face * 3 + j));
			}
			unknown.push_back(number[top]);
		}
	}
	const int count = points.size();

	// An opening: an edge used by only one face.
	HashMap<Vector2i, int> uses;
	for (uint32_t i = 0; i < unknown.size(); i++) {
		const int a = unknown[i];
		const int b = unknown[i - i % 3 + (i + 1) % 3];
		uses[Vector2i(MIN(a, b), MAX(a, b))]++;
	}
	LocalVector<int> rim;
	for (const KeyValue<Vector2i, int> &E : uses) {
		if (E.value == 1) {
			rim.push_back(E.key.x);
			rim.push_back(E.key.y);
		}
	}
	if (rim.is_empty() || count < 3) {
		return false;
	}
	// Pin two points of the rim that are far apart.
	auto farthest = [&](int p_from) {
		int best = rim[0];
		for (const int other : rim) {
			if (points[other].distance_squared_to(points[p_from]) > points[best].distance_squared_to(points[p_from])) {
				best = other;
			}
		}
		return best;
	};
	const int pin_a = farthest(rim[0]);
	const int pin_b = farthest(pin_a);
	const double apart = points[pin_a].distance_to(points[pin_b]);
	if (apart <= 0.0) {
		return false;
	}

	struct Row {
		int at[3];
		double real[3];
		double imaginary[3];
	};
	LocalVector<Row> rows;
	for (uint32_t f = 0; f < p_faces.size(); f++) {
		const Vector3 a = get_position(p_faces[f] * 3);
		const Vector3 b = get_position(p_faces[f] * 3 + 1);
		const Vector3 c = get_position(p_faces[f] * 3 + 2);
		const Vector3 normal = (c - a).cross(b - a); // Outward.
		const double area = normal.length();
		if (area <= 1e-12) {
			continue;
		}
		const Vector3 x = (b - a).normalized();
		const Vector3 y = normal.normalized().cross(x);
		const double bx = (b - a).dot(x);
		const double cx = (c - a).dot(x);
		const double cy = (c - a).dot(y);
		const double scale = 1.0 / Math::sqrt(area);
		Row row;
		for (int j = 0; j < 3; j++) {
			row.at[j] = unknown[f * 3 + j];
		}
		row.real[0] = (cx - bx) * scale;
		row.imaginary[0] = cy * scale;
		row.real[1] = -cx * scale;
		row.imaginary[1] = -cy * scale;
		row.real[2] = bx * scale;
		row.imaginary[2] = 0.0;
		rows.push_back(row);
	}

	LocalVector<double> x;
	x.resize(count * 2);
	for (double &value : x) {
		value = 0.0;
	}
	x[pin_b * 2] = apart;
	auto apply = [&](const LocalVector<double> &p_in, LocalVector<double> &r_out) {
		r_out.resize(rows.size() * 2);
		for (uint32_t i = 0; i < rows.size(); i++) {
			double re = 0.0;
			double im = 0.0;
			for (int j = 0; j < 3; j++) {
				const double u = p_in[rows[i].at[j] * 2];
				const double v = p_in[rows[i].at[j] * 2 + 1];
				re += rows[i].real[j] * u - rows[i].imaginary[j] * v;
				im += rows[i].imaginary[j] * u + rows[i].real[j] * v;
			}
			r_out[i * 2] = re;
			r_out[i * 2 + 1] = im;
		}
	};
	auto transpose = [&](const LocalVector<double> &p_in, LocalVector<double> &r_out) {
		r_out.resize(count * 2);
		for (double &value : r_out) {
			value = 0.0;
		}
		for (uint32_t i = 0; i < rows.size(); i++) {
			for (int j = 0; j < 3; j++) {
				r_out[rows[i].at[j] * 2] += rows[i].real[j] * p_in[i * 2] + rows[i].imaginary[j] * p_in[i * 2 + 1];
				r_out[rows[i].at[j] * 2 + 1] += -rows[i].imaginary[j] * p_in[i * 2] + rows[i].real[j] * p_in[i * 2 + 1];
			}
		}
		for (const int pin : { pin_a, pin_b }) {
			r_out[pin * 2] = r_out[pin * 2 + 1] = 0.0;
		}
	};
	LocalVector<double> weight;
	weight.resize(count * 2);
	for (double &value : weight) {
		value = 0.0;
	}
	for (const Row &row : rows) {
		for (int j = 0; j < 3; j++) {
			const double square = row.real[j] * row.real[j] + row.imaginary[j] * row.imaginary[j];
			weight[row.at[j] * 2] += square;
			weight[row.at[j] * 2 + 1] += square;
		}
	}
	LocalVector<double> residual, gradient, direction, step, moved;
	apply(x, moved);
	residual.resize(moved.size());
	for (uint32_t i = 0; i < moved.size(); i++) {
		residual[i] = -moved[i];
	}
	transpose(residual, gradient);
	direction.resize(count * 2);
	double strength = 0.0;
	for (int i = 0; i < count * 2; i++) {
		direction[i] = weight[i] > 0.0 ? gradient[i] / weight[i] : 0.0;
		strength += gradient[i] * direction[i];
	}
	const double enough = strength * 1e-14;
	const int limit = CLAMP(count * 8, 100, 20000);
	for (int iteration = 0; iteration < limit && strength > enough; iteration++) {
		apply(direction, step);
		double length = 0.0;
		for (const double value : step) {
			length += value * value;
		}
		if (length <= 0.0) {
			break;
		}
		const double alpha = strength / length;
		for (int i = 0; i < count * 2; i++) {
			x[i] += alpha * direction[i];
		}
		for (uint32_t i = 0; i < residual.size(); i++) {
			residual[i] -= alpha * step[i];
		}
		transpose(residual, gradient);
		double next = 0.0;
		for (int i = 0; i < count * 2; i++) {
			next += weight[i] > 0.0 ? gradient[i] * gradient[i] / weight[i] : 0.0;
		}
		for (int i = 0; i < count * 2; i++) {
			direction[i] = (weight[i] > 0.0 ? gradient[i] / weight[i] : 0.0) + direction[i] * (next / strength);
		}
		strength = next;
	}

	for (uint32_t f = 0; f < p_faces.size(); f++) {
		for (int j = 0; j < 3; j++) {
			const int at = unknown[f * 3 + j];
			// Down is positive in a picture.
			uv[p_faces[f] * 3 + j] = Vector2(x[at * 2], -x[at * 2 + 1]);
		}
	}
	return true;
}

// Sizes a piece so that its area in the picture is its area on the mesh, which
// gives every piece the same share of pixels. Returns the area.
float MeshUVs::_scale_to_surface(const LocalVector<int> &p_faces) {
	float on_mesh = 0.0f;
	float in_picture = 0.0f;
	for (const int face : p_faces) {
		on_mesh += _normal(face).length();
		in_picture += Math::abs((uv[face * 3 + 1] - uv[face * 3]).cross(uv[face * 3 + 2] - uv[face * 3]));
	}
	if (in_picture > 0.0f && on_mesh > 0.0f) {
		const float scale = Math::sqrt(on_mesh / in_picture);
		for (const int face : p_faces) {
			for (int j = 0; j < 3; j++) {
				uv[face * 3 + j] *= scale;
			}
		}
	}
	return on_mesh * 0.5f;
}

// Turns each piece to its tightest box and sets them in rows, as large as will
// fit the square.
void MeshUVs::_pack(const LocalVector<LocalVector<int>> &p_charts, float p_margin) {
	struct Box {
		Vector2 size;
		int chart = 0;
		bool operator<(const Box &p_other) const { return size.y > p_other.size.y; }
	};
	LocalVector<Box> boxes;
	float widest = 0.0f;
	float total = 0.0f;
	for (uint32_t c = 0; c < p_charts.size(); c++) {
		float best_area = Math::INF;
		float best_angle = 0.0f;
		for (int degrees = 0; degrees < 90; degrees += 5) {
			const Transform2D turn(Math::deg_to_rad((float)degrees), Vector2());
			Rect2 bounds(turn.xform(uv[p_charts[c][0] * 3]), Vector2());
			for (const int face : p_charts[c]) {
				for (int j = 0; j < 3; j++) {
					bounds.expand_to(turn.xform(uv[face * 3 + j]));
				}
			}
			if (bounds.get_area() < best_area * 0.999f) {
				best_area = bounds.get_area();
				best_angle = Math::deg_to_rad((float)degrees);
			}
		}
		Transform2D turn(best_angle, Vector2());
		Rect2 bounds(turn.xform(uv[p_charts[c][0] * 3]), Vector2());
		for (const int face : p_charts[c]) {
			for (int j = 0; j < 3; j++) {
				bounds.expand_to(turn.xform(uv[face * 3 + j]));
			}
		}
		if (bounds.size.y > bounds.size.x) {
			turn = Transform2D(Math::PI / 2.0f, Vector2()) * turn;
			bounds = Rect2(-bounds.position.y - bounds.size.y, bounds.position.x, bounds.size.y, bounds.size.x);
		}
		for (const int face : p_charts[c]) {
			for (int j = 0; j < 3; j++) {
				uv[face * 3 + j] = turn.xform(uv[face * 3 + j]) - bounds.position;
			}
		}
		boxes.push_back({ bounds.size, (int)c });
		widest = MAX(widest, bounds.size.x);
		total += bounds.get_area();
	}
	boxes.sort();
	const float margin = CLAMP(p_margin, 0.0f, 0.1f);

	LocalVector<Vector2> at;
	at.resize(boxes.size());
	auto fits = [&](float p_scale) {
		Vector2 pen(margin, margin);
		float row = 0.0f;
		for (uint32_t i = 0; i < boxes.size(); i++) {
			const Vector2 size = boxes[i].size * p_scale;
			if (pen.x + size.x > 1.0f - margin && pen.x > margin) {
				pen = Vector2(margin, pen.y + row + margin);
				row = 0.0f;
			}
			at[i] = pen;
			pen.x += size.x + margin;
			row = MAX(row, size.y);
			if (at[i].x + size.x > 1.0f - margin + 0.00001f || pen.y + size.y > 1.0f - margin + 0.00001f) {
				return false;
			}
		}
		return true;
	};
	float low = 0.0f;
	float high = widest > 0.0f ? 1.0f / widest : 1.0f;
	if (total > 0.0f) {
		high = MIN(high, 1.0f / Math::sqrt(total));
	}
	for (int i = 0; i < 40; i++) {
		const float middle = (low + high) * 0.5f;
		(fits(middle) ? low : high) = middle;
	}
	fits(low);
	for (uint32_t i = 0; i < boxes.size(); i++) {
		for (const int face : p_charts[boxes[i].chart]) {
			for (int j = 0; j < 3; j++) {
				uv[face * 3 + j] = uv[face * 3 + j] * low + at[i];
			}
		}
	}
}

void MeshUVs::_fit(const LocalVector<int> &p_faces, const Rect2 &p_into) {
	Rect2 bounds(uv[p_faces[0] * 3], Vector2());
	for (const int face : p_faces) {
		for (int j = 0; j < 3; j++) {
			bounds.expand_to(uv[face * 3 + j]);
		}
	}
	const float longest = MAX(bounds.size.x, bounds.size.y);
	if (longest <= 0.0f) {
		return;
	}
	const float scale = MIN(p_into.size.x, p_into.size.y) / longest;
	const Vector2 offset = p_into.get_center() - bounds.get_center() * scale;
	for (const int face : p_faces) {
		for (int j = 0; j < 3; j++) {
			uv[face * 3 + j] = uv[face * 3 + j] * scale + offset;
		}
	}
}

void MeshUVs::smart_unwrap(float p_angle_limit, float p_margin) {
	LocalVector<int> faces;
	_target_faces(faces);
	LocalVector<LocalVector<int>> charts;
	_charts_by_angle(faces, p_angle_limit, charts);
	for (const LocalVector<int> &chart : charts) {
		Vector3 normal;
		for (const int face : chart) {
			normal += _normal(face);
		}
		_flatten(chart, normal);
		_scale_to_surface(chart);
	}
	_pack(charts, p_margin);
}

int MeshUVs::unwrap(float p_margin) {
	LocalVector<int> faces;
	_target_faces(faces);
	// The pieces are what the seams leave joined.
	HashMap<Vector2i, LocalVector<int>> sides;
	HashMap<int, bool> seen;
	for (const int face : faces) {
		seen[face] = false;
		for (int j = 0; j < 3; j++) {
			sides[_edge(face * 3 + j, face * 3 + (j + 1) % 3)].push_back(face);
		}
	}
	LocalVector<LocalVector<int>> charts;
	int cut_by_angle = 0;
	LocalVector<int> open_faces;
	for (const int first : faces) {
		if (seen[first]) {
			continue;
		}
		seen[first] = true;
		open_faces.push_back(first);
		LocalVector<int> piece;
		while (!open_faces.is_empty()) {
			const int face = open_faces[open_faces.size() - 1];
			open_faces.resize(open_faces.size() - 1);
			piece.push_back(face);
			for (int j = 0; j < 3; j++) {
				const Vector2i edge = _edge(face * 3 + j, face * 3 + (j + 1) % 3);
				if (seams.has(edge)) {
					continue;
				}
				for (const int other : sides[edge]) {
					if (!seen[other]) {
						seen[other] = true;
						open_faces.push_back(other);
					}
				}
			}
		}
		if (_conformal(piece)) {
			_scale_to_surface(piece);
			charts.push_back(piece);
		} else {
			cut_by_angle++;
			LocalVector<LocalVector<int>> parts;
			_charts_by_angle(piece, 1.15f, parts);
			for (const LocalVector<int> &part : parts) {
				Vector3 normal;
				for (const int face : part) {
					normal += _normal(face);
				}
				_flatten(part, normal);
				_scale_to_surface(part);
				charts.push_back(part);
			}
		}
	}
	_pack(charts, p_margin);
	return cut_by_angle;
}

void MeshUVs::project(Projection p_projection, const Transform3D &p_view) {
	LocalVector<int> faces;
	_target_faces(faces);
	AABB bounds(get_position(faces[0] * 3), Vector3());
	for (const int face : faces) {
		for (int j = 0; j < 3; j++) {
			bounds.expand_to(get_position(face * 3 + j));
		}
	}
	const Vector3 middle = bounds.get_center();
	const float extent = MAX(bounds.get_longest_axis_size(), 0.0001f);

	if (p_projection == PROJECT_BOX) {
		// Six sides in a 3 by 2 grid, each seen from outside.
		static const Vector3 sides[6] = { Vector3(1, 0, 0), Vector3(-1, 0, 0), Vector3(0, 1, 0), Vector3(0, -1, 0), Vector3(0, 0, 1), Vector3(0, 0, -1) };
		LocalVector<int> by_side[6];
		for (const int face : faces) {
			const Vector3 normal = _normal(face);
			int best = 0;
			for (int i = 1; i < 6; i++) {
				if (normal.dot(sides[i]) > normal.dot(sides[best])) {
					best = i;
				}
			}
			by_side[best].push_back(face);
		}
		for (int i = 0; i < 6; i++) {
			if (by_side[i].is_empty()) {
				continue;
			}
			_flatten(by_side[i], sides[i]);
			const Vector3 up = Math::abs(sides[i].y) > 0.99f ? Vector3(0, 0, -SIGN(sides[i].y)) : Vector3(0, 1, 0);
			const Vector3 right = up.cross(sides[i]);
			const Vector2 centre(middle.dot(right), -middle.dot(sides[i].cross(right)));
			const Vector2 cell((i % 3) / 3.0f + 1.0f / 6.0f, (i / 3) / 2.0f + 0.25f);
			for (const int face : by_side[i]) {
				for (int j = 0; j < 3; j++) {
					uv[face * 3 + j] = (uv[face * 3 + j] - centre) / extent * 0.32f + cell;
				}
			}
		}
		return;
	}

	if (p_projection == PROJECT_CYLINDER || p_projection == PROJECT_SPHERE) {
		for (const int face : faces) {
			float first = 0.0f;
			for (int j = 0; j < 3; j++) {
				const Vector3 offset = get_position(face * 3 + j) - middle;
				float u = Math::atan2(offset.x, offset.z) / Math::TAU + 0.5f;
				// A face across the back runs on past the edge, not all the way round.
				if (j == 0) {
					first = u;
				} else if (u - first > 0.5f) {
					u -= 1.0f;
				} else if (first - u > 0.5f) {
					u += 1.0f;
				}
				float v;
				if (p_projection == PROJECT_CYLINDER) {
					v = 0.5f - offset.y / MAX(bounds.size.y, 0.0001f);
				} else {
					v = Math::acos(CLAMP(offset.normalized().y, -1.0f, 1.0f)) / Math::PI;
				}
				uv[face * 3 + j] = Vector2(u, v);
			}
		}
		return;
	}

	Vector3 right(1, 0, 0);
	Vector3 top(0, 1, 0);
	if (p_projection == PROJECT_X) {
		right = Vector3(0, 0, -1);
	} else if (p_projection == PROJECT_Y) {
		top = Vector3(0, 0, -1);
	} else if (p_projection == PROJECT_VIEW) {
		right = p_view.basis.get_column(0).normalized();
		top = p_view.basis.get_column(1).normalized();
	}
	for (const int face : faces) {
		for (int j = 0; j < 3; j++) {
			const Vector3 point = get_position(face * 3 + j) - middle;
			uv[face * 3 + j] = Vector2(point.dot(right), -point.dot(top));
		}
	}
	_fit(faces, Rect2(0.01, 0.01, 0.98, 0.98));
}

void MeshUVs::pack_islands(float p_margin) {
	LocalVector<int> island;
	int count = 0;
	_islands(island, count);
	LocalVector<LocalVector<int>> charts;
	charts.resize(count);
	for (int face = 0; face < _faces(); face++) {
		charts[island[face]].push_back(face);
	}
	_pack(charts, p_margin);
}

void MeshUVs::set_seam(int p_corner_a, int p_corner_b, bool p_on) {
	ERR_FAIL_INDEX(p_corner_a, (int)corner_vertex.size());
	ERR_FAIL_INDEX(p_corner_b, (int)corner_vertex.size());
	if (p_on) {
		seams.insert(_edge(p_corner_a, p_corner_b));
	} else {
		seams.erase(_edge(p_corner_a, p_corner_b));
	}
}

bool MeshUVs::is_seam(int p_corner_a, int p_corner_b) const {
	ERR_FAIL_INDEX_V(p_corner_a, (int)corner_vertex.size(), false);
	ERR_FAIL_INDEX_V(p_corner_b, (int)corner_vertex.size(), false);
	return seams.has(_edge(p_corner_a, p_corner_b));
}

void MeshUVs::clear_seams() {
	seams.clear();
}

void MeshUVs::seams_from_islands() {
	HashMap<Vector2i, Vector2i> first_seen; // Edge to the keys of its two ends.
	for (uint32_t i = 0; i < uv.size(); i++) {
		const int next = i - i % 3 + (i + 1) % 3;
		const Vector2i edge = _edge(i, next);
		const bool turned = place[corner_vertex[i]] > place[corner_vertex[next]];
		const Vector2i a = _uv_key(turned ? next : i);
		const Vector2i b = _uv_key(turned ? i : next);
		const Vector2i both(HashMapHasherDefault::hash(a), HashMapHasherDefault::hash(b));
		if (!first_seen.has(edge)) {
			first_seen[edge] = both;
		} else if (first_seen[edge] != both) {
			seams.insert(edge);
		}
	}
}

// Appends the values a vertex has in one of a surface's arrays.
template <typename T>
static Variant _pick_vertices(const Variant &p_from, const LocalVector<int> &p_order, int p_count) {
	const Vector<T> from = p_from;
	const int stride = from.size() / p_count;
	Vector<T> to;
	to.resize(p_order.size() * stride);
	T *out = to.ptrw();
	for (uint32_t i = 0; i < p_order.size(); i++) {
		for (int j = 0; j < stride; j++) {
			out[i * stride + j] = from[p_order[i] * stride + j];
		}
	}
	return to;
}

static Array _reorder(const Array &p_arrays, const LocalVector<int> &p_order, int p_count) {
	Array result;
	result.resize(p_arrays.size());
	for (int i = 0; i < p_arrays.size(); i++) {
		if (i == Mesh::ARRAY_INDEX) {
			continue;
		}
		switch (p_arrays[i].get_type()) {
			case Variant::PACKED_VECTOR3_ARRAY:
				result[i] = _pick_vertices<Vector3>(p_arrays[i], p_order, p_count);
				break;
			case Variant::PACKED_VECTOR2_ARRAY:
				result[i] = _pick_vertices<Vector2>(p_arrays[i], p_order, p_count);
				break;
			case Variant::PACKED_COLOR_ARRAY:
				result[i] = _pick_vertices<Color>(p_arrays[i], p_order, p_count);
				break;
			case Variant::PACKED_INT32_ARRAY:
				result[i] = _pick_vertices<int32_t>(p_arrays[i], p_order, p_count);
				break;
			case Variant::PACKED_FLOAT32_ARRAY:
				result[i] = _pick_vertices<float>(p_arrays[i], p_order, p_count);
				break;
			case Variant::PACKED_BYTE_ARRAY:
				result[i] = _pick_vertices<uint8_t>(p_arrays[i], p_order, p_count);
				break;
			default:
				break;
		}
	}
	return result;
}

// Normal maps are read along the UVs, so the tangents have to follow them.
static void _remake_tangents(Array &r_arrays) {
	const PackedVector3Array vertices = r_arrays[Mesh::ARRAY_VERTEX];
	const PackedVector3Array normals = r_arrays[Mesh::ARRAY_NORMAL];
	const PackedVector2Array coordinates = r_arrays[Mesh::ARRAY_TEX_UV];
	const PackedInt32Array indices = r_arrays[Mesh::ARRAY_INDEX];
	if (normals.size() != vertices.size() || coordinates.size() != vertices.size()) {
		return;
	}
	LocalVector<Vector3> along_u, along_v;
	along_u.resize(vertices.size());
	along_v.resize(vertices.size());
	for (int i = 0; i < vertices.size(); i++) {
		along_u[i] = along_v[i] = Vector3();
	}
	for (int i = 0; i + 2 < indices.size(); i += 3) {
		const int a = indices[i], b = indices[i + 1], c = indices[i + 2];
		const Vector3 e1 = vertices[b] - vertices[a];
		const Vector3 e2 = vertices[c] - vertices[a];
		const Vector2 d1 = coordinates[b] - coordinates[a];
		const Vector2 d2 = coordinates[c] - coordinates[a];
		const float determinant = d1.cross(d2);
		if (Math::abs(determinant) < 1e-12f) {
			continue;
		}
		const Vector3 u = (e1 * d2.y - e2 * d1.y) / determinant;
		const Vector3 v = (e2 * d1.x - e1 * d2.x) / determinant;
		for (const int corner : { a, b, c }) {
			along_u[corner] += u.normalized();
			along_v[corner] += v.normalized();
		}
	}
	PackedFloat32Array tangents;
	tangents.resize(vertices.size() * 4);
	float *out = tangents.ptrw();
	for (int i = 0; i < vertices.size(); i++) {
		const Vector3 normal = normals[i];
		Vector3 tangent = (along_u[i] - normal * normal.dot(along_u[i])).normalized();
		if (tangent.is_zero_approx()) {
			tangent = normal.get_any_perpendicular();
		}
		out[i * 4 + 0] = tangent.x;
		out[i * 4 + 1] = tangent.y;
		out[i * 4 + 2] = tangent.z;
		out[i * 4 + 3] = normal.cross(tangent).dot(along_v[i]) > 0.0f ? -1.0f : 1.0f;
	}
	r_arrays[Mesh::ARRAY_TANGENT] = tangents;
}

Ref<ArrayMesh> MeshUVs::build_mesh() {
	const Array old = source->surface_get_arrays(surface);
	const int count = PackedVector3Array(old[Mesh::ARRAY_VERTEX]).size();
	const int slot = channel == 0 ? Mesh::ARRAY_TEX_UV : Mesh::ARRAY_TEX_UV2;

	// Each vertex once for every different place its corners now have in the
	// picture, kept in the old order so that an uncut surface is numbered as
	// before.
	LocalVector<LocalVector<int>> corners_of;
	corners_of.resize(count);
	for (uint32_t i = 0; i < corner_vertex.size(); i++) {
		corners_of[corner_vertex[i]].push_back(i);
	}
	const PackedVector2Array old_uv = old[slot];
	LocalVector<int> order;
	LocalVector<Vector2> placed;
	PackedInt32Array indices;
	indices.resize(corner_vertex.size());
	for (int vertex = 0; vertex < count; vertex++) {
		const uint32_t first = order.size();
		for (const int corner : corners_of[vertex]) {
			int found = -1;
			for (uint32_t i = first; i < order.size(); i++) {
				if (placed[i].is_equal_approx(uv[corner])) {
					found = i;
					break;
				}
			}
			if (found < 0) {
				found = order.size();
				order.push_back(vertex);
				placed.push_back(uv[corner]);
			}
			indices.write[corner] = found;
		}
		if (corners_of[vertex].is_empty()) {
			order.push_back(vertex);
			placed.push_back(old_uv.size() == count ? old_uv[vertex] : Vector2());
		}
	}
	bool same_vertices = (int)order.size() == count;

	Array arrays = _reorder(old, order, count);
	PackedVector2Array coordinates;
	coordinates.resize(placed.size());
	for (uint32_t i = 0; i < placed.size(); i++) {
		coordinates.write[i] = placed[i];
	}
	arrays[slot] = coordinates;
	arrays[Mesh::ARRAY_INDEX] = indices;
	if (channel == 0 && arrays[Mesh::ARRAY_TANGENT].get_type() != Variant::NIL) {
		_remake_tangents(arrays);
	}

	const ArrayMesh *from = Object::cast_to<ArrayMesh>(source.ptr());
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	if (from) {
		for (int i = 0; i < from->get_blend_shape_count(); i++) {
			mesh->add_blend_shape(from->get_blend_shape_name(i));
		}
		mesh->set_blend_shape_mode(from->get_blend_shape_mode());
		mesh->set_custom_aabb(from->get_custom_aabb());
		mesh->set_lightmap_size_hint(from->get_lightmap_size_hint());
	}
	List<StringName> meta;
	source->get_meta_list(&meta);
	for (const StringName &key : meta) {
		mesh->set_meta(key, source->get_meta(key));
	}
	for (int s = 0; s < source->get_surface_count(); s++) {
		Array surface_arrays = s == surface ? arrays : source->surface_get_arrays(s);
		TypedArray<Array> shapes;
		Dictionary lods;
		uint64_t format = 0;
		Mesh::PrimitiveType primitive = Mesh::PRIMITIVE_TRIANGLES;
		String name;
		if (from) {
			shapes = from->surface_get_blend_shape_arrays(s);
			lods = from->surface_get_lods(s);
			format = from->surface_get_format(s);
			primitive = from->surface_get_primitive_type(s);
			name = from->surface_get_name(s);
		}
		if (s == surface) {
			TypedArray<Array> moved;
			for (int i = 0; i < shapes.size(); i++) {
				moved.push_back(_reorder(shapes[i], order, count));
			}
			shapes = moved;
			// Reduced levels of detail name vertices by number.
			if (!same_vertices) {
				lods = Dictionary();
			}
		}
		mesh->add_surface_from_arrays(primitive, surface_arrays, shapes, lods, format);
		ERR_FAIL_COND_V(mesh->get_surface_count() != s + 1, Ref<ArrayMesh>());
		mesh->surface_set_material(s, source->surface_get_material(s));
		mesh->surface_set_name(s, name);
	}

	// Keep the seams, and carry on from the mesh just made.
	Dictionary all = Dictionary(mesh->get_meta(SEAMS_META, Dictionary())).duplicate();
	HashMap<int, Vector3> at;
	for (uint32_t i = 0; i < corner_vertex.size(); i++) {
		at[place[corner_vertex[i]]] = positions[corner_vertex[i]];
	}
	PackedVector3Array ends;
	for (const Vector2i &seam : seams) {
		if (at.has(seam.x) && at.has(seam.y)) {
			ends.push_back(at[seam.x]);
			ends.push_back(at[seam.y]);
		}
	}
	all[surface] = ends;
	mesh->set_meta(SEAMS_META, all);

	LocalVector<bool> kept;
	kept = selected;
	open(mesh, surface, channel);
	if (kept.size() == selected.size()) {
		selected = kept;
	}
	return mesh;
}

Ref<Image> MeshUVs::draw_layout(int p_size) const {
	ERR_FAIL_COND_V(p_size < 1 || p_size > 8192, Ref<Image>());
	Ref<Image> image = Image::create_empty(p_size, p_size, false, Image::FORMAT_RGBA8);
	for (uint32_t i = 0; i < uv.size(); i++) {
		const Vector2 a = uv[i] * (p_size - 1);
		const Vector2 b = uv[i - i % 3 + (i + 1) % 3] * (p_size - 1);
		const int steps = MAX(1, (int)Math::ceil(MAX(Math::abs(b.x - a.x), Math::abs(b.y - a.y))));
		if (steps > p_size * 4) {
			continue; // Far outside the picture.
		}
		for (int step = 0; step <= steps; step++) {
			const Point2i at = Point2i(a.lerp(b, (float)step / steps).round());
			if (at.x >= 0 && at.y >= 0 && at.x < p_size && at.y < p_size) {
				image->set_pixelv(at, Color(0, 0, 0, 1));
			}
		}
	}
	return image;
}
