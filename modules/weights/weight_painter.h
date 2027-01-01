#pragma once

#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"
#include "scene/resources/3d/skin.h"
#include "scene/resources/mesh.h"

class MeshInstance3D;
class Skeleton3D;

// The bone weights of one mesh, held apart from it while they are edited.
// Nothing is changed on the MeshInstance3D: the caller takes build_mesh(),
// get_skin() and get_bound_transform() and assigns them, so that it can be
// undone. Points and radii given to it are where the MeshInstance3D shows the
// mesh, posed and all, in that node's space once it is bound.
//
// Binding moves the node to the skeleton's origin, and moves the vertices the
// other way inside the mesh, so that nothing is seen to move.
class WeightPainter : public RefCounted {
	GDCLASS(WeightPainter, RefCounted);

public:
	enum Mode {
		MODE_ADD,
		MODE_SUBTRACT,
		MODE_REPLACE,
		MODE_SMOOTH,
	};

private:
	struct Influence {
		int bind = 0;
		float weight = 0.0f;
	};
	typedef LocalVector<Influence> Influences;

	struct Surface {
		Array arrays;
		TypedArray<Array> blend_shapes;
		Dictionary lods;
		uint64_t format = 0;
		Mesh::PrimitiveType primitive = Mesh::PRIMITIVE_TRIANGLES;
		Ref<Material> material;
		String name;

		PackedVector3Array vertices;
		PackedInt32Array indices;
		int per_vertex = 4;
		LocalVector<int> binds;
		LocalVector<float> weights;
		// Vertices at the same place are one vertex to a brush.
		LocalVector<int> weld;
		LocalVector<Vector3> posed;
		LocalVector<Transform3D> pose; // What took each vertex there.
	};

	ObjectID mesh_instance_id;
	ObjectID skeleton_id;
	Ref<ArrayMesh> source;
	Ref<Skin> skin;
	LocalVector<Surface> surfaces;
	LocalVector<LocalVector<int>> neighbours; // Between welded vertices.
	LocalVector<Vector2i> representatives; // (surface, vertex) of each one.
	// Takes a vertex of the mesh to where it is in the skeleton's rest pose.
	Transform3D to_skeleton;
	Transform3D bound_transform;
	bool bound = false;
	float size = 1.0f;
	AABB custom_aabb;

	Skeleton3D *_skeleton() const;
	void _move_vertices(const Transform3D &p_by);
	int _bind_bone(int p_bind) const;
	int _bind_for_bone(int p_bone);
	int _find_bind(int p_bone) const;
	void _read(const Surface &p_surface, int p_vertex, Influences &r_influences) const;
	void _write(Surface &p_surface, int p_vertex, Influences &p_influences, int p_keep = -1) const;
	void _set_weight(Influences &r_influences, int p_bind, float p_weight, int p_fallback_bind) const;
	int _mirror_bone(int p_bone) const;

protected:
	static void _bind_methods();

public:
	Error setup(Node *p_mesh_instance, Node *p_skeleton);

	bool is_bound() const { return bound; }
	int get_surface_count() const { return surfaces.size(); }
	int get_vertex_count(int p_surface) const;
	Vector3 get_vertex(int p_surface, int p_vertex) const;
	float get_bone_weight(int p_surface, int p_vertex, int p_bone) const;
	int get_strongest_bone(const Vector3 &p_point) const;
	// Bones an automatic binding leaves alone: a root lying under the feet would
	// otherwise take the legs with it.
	PackedInt32Array get_default_bones() const;

	Error auto_weights(const PackedInt32Array &p_bones = PackedInt32Array());
	int dab(const Vector3 &p_point, float p_radius, float p_strength, Mode p_mode, int p_bone, float p_target = 1.0f, bool p_mirror = false);

	void update_pose();
	// Where a ray first meets the posed mesh, or null.
	Variant pick(const Vector3 &p_origin, const Vector3 &p_direction) const;
	// Takes a point on the posed mesh back to the space the vertices are in.
	Vector3 rest_point(const Vector3 &p_posed) const;
	// How far the mesh reaches, corner to corner, as the node shows it.
	float get_size() const;

	Ref<ArrayMesh> build_mesh();
	Ref<Skin> get_skin() const { return skin; }
	Transform3D get_bound_transform() const { return bound_transform; }

	// The same shape coloured by one bone's weight, to lay over the mesh.
	Ref<ArrayMesh> build_overlay(int p_bone) const;
	void color_overlay(const Ref<ArrayMesh> &p_overlay, int p_bone) const;
};

VARIANT_ENUM_CAST(WeightPainter::Mode);
