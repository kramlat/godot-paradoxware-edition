#pragma once

#include "core/object/ref_counted.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "scene/resources/mesh.h"

// The texture coordinates of one surface of a mesh, held by triangle corner
// while they are edited, so that the surface can be cut and joined freely.
// build_mesh() gives back the whole mesh with vertices split where the corners
// now disagree. The mesh it was opened from is never changed.
class MeshUVs : public RefCounted {
	GDCLASS(MeshUVs, RefCounted);

public:
	enum Projection {
		PROJECT_X,
		PROJECT_Y,
		PROJECT_Z,
		PROJECT_BOX,
		PROJECT_CYLINDER,
		PROJECT_SPHERE,
		PROJECT_VIEW,
	};
	enum SelectMode {
		SELECT_VERTEX,
		SELECT_EDGE,
		SELECT_FACE,
		SELECT_ISLAND,
	};

private:
	Ref<Mesh> source;
	int surface = 0;
	int channel = 0; // 0 for UV, 1 for UV2.

	PackedVector3Array positions;
	LocalVector<int> corner_vertex; // Three to a triangle.
	LocalVector<Vector2> uv; // One to a corner.
	LocalVector<bool> selected;
	LocalVector<int> place; // Vertex to the place it shares with others.
	HashSet<Vector2i> seams; // Pairs of places, smaller first.

	int _faces() const { return corner_vertex.size() / 3; }
	Vector2i _edge(int p_a, int p_b) const;
	Vector2i _uv_key(int p_corner) const;
	Vector3 _normal(int p_face) const;
	void _grouped(LocalVector<int> &r_group, LocalVector<LocalVector<int>> &r_members) const;
	void _target_faces(LocalVector<int> &r_faces) const;
	void _islands(LocalVector<int> &r_island, int &r_count) const;
	bool _conformal(const LocalVector<int> &p_faces);
	void _flatten(const LocalVector<int> &p_faces, const Vector3 &p_normal);
	void _charts_by_angle(const LocalVector<int> &p_faces, float p_limit, LocalVector<LocalVector<int>> &r_charts) const;
	void _pack(const LocalVector<LocalVector<int>> &p_charts, float p_margin);
	float _scale_to_surface(const LocalVector<int> &p_faces);
	void _fit(const LocalVector<int> &p_faces, const Rect2 &p_into);

protected:
	static void _bind_methods();

public:
	Error open(const Ref<Mesh> &p_mesh, int p_surface = 0, int p_channel = 0);

	int get_face_count() const { return _faces(); }
	Vector2 get_uv(int p_corner) const;
	void set_uv(int p_corner, const Vector2 &p_uv);
	Vector3 get_position(int p_corner) const;
	bool is_selected(int p_corner) const;
	bool is_face_selected(int p_face) const;
	int get_selected_count() const;

	void clear_selection();
	void select_all();
	// Selects what lies at a point, or inside a rectangle, of the UV square.
	bool select_at(const Vector2 &p_point, float p_reach, SelectMode p_mode, bool p_add);
	void select_rect(const Rect2 &p_rect, SelectMode p_mode, bool p_add);
	void select_face(int p_face, bool p_add);
	void select_linked();

	// Everything here works on the selected faces, or on all if none is.
	void transform_selected(const Transform2D &p_by);
	void weld_selected();
	void split_selected();
	void snap_selected(const Vector2i &p_pixels);

	void smart_unwrap(float p_angle_limit = 1.15, float p_margin = 0.01);
	// Lays each piece between the seams flat, keeping its angles. Pieces that
	// cannot be laid flat are cut by angle instead; their number is returned.
	int unwrap(float p_margin = 0.01);
	void project(Projection p_projection, const Transform3D &p_view = Transform3D());
	void pack_islands(float p_margin = 0.01);
	int get_island_count() const;

	void set_seam(int p_corner_a, int p_corner_b, bool p_on);
	bool is_seam(int p_corner_a, int p_corner_b) const;
	void clear_seams();
	void seams_from_islands();

	Ref<ArrayMesh> build_mesh();
	// The layout's lines drawn on a clear picture, to paint over.
	Ref<Image> draw_layout(int p_size) const;
};

VARIANT_ENUM_CAST(MeshUVs::Projection);
VARIANT_ENUM_CAST(MeshUVs::SelectMode);
