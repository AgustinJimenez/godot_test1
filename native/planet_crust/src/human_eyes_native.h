#pragma once

// The two eyeballs of a base human, generated (nothing stored but a 4.5 KB table per body: assets/models/humans/<gender>_eye_shapes.json, tools/blender/eye_shapes.py).
// Two UV spheres (40 segments, 28 rings, the left / +x one first) at the basis eye centres, with one blend shape per body shape key: the shape moves the centres
// (the table) and scales / squashes the ball (EYE_KEY_SCALE / EYE_KEY_X_SCALE in the .cpp: eyes_small / eyes_big, head_narrow / head_wide), so the eyes stay inside
// the sockets at every slider value. Replaces the old 2.6 MB {male,female}_eyes.glb of tools/blender/make_eyes.py; the mesh is the same shape (same vertex layout,
// blend shape names, normalized blend shape mode). The shader (shaders/human_eye.gdshader) draws the iris from the normal, so there are no textures and no tangents.

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class HumanEyes : public RefCounted {
	GDCLASS(HumanEyes, RefCounted)

protected:
	static void _bind_methods();

public:
	// data: the parsed <gender>_eye_shapes.json: {"radius", "left": [x, y, z], "right", "shapes": {name: {"l": [dx, dy, dz], "r": [..]}}} in Godot space, metres.
	// Returns the mesh (one surface, 2164 vertices, a blend shape per entry of "shapes"), or null when the data is missing the centres or the radius.
	static Ref<ArrayMesh> build(const Dictionary &p_data);
	// build() of res://assets/models/humans/<gender>_eye_shapes.json ("male" / "female", any case); null when the file is missing
	static Ref<ArrayMesh> build_for(const String &p_gender);
};

} // namespace godot
