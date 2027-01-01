#include "weight_painter.h"

#include "core/math/geometry_3d.h"
#include "core/object/class_db.h"
#include "core/templates/hash_map.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"

// Influences lighter than this are dropped.
static constexpr float LIGHTEST = 0.001f;

// Blue for none, through green and yellow, to red for all.
static Color _ramp(float p_weight) {
	static const Color stops[] = { Color(0.05, 0.08, 0.35), Color(0.0, 0.65, 0.95), Color(0.15, 0.8, 0.25), Color(1.0, 0.85, 0.0), Color(0.9, 0.1, 0.05) };
	const float at = CLAMP(p_weight, 0.0f, 1.0f) * 4.0f;
	const int i = MIN(int(at), 3);
	return stops[i].lerp(stops[i + 1], at - i);
}

void WeightPainter::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "mesh_instance", "skeleton"), &WeightPainter::setup);
	ClassDB::bind_method(D_METHOD("is_bound"), &WeightPainter::is_bound);
	ClassDB::bind_method(D_METHOD("get_surface_count"), &WeightPainter::get_surface_count);
	ClassDB::bind_method(D_METHOD("get_vertex_count", "surface"), &WeightPainter::get_vertex_count);
	ClassDB::bind_method(D_METHOD("get_vertex", "surface", "vertex"), &WeightPainter::get_vertex);
	ClassDB::bind_method(D_METHOD("get_bone_weight", "surface", "vertex", "bone"), &WeightPainter::get_bone_weight);
	ClassDB::bind_method(D_METHOD("get_strongest_bone", "point"), &WeightPainter::get_strongest_bone);
	ClassDB::bind_method(D_METHOD("get_default_bones"), &WeightPainter::get_default_bones);
	ClassDB::bind_method(D_METHOD("auto_weights", "bones"), &WeightPainter::auto_weights, DEFVAL(PackedInt32Array()));
	ClassDB::bind_method(D_METHOD("dab", "point", "radius", "strength", "mode", "bone", "target", "mirror"), &WeightPainter::dab, DEFVAL(1.0), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("update_pose"), &WeightPainter::update_pose);
	ClassDB::bind_method(D_METHOD("pick", "origin", "direction"), &WeightPainter::pick);
	ClassDB::bind_method(D_METHOD("get_size"), &WeightPainter::get_size);
	ClassDB::bind_method(D_METHOD("build_mesh"), &WeightPainter::build_mesh);
	ClassDB::bind_method(D_METHOD("get_skin"), &WeightPainter::get_skin);
	ClassDB::bind_method(D_METHOD("get_bound_transform"), &WeightPainter::get_bound_transform);

	BIND_ENUM_CONSTANT(MODE_ADD);
	BIND_ENUM_CONSTANT(MODE_SUBTRACT);
	BIND_ENUM_CONSTANT(MODE_REPLACE);
	BIND_ENUM_CONSTANT(MODE_SMOOTH);
}

Skeleton3D *WeightPainter::_skeleton() const {
	return ObjectDB::get_instance<Skeleton3D>(skeleton_id);
}

int WeightPainter::_bind_bone(int p_bind) const {
	const Skeleton3D *skeleton = _skeleton();
	if (!skeleton || skin.is_null() || p_bind < 0 || p_bind >= skin->get_bind_count()) {
		return -1;
	}
	const StringName name = skin->get_bind_name(p_bind);
	const int bone = name == StringName() ? skin->get_bind_bone(p_bind) : skeleton->find_bone(name);
	return bone < skeleton->get_bone_count() ? bone : -1;
}

int WeightPainter::_find_bind(int p_bone) const {
	if (skin.is_null()) {
		return -1;
	}
	for (int i = 0; i < skin->get_bind_count(); i++) {
		if (_bind_bone(i) == p_bone) {
			return i;
		}
	}
	return -1;
}

// A skin often lists only the bones its mesh used; another is added when painted.
int WeightPainter::_bind_for_bone(int p_bone) {
	const Skeleton3D *skeleton = _skeleton();
	if (!skeleton || p_bone < 0 || p_bone >= skeleton->get_bone_count()) {
		return -1;
	}
	int bind = _find_bind(p_bone);
	if (bind < 0) {
		bind = skin->get_bind_count();
		skin->add_named_bind(skeleton->get_bone_name(p_bone), skeleton->get_bone_global_rest(p_bone).affine_inverse() * to_skeleton);
	}
	return bind;
}

static void _transform_points(Array &r_arrays, const Transform3D &p_by, bool p_offsets) {
	const Basis normals = p_by.basis.inverse().transposed();
	if (r_arrays[Mesh::ARRAY_VERTEX].get_type() == Variant::PACKED_VECTOR3_ARRAY) {
		PackedVector3Array points = r_arrays[Mesh::ARRAY_VERTEX];
		Vector3 *data = points.ptrw();
		for (int i = 0; i < points.size(); i++) {
			data[i] = p_offsets ? p_by.basis.xform(data[i]) : p_by.xform(data[i]);
		}
		r_arrays[Mesh::ARRAY_VERTEX] = points;
	}
	if (r_arrays[Mesh::ARRAY_NORMAL].get_type() == Variant::PACKED_VECTOR3_ARRAY) {
		PackedVector3Array directions = r_arrays[Mesh::ARRAY_NORMAL];
		Vector3 *data = directions.ptrw();
		for (int i = 0; i < directions.size(); i++) {
			data[i] = normals.xform(data[i]);
			if (!p_offsets) {
				data[i].normalize();
			}
		}
		r_arrays[Mesh::ARRAY_NORMAL] = directions;
	}
	if (r_arrays[Mesh::ARRAY_TANGENT].get_type() == Variant::PACKED_FLOAT32_ARRAY) {
		PackedFloat32Array tangents = r_arrays[Mesh::ARRAY_TANGENT];
		float *data = tangents.ptrw();
		for (int i = 0; i + 3 < tangents.size(); i += 4) {
			Vector3 tangent = p_by.basis.xform(Vector3(data[i], data[i + 1], data[i + 2]));
			if (!p_offsets) {
				tangent.normalize();
				data[i + 3] *= p_by.basis.determinant() < 0 ? -1.0f : 1.0f;
			}
			data[i] = tangent.x;
			data[i + 1] = tangent.y;
			data[i + 2] = tangent.z;
		}
		r_arrays[Mesh::ARRAY_TANGENT] = tangents;
	}
}

// A mirroring move turns every triangle inside out unless it is wound again.
static void _rewind(PackedInt32Array &r_indices) {
	int *data = r_indices.ptrw();
	for (int i = 0; i + 2 < r_indices.size(); i += 3) {
		SWAP(data[i + 1], data[i + 2]);
	}
}

void WeightPainter::_move_vertices(const Transform3D &p_by) {
	if (p_by.is_equal_approx(Transform3D())) {
		return;
	}
	const ArrayMesh *array_mesh = Object::cast_to<ArrayMesh>(source.ptr());
	const bool offsets = array_mesh && array_mesh->get_blend_shape_mode() == Mesh::BLEND_SHAPE_MODE_RELATIVE;
	AABB bounds;
	bool started = false;
	for (Surface &surface : surfaces) {
		_transform_points(surface.arrays, p_by, false);
		surface.vertices = surface.arrays[Mesh::ARRAY_VERTEX];
		TypedArray<Array> shapes;
		for (int i = 0; i < surface.blend_shapes.size(); i++) {
			Array shape = Array(surface.blend_shapes[i]).duplicate();
			_transform_points(shape, p_by, offsets);
			shapes.push_back(shape);
		}
		surface.blend_shapes = shapes;
		if (p_by.basis.determinant() < 0 && surface.primitive == Mesh::PRIMITIVE_TRIANGLES) {
			if (surface.indices.is_empty()) {
				surface.indices.resize(surface.vertices.size());
				for (int i = 0; i < surface.indices.size(); i++) {
					surface.indices.write[i] = i;
				}
			}
			_rewind(surface.indices);
			surface.arrays[Mesh::ARRAY_INDEX] = surface.indices;
			Dictionary lods;
			for (const KeyValue<Variant, Variant> &E : surface.lods) {
				PackedInt32Array indices = E.value;
				_rewind(indices);
				lods[E.key] = indices;
			}
			surface.lods = lods;
		}
		for (const Vector3 &vertex : surface.vertices) {
			if (started) {
				bounds.expand_to(vertex);
			} else {
				bounds = AABB(vertex, Vector3());
				started = true;
			}
		}
	}
	size = MAX(bounds.size.length(), 0.001f);
	if (custom_aabb != AABB()) {
		custom_aabb = p_by.xform(custom_aabb);
	}
}

Error WeightPainter::setup(Node *p_mesh_instance, Node *p_skeleton) {
	MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(p_mesh_instance);
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(p_skeleton);
	ERR_FAIL_NULL_V(instance, ERR_INVALID_PARAMETER);
	ERR_FAIL_NULL_V(skeleton, ERR_INVALID_PARAMETER);
	const Ref<Mesh> mesh = instance->get_mesh();
	ERR_FAIL_COND_V_MSG(mesh.is_null() || mesh->get_surface_count() == 0, ERR_UNCONFIGURED, "The MeshInstance3D has no mesh.");
	ERR_FAIL_COND_V_MSG(skeleton->get_bone_count() == 0, ERR_UNCONFIGURED, "The skeleton has no bones.");

	mesh_instance_id = instance->get_instance_id();
	skeleton_id = skeleton->get_instance_id();
	source = mesh;
	surfaces.clear();
	neighbours.clear();
	representatives.clear();

	const ArrayMesh *array_mesh = Object::cast_to<ArrayMesh>(mesh.ptr());
	custom_aabb = array_mesh ? array_mesh->get_custom_aabb() : AABB();
	AABB bounds;
	bool has_bounds = false;
	bound = true;
	for (int i = 0; i < mesh->get_surface_count(); i++) {
		Surface surface;
		surface.arrays = mesh->surface_get_arrays(i);
		surface.material = mesh->surface_get_material(i);
		if (array_mesh) {
			surface.blend_shapes = array_mesh->surface_get_blend_shape_arrays(i);
			surface.lods = array_mesh->surface_get_lods(i);
			surface.format = array_mesh->surface_get_format(i);
			surface.primitive = array_mesh->surface_get_primitive_type(i);
			surface.name = array_mesh->surface_get_name(i);
		}
		surface.vertices = surface.arrays[Mesh::ARRAY_VERTEX];
		surface.indices = surface.arrays[Mesh::ARRAY_INDEX];
		const int count = surface.vertices.size();

		const PackedInt32Array binds = surface.arrays[Mesh::ARRAY_BONES];
		const PackedFloat32Array weights = surface.arrays[Mesh::ARRAY_WEIGHTS];
		const bool skinned = count > 0 && (binds.size() == count * 4 || binds.size() == count * 8) && weights.size() == binds.size();
		surface.per_vertex = skinned ? binds.size() / count : 4;
		surface.binds.resize(count * surface.per_vertex);
		surface.weights.resize(count * surface.per_vertex);
		for (uint32_t j = 0; j < surface.binds.size(); j++) {
			surface.binds[j] = skinned ? binds[j] : 0;
			surface.weights[j] = skinned ? weights[j] : 0.0f;
		}
		bound = bound && skinned;

		for (int j = 0; j < count; j++) {
			if (has_bounds) {
				bounds.expand_to(surface.vertices[j]);
			} else {
				bounds = AABB(surface.vertices[j], Vector3());
				has_bounds = true;
			}
		}
		surfaces.push_back(surface);
	}
	ERR_FAIL_COND_V_MSG(!has_bounds, ERR_UNCONFIGURED, "The mesh has no vertices.");
	size = MAX(bounds.size.length(), 0.001f);

	// Weld, and join the welded vertices along the triangles' edges.
	HashMap<Vector3i, int> at;
	const float grid = size * 0.00001f;
	for (uint32_t s = 0; s < surfaces.size(); s++) {
		Surface &surface = surfaces[s];
		surface.weld.resize(surface.vertices.size());
		for (int i = 0; i < surface.vertices.size(); i++) {
			const Vector3i key = Vector3i((surface.vertices[i] / grid).round());
			HashMap<Vector3i, int>::Iterator found = at.find(key);
			if (!found) {
				found = at.insert(key, representatives.size());
				representatives.push_back(Vector2i(s, i));
			}
			surface.weld[i] = found->value;
		}
	}
	neighbours.resize(representatives.size());
	for (const Surface &surface : surfaces) {
		if (surface.primitive != Mesh::PRIMITIVE_TRIANGLES) {
			continue;
		}
		const int corners = surface.indices.is_empty() ? surface.vertices.size() : surface.indices.size();
		for (int i = 0; i + 2 < corners; i += 3) {
			for (int j = 0; j < 3; j++) {
				const int a = surface.weld[surface.indices.is_empty() ? i + j : surface.indices[i + j]];
				const int b = surface.weld[surface.indices.is_empty() ? i + (j + 1) % 3 : surface.indices[i + (j + 1) % 3]];
				if (a != b && !neighbours[a].has(b)) {
					neighbours[a].push_back(b);
					neighbours[b].push_back(a);
				}
			}
		}
	}

	// A mesh bound before keeps its skin; one with weights and no skin is using
	// the skeleton's bones by number.
	const Transform3D relative = skeleton->get_global_transform().affine_inverse() * instance->get_global_transform();
	skin = Ref<Skin>();
	to_skeleton = Transform3D();
	bound_transform = instance->get_transform();
	if (bound && instance->get_skin().is_valid()) {
		skin = instance->get_skin()->duplicate();
		for (int i = 0; i < skin->get_bind_count(); i++) {
			const int bone = _bind_bone(i);
			if (bone >= 0) {
				to_skeleton = skeleton->get_bone_global_rest(bone) * skin->get_bind_pose(i);
				break;
			}
		}
	} else if (bound) {
		skin = skeleton->create_skin_from_rest_transforms();
	} else {
		skin.instantiate();
		// A skinned mesh follows bones from its own origin, so it has to sit
		// where the skeleton does, with its vertices moved to make up for it.
		_move_vertices(relative);
		const Node3D *parent = Object::cast_to<Node3D>(instance->get_parent());
		const Transform3D parent_transform = parent && !instance->is_set_as_top_level() ? parent->get_global_transform() : Transform3D();
		bound_transform = parent_transform.affine_inverse() * skeleton->get_global_transform();
	}
	update_pose();
	return OK;
}

int WeightPainter::get_vertex_count(int p_surface) const {
	ERR_FAIL_INDEX_V(p_surface, (int)surfaces.size(), 0);
	return surfaces[p_surface].vertices.size();
}

Vector3 WeightPainter::get_vertex(int p_surface, int p_vertex) const {
	ERR_FAIL_INDEX_V(p_surface, (int)surfaces.size(), Vector3());
	ERR_FAIL_INDEX_V(p_vertex, surfaces[p_surface].vertices.size(), Vector3());
	return surfaces[p_surface].vertices[p_vertex];
}

void WeightPainter::_read(const Surface &p_surface, int p_vertex, Influences &r_influences) const {
	r_influences.clear();
	for (int i = 0; i < p_surface.per_vertex; i++) {
		const int at = p_vertex * p_surface.per_vertex + i;
		if (p_surface.weights[at] <= 0.0f) {
			continue;
		}
		bool merged = false;
		for (Influence &influence : r_influences) {
			if (influence.bind == p_surface.binds[at]) {
				influence.weight += p_surface.weights[at];
				merged = true;
				break;
			}
		}
		if (!merged) {
			r_influences.push_back({ p_surface.binds[at], p_surface.weights[at] });
		}
	}
}

// Stores the heaviest influences, as many as the vertex has room for. p_keep is
// the bind being painted, which is not to be crowded out however light it is.
void WeightPainter::_write(Surface &p_surface, int p_vertex, Influences &p_influences, int p_keep) const {
	for (uint32_t i = 1; i < p_influences.size(); i++) {
		const Influence moving = p_influences[i];
		int j = i - 1;
		while (j >= 0 && p_influences[j].weight < moving.weight) {
			p_influences[j + 1] = p_influences[j];
			j--;
		}
		p_influences[j + 1] = moving;
	}
	const int room = p_surface.per_vertex;
	if ((int)p_influences.size() > room) {
		for (uint32_t i = room; i < p_influences.size(); i++) {
			if (p_influences[i].bind == p_keep) {
				p_influences[room - 1] = p_influences[i];
			}
		}
		p_influences.resize(room);
	}
	float total = 0.0f;
	for (const Influence &influence : p_influences) {
		total += influence.weight;
	}
	for (int i = 0; i < room; i++) {
		const bool used = i < (int)p_influences.size() && total > 0.0f;
		p_surface.binds[p_vertex * room + i] = used ? p_influences[i].bind : 0;
		p_surface.weights[p_vertex * room + i] = used ? p_influences[i].weight / total : 0.0f;
	}
}

// Sets one bone's share of a vertex; the others give way in proportion.
void WeightPainter::_set_weight(Influences &r_influences, int p_bind, float p_weight, int p_fallback_bind) const {
	float weight = CLAMP(p_weight, 0.0f, 1.0f);
	if (weight < LIGHTEST) {
		weight = 0.0f;
	}
	float others = 0.0f;
	for (const Influence &influence : r_influences) {
		if (influence.bind != p_bind) {
			others += influence.weight;
		}
	}
	Influences result;
	if (others > 0.0f) {
		for (const Influence &influence : r_influences) {
			const float share = influence.weight * (1.0f - weight) / others;
			if (influence.bind != p_bind && share >= LIGHTEST) {
				result.push_back({ influence.bind, share });
			}
		}
	} else if (weight < 1.0f) {
		// Nothing else holds this vertex: what is taken goes to the parent.
		if (p_fallback_bind >= 0 && p_fallback_bind != p_bind) {
			result.push_back({ p_fallback_bind, 1.0f - weight });
		} else {
			weight = 1.0f;
		}
	}
	if (weight > 0.0f) {
		result.push_back({ p_bind, weight });
	}
	r_influences = result;
}

float WeightPainter::get_bone_weight(int p_surface, int p_vertex, int p_bone) const {
	ERR_FAIL_INDEX_V(p_surface, (int)surfaces.size(), 0.0f);
	const Surface &surface = surfaces[p_surface];
	ERR_FAIL_INDEX_V(p_vertex, surface.vertices.size(), 0.0f);
	float weight = 0.0f;
	for (int i = 0; i < surface.per_vertex; i++) {
		const int at = p_vertex * surface.per_vertex + i;
		if (surface.weights[at] > 0.0f && _bind_bone(surface.binds[at]) == p_bone) {
			weight += surface.weights[at];
		}
	}
	return weight;
}

int WeightPainter::get_strongest_bone(const Vector3 &p_point) const {
	const Surface *nearest = nullptr;
	int vertex = 0;
	float best = Math::INF;
	for (const Surface &surface : surfaces) {
		for (uint32_t i = 0; i < surface.posed.size(); i++) {
			const float distance = surface.posed[i].distance_squared_to(p_point);
			if (distance < best) {
				best = distance;
				nearest = &surface;
				vertex = i;
			}
		}
	}
	if (!nearest || !bound) {
		return -1;
	}
	int bind = -1;
	float weight = 0.0f;
	for (int i = 0; i < nearest->per_vertex; i++) {
		const int at = vertex * nearest->per_vertex + i;
		if (nearest->weights[at] > weight) {
			weight = nearest->weights[at];
			bind = nearest->binds[at];
		}
	}
	return _bind_bone(bind);
}

PackedInt32Array WeightPainter::get_default_bones() const {
	PackedInt32Array bones;
	const Skeleton3D *skeleton = _skeleton();
	ERR_FAIL_NULL_V(skeleton, bones);
	for (int i = 0; i < skeleton->get_bone_count(); i++) {
		const bool root = skeleton->get_bone_parent(i) < 0 && !skeleton->get_bone_children(i).is_empty() && skeleton->get_bone_name(i).to_lower().contains("root");
		if (!root) {
			bones.push_back(i);
		}
	}
	return bones;
}

// Each vertex goes to the bones it is closest to, and the borders are then
// blended along the surface, so that one limb does not reach across to another.
Error WeightPainter::auto_weights(const PackedInt32Array &p_bones) {
	Skeleton3D *skeleton = _skeleton();
	ERR_FAIL_NULL_V(skeleton, ERR_UNCONFIGURED);
	const PackedInt32Array bones = p_bones.is_empty() ? get_default_bones() : p_bones;
	ERR_FAIL_COND_V_MSG(bones.is_empty(), ERR_INVALID_PARAMETER, "No bones to bind to.");

	struct Segment {
		int bone;
		Vector3 from;
		Vector3 to;
	};
	LocalVector<Segment> segments;
	for (const int bone : bones) {
		ERR_FAIL_INDEX_V(bone, skeleton->get_bone_count(), ERR_INVALID_PARAMETER);
		const Vector3 head = skeleton->get_bone_global_rest(bone).origin;
		const Vector<int> children = skeleton->get_bone_children(bone);
		for (const int child : children) {
			segments.push_back({ bone, head, skeleton->get_bone_global_rest(child).origin });
		}
		if (children.is_empty()) {
			// An end bone carries on the way its parent was heading.
			const int parent = skeleton->get_bone_parent(bone);
			const Vector3 tail = parent >= 0 ? head + (head - skeleton->get_bone_global_rest(parent).origin) * 0.5f : head;
			segments.push_back({ bone, head, tail });
		}
	}

	skin = Ref<Skin>(memnew(Skin));
	LocalVector<int> bind_of;
	bind_of.resize(skeleton->get_bone_count());
	for (int &bind : bind_of) {
		bind = -1;
	}
	for (const int bone : bones) {
		bind_of[bone] = _bind_for_bone(bone);
	}

	const float floor_distance = size * 0.001f;
	LocalVector<Influences> welded;
	welded.resize(representatives.size());
	LocalVector<float> distances;
	distances.resize(skeleton->get_bone_count());
	for (uint32_t i = 0; i < representatives.size(); i++) {
		const Vector3 point = to_skeleton.xform(surfaces[representatives[i].x].vertices[representatives[i].y]);
		for (const int bone : bones) {
			distances[bone] = Math::INF;
		}
		float closest = Math::INF;
		for (const Segment &segment : segments) {
			const Vector3 on = segment.from.is_equal_approx(segment.to) ? segment.from : Geometry3D::get_closest_point_to_segment(point, segment.from, segment.to);
			const float distance = point.distance_to(on) + floor_distance;
			distances[segment.bone] = MIN(distances[segment.bone], distance);
			closest = MIN(closest, distance);
		}
		for (const int bone : bones) {
			if (distances[bone] <= closest * 1.5f) {
				welded[i].push_back({ bind_of[bone], Math::pow(closest / distances[bone], 8.0f) });
			}
		}
		float total = 0.0f;
		for (const Influence &influence : welded[i]) {
			total += influence.weight;
		}
		for (Influence &influence : welded[i]) {
			influence.weight /= total;
		}
	}

	// A coarse mesh needs little blending, and much would smear it.
	const int passes = CLAMP((int)representatives.size() / 400, 1, 8);
	for (int pass = 0; pass < passes; pass++) {
		LocalVector<Influences> blended;
		blended.resize(welded.size());
		HashMap<int, float> sum;
		for (uint32_t i = 0; i < welded.size(); i++) {
			if (neighbours[i].is_empty()) {
				blended[i] = welded[i];
				continue;
			}
			sum.clear();
			for (const Influence &influence : welded[i]) {
				sum[influence.bind] += influence.weight * 0.5f;
			}
			for (const int other : neighbours[i]) {
				for (const Influence &influence : welded[other]) {
					sum[influence.bind] += influence.weight * 0.5f / neighbours[i].size();
				}
			}
			for (const KeyValue<int, float> &E : sum) {
				if (E.value >= LIGHTEST) {
					blended[i].push_back({ E.key, E.value });
				}
			}
		}
		welded = blended;
	}

	for (Surface &surface : surfaces) {
		for (int i = 0; i < surface.vertices.size(); i++) {
			Influences influences;
			influences = welded[surface.weld[i]];
			_write(surface, i, influences);
		}
	}
	bound = true;
	update_pose();
	return OK;
}

int WeightPainter::_mirror_bone(int p_bone) const {
	const Skeleton3D *skeleton = _skeleton();
	const String name = skeleton->get_bone_name(p_bone);
	static const char *pairs[][2] = { { "Left", "Right" }, { "left", "right" }, { "LEFT", "RIGHT" }, { "_L_", "_R_" }, { ".L", ".R" }, { "_L", "_R" }, { "_l", "_r" }, { ".l", ".r" }, { "L_", "R_" } };
	for (const auto &pair : pairs) {
		for (int side = 0; side < 2; side++) {
			const String from = pair[side];
			const String to = pair[1 - side];
			String other;
			if (from.ends_with("_") && !from.begins_with("_")) {
				if (!name.begins_with(from)) {
					continue;
				}
				other = to + name.substr(from.length());
			} else if (from.length() == 2) {
				if (!name.ends_with(from)) {
					continue;
				}
				other = name.substr(0, name.length() - from.length()) + to;
			} else {
				if (!name.contains(from)) {
					continue;
				}
				other = name.replace(from, to);
			}
			const int bone = skeleton->find_bone(other);
			if (bone >= 0) {
				return bone;
			}
		}
	}
	return p_bone;
}

int WeightPainter::dab(const Vector3 &p_point, float p_radius, float p_strength, Mode p_mode, int p_bone, float p_target, bool p_mirror) {
	const Skeleton3D *skeleton = _skeleton();
	ERR_FAIL_NULL_V(skeleton, 0);
	ERR_FAIL_COND_V_MSG(!bound, 0, "Bind the mesh before painting it.");
	ERR_FAIL_INDEX_V(p_bone, skeleton->get_bone_count(), 0);
	ERR_FAIL_COND_V(p_radius <= 0.0f, 0);

	// One stroke, or two mirrored across the skeleton's left and right.
	struct Stroke {
		Vector3 centre; // Where the mesh rests, not where it is posed.
		int bone;
	};
	LocalVector<Stroke> strokes;
	const Vector3 centre = rest_point(p_point);
	// The vertices may be stored at another scale than they are shown at.
	const float radius = p_radius / MAX(to_skeleton.basis.get_scale().abs().x, 0.00001f);
	strokes.push_back({ centre, p_bone });
	Vector3 mirrored = to_skeleton.xform(centre);
	mirrored.x = -mirrored.x;
	mirrored = to_skeleton.affine_inverse().xform(mirrored);
	if (p_mirror) {
		strokes.push_back({ mirrored, _mirror_bone(p_bone) });
	}
	// A bone on the middle line is painted once where the two strokes overlap.
	const bool together = strokes.size() == 2 && strokes[1].bone == p_bone;

	int touched = 0;
	for (uint32_t s = 0; s < (together ? 1 : strokes.size()); s++) {
		const Stroke &stroke = strokes[s];
		const int bind = _bind_for_bone(stroke.bone);
		const int parent = skeleton->get_bone_parent(stroke.bone);
		const int fallback = parent >= 0 ? _bind_for_bone(parent) : -1;

		LocalVector<float> reach;
		reach.resize(representatives.size());
		for (uint32_t i = 0; i < representatives.size(); i++) {
			const Vector3 at = surfaces[representatives[i].x].vertices[representatives[i].y];
			float distance = at.distance_to(stroke.centre);
			if (together) {
				distance = MIN(distance, at.distance_to(strokes[1].centre));
			}
			const float t = CLAMP(1.0f - distance / radius, 0.0f, 1.0f);
			// A flat middle and a soft rim.
			reach[i] = t <= 0.0f ? 0.0f : MIN(1.0f, t * 2.0f) * p_strength;
		}

		// Smoothing reads every neighbourhood before it changes any of them.
		HashMap<int, Influences> average;
		if (p_mode == MODE_SMOOTH) {
			Influences influences;
			HashMap<int, float> sum;
			for (uint32_t i = 0; i < representatives.size(); i++) {
				if (reach[i] <= 0.0f || neighbours[i].is_empty()) {
					continue;
				}
				sum.clear();
				const float share = 1.0f / (neighbours[i].size() + 1);
				for (uint32_t n = 0; n <= neighbours[i].size(); n++) {
					const Vector2i from = representatives[n == neighbours[i].size() ? i : neighbours[i][n]];
					_read(surfaces[from.x], from.y, influences);
					for (const Influence &influence : influences) {
						sum[influence.bind] += influence.weight * share;
					}
				}
				Influences result;
				for (const KeyValue<int, float> &E : sum) {
					result.push_back({ E.key, E.value });
				}
				average[i] = result;
			}
		}

		for (Surface &surface : surfaces) {
			Influences influences;
			for (int i = 0; i < surface.vertices.size(); i++) {
				const float amount = reach[surface.weld[i]];
				if (amount <= 0.0f) {
					continue;
				}
				_read(surface, i, influences);
				if (p_mode == MODE_SMOOTH) {
					if (!average.has(surface.weld[i])) {
						continue;
					}
					HashMap<int, float> sum;
					for (const Influence &influence : influences) {
						sum[influence.bind] += influence.weight * (1.0f - amount);
					}
					for (const Influence &influence : average[surface.weld[i]]) {
						sum[influence.bind] += influence.weight * amount;
					}
					influences.clear();
					for (const KeyValue<int, float> &E : sum) {
						if (E.value >= LIGHTEST) {
							influences.push_back({ E.key, E.value });
						}
					}
					_write(surface, i, influences);
				} else {
					float weight = 0.0f;
					for (const Influence &influence : influences) {
						if (influence.bind == bind) {
							weight = influence.weight;
						}
					}
					if (p_mode == MODE_ADD) {
						weight += amount;
					} else if (p_mode == MODE_SUBTRACT) {
						if (weight <= 0.0f) {
							continue;
						}
						weight -= amount;
					} else {
						weight = Math::lerp(weight, CLAMP(p_target, 0.0f, 1.0f), amount);
					}
					_set_weight(influences, bind, weight, fallback);
					_write(surface, i, influences, weight > 0.0f ? bind : -1);
				}
				touched++;
			}
		}
	}
	return touched;
}

void WeightPainter::update_pose() {
	const Skeleton3D *skeleton = _skeleton();
	ERR_FAIL_NULL(skeleton);
	LocalVector<Transform3D> matrices;
	if (bound && skin.is_valid()) {
		matrices.resize(skin->get_bind_count());
		for (uint32_t i = 0; i < matrices.size(); i++) {
			const int bone = _bind_bone(i);
			matrices[i] = bone >= 0 ? skeleton->get_bone_global_pose(bone) * skin->get_bind_pose(i) : Transform3D();
		}
	}
	for (Surface &surface : surfaces) {
		surface.posed.resize(surface.vertices.size());
		surface.pose.resize(surface.vertices.size());
		for (int i = 0; i < surface.vertices.size(); i++) {
			const Vector3 vertex = surface.vertices[i];
			Transform3D blend;
			blend.basis = Basis(0, 0, 0, 0, 0, 0, 0, 0, 0);
			float total = 0.0f;
			for (int j = 0; bound && j < surface.per_vertex; j++) {
				const int at = i * surface.per_vertex + j;
				const float weight = surface.weights[at];
				if (weight > 0.0f && surface.binds[at] >= 0 && surface.binds[at] < (int)matrices.size()) {
					const Transform3D &matrix = matrices[surface.binds[at]];
					for (int row = 0; row < 3; row++) {
						blend.basis[row] += matrix.basis[row] * weight;
					}
					blend.origin += matrix.origin * weight;
					total += weight;
				}
			}
			if (total > 0.0f) {
				for (int row = 0; row < 3; row++) {
					blend.basis[row] /= total;
				}
				blend.origin /= total;
			} else {
				blend = Transform3D();
			}
			surface.pose[i] = blend;
			surface.posed[i] = blend.xform(vertex);
		}
	}
}

Variant WeightPainter::pick(const Vector3 &p_origin, const Vector3 &p_direction) const {
	const Vector3 direction = p_direction.normalized();
	float best = Math::INF;
	Vector3 hit;
	for (const Surface &surface : surfaces) {
		if (surface.primitive != Mesh::PRIMITIVE_TRIANGLES) {
			continue;
		}
		const int corners = surface.indices.is_empty() ? surface.vertices.size() : surface.indices.size();
		for (int i = 0; i + 2 < corners; i += 3) {
			const Vector3 a = surface.posed[surface.indices.is_empty() ? i : surface.indices[i]];
			const Vector3 b = surface.posed[surface.indices.is_empty() ? i + 1 : surface.indices[i + 1]];
			const Vector3 c = surface.posed[surface.indices.is_empty() ? i + 2 : surface.indices[i + 2]];
			Vector3 at;
			if (Geometry3D::ray_intersects_triangle(p_origin, direction, a, b, c, &at)) {
				const float distance = p_origin.distance_squared_to(at);
				if (distance < best) {
					best = distance;
					hit = at;
				}
			}
		}
	}
	if (best == Math::INF) {
		return Variant();
	}
	return hit;
}

// The brush measures on the unposed mesh, so a bent arm does not paint the
// body it is touching: undo whatever moved the nearest posed vertex.
Vector3 WeightPainter::rest_point(const Vector3 &p_posed) const {
	float best = Math::INF;
	const Transform3D *pose = nullptr;
	for (const Surface &surface : surfaces) {
		for (uint32_t i = 0; i < surface.posed.size(); i++) {
			const float distance = surface.posed[i].distance_squared_to(p_posed);
			if (distance < best) {
				best = distance;
				pose = &surface.pose[i];
			}
		}
	}
	if (!pose || Math::is_zero_approx(pose->basis.determinant())) {
		return p_posed;
	}
	return pose->affine_inverse().xform(p_posed);
}

float WeightPainter::get_size() const {
	AABB bounds;
	bool started = false;
	for (const Surface &surface : surfaces) {
		for (const Vector3 &point : surface.posed) {
			if (started) {
				bounds.expand_to(point);
			} else {
				bounds = AABB(point, Vector3());
				started = true;
			}
		}
	}
	return bounds.size.length();
}

Ref<ArrayMesh> WeightPainter::build_mesh() {
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	const ArrayMesh *from = Object::cast_to<ArrayMesh>(source.ptr());
	if (from) {
		for (int i = 0; i < from->get_blend_shape_count(); i++) {
			mesh->add_blend_shape(from->get_blend_shape_name(i));
		}
		mesh->set_blend_shape_mode(from->get_blend_shape_mode());
		mesh->set_custom_aabb(custom_aabb);
		mesh->set_lightmap_size_hint(from->get_lightmap_size_hint());
	}
	List<StringName> meta;
	source->get_meta_list(&meta);
	for (const StringName &key : meta) {
		mesh->set_meta(key, source->get_meta(key));
	}
	for (uint32_t s = 0; s < surfaces.size(); s++) {
		const Surface &surface = surfaces[s];
		Array arrays = surface.arrays.duplicate();
		uint64_t format = surface.format;
		if (bound) {
			PackedInt32Array binds;
			PackedFloat32Array weights;
			binds.resize(surface.binds.size());
			weights.resize(surface.weights.size());
			for (uint32_t i = 0; i < surface.binds.size(); i++) {
				binds.write[i] = surface.binds[i];
				weights.write[i] = surface.weights[i];
			}
			arrays[Mesh::ARRAY_BONES] = binds;
			arrays[Mesh::ARRAY_WEIGHTS] = weights;
		}
		mesh->add_surface_from_arrays(surface.primitive, arrays, surface.blend_shapes, surface.lods, format);
		ERR_FAIL_COND_V(mesh->get_surface_count() != (int)s + 1, Ref<ArrayMesh>());
		mesh->surface_set_material(s, surface.material);
		mesh->surface_set_name(s, surface.name);
	}
	// Carry on from the mesh just made, so the caller can keep painting.
	source = mesh;
	return mesh;
}

Ref<ArrayMesh> WeightPainter::build_overlay(int p_bone) const {
	Ref<ArrayMesh> overlay;
	overlay.instantiate();
	for (const Surface &surface : surfaces) {
		if (surface.primitive != Mesh::PRIMITIVE_TRIANGLES) {
			continue;
		}
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = surface.vertices;
		arrays[Mesh::ARRAY_NORMAL] = surface.arrays[Mesh::ARRAY_NORMAL];
		arrays[Mesh::ARRAY_INDEX] = surface.arrays[Mesh::ARRAY_INDEX];
		PackedColorArray colors;
		colors.resize(surface.vertices.size());
		colors.fill(_ramp(0.0f));
		arrays[Mesh::ARRAY_COLOR] = colors;
		uint64_t format = 0;
		if (bound) {
			PackedInt32Array binds;
			PackedFloat32Array weights;
			binds.resize(surface.binds.size());
			weights.resize(surface.weights.size());
			for (uint32_t i = 0; i < surface.binds.size(); i++) {
				binds.write[i] = surface.binds[i];
				weights.write[i] = surface.weights[i];
			}
			arrays[Mesh::ARRAY_BONES] = binds;
			arrays[Mesh::ARRAY_WEIGHTS] = weights;
			if (surface.per_vertex == 8) {
				format = Mesh::ARRAY_FLAG_USE_8_BONE_WEIGHTS;
			}
		}
		overlay->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays, TypedArray<Array>(), Dictionary(), format);
	}
	color_overlay(overlay, p_bone);
	return overlay;
}

// With only colours among a surface's attributes, they are four bytes a vertex
// and can be replaced without building the mesh again.
void WeightPainter::color_overlay(const Ref<ArrayMesh> &p_overlay, int p_bone) const {
	ERR_FAIL_COND(p_overlay.is_null());
	int index = 0;
	for (const Surface &surface : surfaces) {
		if (surface.primitive != Mesh::PRIMITIVE_TRIANGLES) {
			continue;
		}
		ERR_FAIL_INDEX(index, p_overlay->get_surface_count());
		const int bind = _find_bind(p_bone);
		Vector<uint8_t> bytes;
		bytes.resize(surface.vertices.size() * 4);
		uint8_t *out = bytes.ptrw();
		for (int i = 0; i < surface.vertices.size(); i++) {
			float weight = 0.0f;
			for (int j = 0; bound && bind >= 0 && j < surface.per_vertex; j++) {
				const int at = i * surface.per_vertex + j;
				if (surface.binds[at] == bind) {
					weight += surface.weights[at];
				}
			}
			const Color color = _ramp(weight);
			out[i * 4 + 0] = color.get_r8();
			out[i * 4 + 1] = color.get_g8();
			out[i * 4 + 2] = color.get_b8();
			out[i * 4 + 3] = 255;
		}
		p_overlay->surface_update_attribute_region(index, 0, bytes);
		index++;
	}
}
