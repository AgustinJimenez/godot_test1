#pragma once

// Builds a reusable humanoid scene from a neutral-pose mesh (was tools/character_editor/character_editor_autorigger.gd). A transparent anatomical heuristic:
// vertices are weighted against nearby bone segments.

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

namespace godot {

class CharacterEditorAutorigger : public RefCounted {
	GDCLASS(CharacterEditorAutorigger, RefCounted)

protected:
	static void _bind_methods();

public:
	static Dictionary generate(const String &p_source_path, const String &p_output_path, const Dictionary &p_joint_positions = Dictionary());
	static Dictionary generate_from_skeleton(Skeleton3D *p_skeleton, const String &p_source_path, const String &p_output_path);
	static double default_pelvis_height();
};

} // namespace godot
