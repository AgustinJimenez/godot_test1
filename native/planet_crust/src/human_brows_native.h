#pragma once

// Eyebrows for the parametric humans, generated from curves (task 105), grown on the body mesh the head hair is grown on (HumanHair::prepare, face shapes baked in).
// Nothing is stored: a style is a few curves along the brow, in millimetres from the eye centre (the Mindfront brow layouts, measured in tools/blender/brows):
// the root extent from the midline, the height of the band's centre line and its half height, the hair's length and its direction in the skin plane, the relative
// density along the brow. Every root is sampled in the band, cast onto the skin (a ray from the front, along -Z) and the hair is a short tapered ribbon lying
// along the skin, so the roots are on the skin at every face shape by construction. The ribbons use the face-hair shader's layout (shaders/human_face_hair.gdshader:
// COLOR.r brightness, COLOR.g the hair's random number for the density slider, UV.y root to tip); HumanHair::make_mesh turns the result into a mesh.
//
// Like the body hair, every hair vertex follows the body vertex nearest its root in the height / weight / muscle blend shapes.
//
// Limits (enforced here, tested by tests/manual/humans/human_brows_native_check.tscn): hairs per brow 300-1200, a hair 2.5-22 mm long and 0.25-1.5 mm wide, roots
// 8-58 mm from the midline and 3-30 mm over the eye centre, a band at most 14 mm high, a hair lifts at most 2 mm off the skin, 8 vertices per hair (4 points, a ribbon of 3 quads).

#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

namespace godot {

class HumanHairBody;

class HumanBrows : public RefCounted {
	GDCLASS(HumanBrows, RefCounted)

protected:
	static void _bind_methods();

public:
	// params:
	//   eyes (PackedVector3Array, required)   the centres of the two eyeballs in body space, the +x one first
	//   style (String or Dictionary)          a name from style_names() (default "thick_arched") or a style dictionary as style() returns it
	//   seed (int, 1)
	//   height (mm, 3)                        every curve's height over the eye centre is raised by this (-4 .. 10): the brow's place on the face
	//   layout_shift (mm, 0), layout_scale (1)  the body's own layout (default_params_for): the curves moved up by the shift, the root extent x the scale
	//   thickness (0.5 .. 1.5, 1)             the hair width x
	//   fullness (0.5 .. 1.5, 1)              the generated hair count x (the density slider of the lab thins them further in the shader)
	// Returns {"arrays", "blend_arrays", "blend_names", "hairs", "hairs_left", "hairs_right", "missed", "vertex_count", "roots" (PackedVector3Array), "style"};
	// empty arrays when the eyes are missing or the body has no skin in front of them.
	static Dictionary build_arrays(const Ref<HumanHairBody> &p_body, const Dictionary &p_params);
	static PackedStringArray style_names();
	static Dictionary style(const String &p_name);
	static Dictionary default_params();
	static Dictionary default_params_for(const String &p_gender); // default_params() with this body's layout ("male" or "female")

	// Eyelashes (the same way): along the two lid-rim rows of each eye (MakeHuman's eyelash helper vertices, assets/models/<gender>_lash_rows.json, left eye; the right is the mirror).
	// bind_points(body, points) ties each rim point to its nearest vertex of a body mesh (call it on the NEUTRAL body, once per gender): {"vertices": PackedInt32Array,
	// "offsets": PackedVector3Array}; build_lashes then puts the rim at baked_vertex + offset, so it follows the face shapes (eyes bigger, lids lower...).
	// build_lashes params: eyes (as above), rows_plus / rows_minus (Array of two bind_points results: the +x eye's rows and the -x eye's), seed (1), length (0.5 .. 1.5, 1),
	// curl (0 .. 1, 0.6), thickness (0.5 .. 1.5, 1), fullness (0.5 .. 1.5, 1). Returns the same as build_arrays, with "hairs_upper" / "hairs_lower" and "rim_off" (the greatest
	// distance of a root from its rim row, m). Limits: 100-420 lashes an eye, 2-14 mm long, 0.08-0.6 mm wide, 8 vertices a hair.
	static Dictionary bind_points(const Ref<HumanHairBody> &p_body, const PackedVector3Array &p_points);
	static Dictionary build_lashes(const Ref<HumanHairBody> &p_body, const Dictionary &p_params);
};

} // namespace godot
