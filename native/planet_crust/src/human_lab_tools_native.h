#pragma once

// First native pieces of tests/manual/humans/human_body_lab.gd (ported piece by piece, the lab calls them): the debug views of the hair roots, the beard area and
// the scalp regions, and the Forest background's clearing with trees and undergrowth.

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>

namespace godot {

class HumanLabTools : public RefCounted {
	GDCLASS(HumanLabTools, RefCounted)

protected:
	static void _bind_methods();

public:
	// The roots of the guide strands as dots (mesh metas "hair_guides", "hair_guide_steps", "hair_guide_count"); null without guides.
	static MultiMeshInstance3D *follicles(const Ref<Mesh> &p_hair);
	static int64_t guide_count(const Ref<Mesh> &p_hair);
	// Where the beard hair groups are rooted (meta "hair_beard_roots"); null without a beard.
	static MultiMeshInstance3D *beard_follicles(const Ref<Mesh> &p_hair);
	// The skin the beard grows on as a translucent layer (metas "hair_beard_area" and "..._colors"); null without one.
	static MeshInstance3D *beard_area(const Ref<Mesh> &p_hair);
	// Scalp regions (coloured after the reference chart) and the growth direction of the guides as arrows; null without guides.
	static Node3D *scalp_debug(const Ref<Mesh> &p_hair);
	// The grass clearing of the Forest background under p_root; p_bake_bark draws the planet's barks into the plants' shader (once per run).
	static void build_forest(Node *p_host, Node3D *p_root, bool p_bake_bark);
};

} // namespace godot
