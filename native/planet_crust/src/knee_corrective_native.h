#pragma once

// The knee volume that linear blend skinning loses (the inside of a deep knee bend collapses to a crease, the outside is a round pipe with no kneecap).
// `setup(skeleton, meshes)` gives every skinned mesh that follows a thigh or a shin two extra blend shapes ("knee_corrective_left", "knee_corrective_right":
// the vertices near that knee pushed out along their normals, a little more over the kneecap), and each frame the node sets their weights from how far
// that knee is bent. Meshes with no weights on the legs (shirt, eyes, hair) are left alone.

#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/array.hpp>

#include <vector>

namespace godot {

class KneeCorrective : public Node {
	GDCLASS(KneeCorrective, Node)

	struct Target {
		ObjectID mesh;
		int shape[2] = { -1, -1 };
		float last[2] = { -1.0f, -1.0f };
	};

	ObjectID skeleton_id;
	int knee_bone[2] = { -1, -1 };
	std::vector<Target> targets;
	double radius = 0.17;
	double back_amount = 0.015;
	double front_amount = 0.03;
	double start_deg = 8.0;
	double full_deg = 115.0;

protected:
	static void _bind_methods();

public:
	int setup(Skeleton3D *p_skeleton, const Array &p_meshes);
	void apply();
	void _process(double p_delta) override;

	void set_amounts(double p_back, double p_front) { back_amount = p_back; front_amount = p_front; }
	double get_flexion(int p_side) const; // degrees
};

} // namespace godot
