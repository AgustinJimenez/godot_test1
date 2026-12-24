#pragma once

// What the parametric human's lab and checks (tests/manual/humans) share: measures of the simulated clothes, the joints the body hair is cut from, and the
// head hair shown by the TressFX add-on.

#include "gpu_cloth_native.h"

#include <godot_cpp/classes/rendering_device.hpp>

namespace godot {

// The first instance of T in a scene, itself or below.
template <typename T>
T *lab_first(Node *p_node) {
	if (T *found = Object::cast_to<T>(p_node)) {
		return found;
	}
	for (int i = 0; p_node != nullptr && i < p_node->get_child_count(); i++) {
		if (T *found = lab_first<T>(p_node->get_child(i))) {
			return found;
		}
	}
	return nullptr;
}

// The mesh instance of a glb, taken out of its scene (an accessory's glb carries a copy of the skeleton nobody wants).
MeshInstance3D *lab_take_mesh(const String &p_path);

// The joints HumanBodyHair cuts its areas from (shoulders, elbows, wrists, hips, knees, ankles, the neck, the hips), from <gender>_rig.json at the body's rest
// shape (the hair carries the height / weight / muscle shapes itself). p_gender "Male" or "Female", any case. Empty when the file is missing.
Dictionary lab_body_hair_joints(const String &p_gender);

// The middle of each eye of an eyes mesh: +x first.
PackedVector3Array lab_eye_centres(const Ref<ArrayMesh> &p_eyes);

// A buffer of a simulated garment, read back (on the render thread): four floats a particle.
PackedFloat32Array lab_cloth_buffer(const GPUClothSolver *p_solver, const RID &p_buffer);
inline Vector3 lab_vec4(const PackedFloat32Array &p_data, int64_t p_i) { return Vector3(p_data[p_i * 4], p_data[p_i * 4 + 1], p_data[p_i * 4 + 2]); }

// (--cloth-overlap, --cloth-legs in the rig and body labs) Where the simulated garments sit against each other and the body. Call all of it on the render thread.
namespace lab_cloth_overlap {
extern int last_inside; // count_inside's result
String last_worst(); // where its deepest point was

void measure_layers(const Array &p_solvers); // every pair of adjacent layers, printed
// The points of every garment inside the garment under it, against that garment's own triangles as they are now.
void count_inside(const Array &p_solvers);
// How far the upper garment is outside the one under it, by the nearest particle, along the horizontal from the body's axis; and how far each moved.
int measure(const GPUClothSolver *p_upper, const GPUClothSolver *p_lower);
void back_hem(Object *p_solver); // the particles of a hem over the hips that moved furthest in
// The trousers below the knee against the body's surface (the body lab's rig stays in its rest pose, so the skeleton's space is the body's).
void legs(Object *p_solver, Object *p_body);
} // namespace lab_cloth_overlap

// Our head hair with the TressFX for Godot add-on (AMD TressFX 4.1 port, MIT licence, res://addons/tressfx), for a side by side look in the body lab (--tressfx):
// the guide strands of a HumanHair mesh written as a .tfx file, the head and shoulders as the collider, a TressFXHair node on the body. Not used by the game.
namespace lab_tressfx {
Dictionary &options(); // extra TressFXHair properties (--tfx=name:value,...); mat_NAME sets a material parameter, root_density the points near the root
bool available();
int write_tfx(const Ref<ArrayMesh> &p_hair, const String &p_path); // gives the number of strands
Ref<ArrayMesh> head_mesh(const Ref<ArrayMesh> &p_body, double p_below_top, double p_shrink = 1.0, double p_centre_z = 0.065);
// Adds the hair and its collider under p_parent, in the body mesh's space. Gives the node that holds them, or nullptr.
Node3D *attach(Node3D *p_parent, const Ref<ArrayMesh> &p_hair, const Ref<ArrayMesh> &p_body, const Color &p_colour);
Node3D *attach_library(Node3D *p_parent, const Ref<ArrayMesh> &p_hair, const Ref<ArrayMesh> &p_body); // the add-on's own ponytail demo on our head
} // namespace lab_tressfx

} // namespace godot
