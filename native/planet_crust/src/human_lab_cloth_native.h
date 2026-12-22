#pragma once

// The clothes of tests/manual/humans/human_body_lab.gd (task 103): a garment's material, and the simulated garments. The GPU cloth solver needs a skeleton and the
// lab's body has none, so the rigged body (same mesh, same shapes) is loaded hidden at the body's place, set to the body's shapes, and the garments and the rigged
// mesh are baked to them, skinned to that skeleton and simulated. The lab keeps the nodes.

#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class HumanLabCloth : public RefCounted {
	GDCLASS(HumanLabCloth, RefCounted)

protected:
	static void _bind_methods();

public:
	static Ref<ShaderMaterial> garment_material(const Dictionary &p_garment, const Dictionary &p_outfit, const String &p_gender, const Vector3 &p_sun_dir);
	// Starts simulating p_garments (of outfit p_outfit_name) with their p_materials, under p_body. p_weights: body shape -> value.
	// {"rig": the added node, "solvers": [...], "pieces": [...]}; "solvers" is empty when the rig could not be set up.
	static Dictionary start(Node3D *p_body, const String &p_gender, const String &p_outfit_name, const Array &p_garments, const Array &p_materials, const Dictionary &p_weights);
};

} // namespace godot
