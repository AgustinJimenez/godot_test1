#pragma once

// Keeps a recent window of JSON lines in a file without rewriting the whole file each frame, and the measurements the foot IK and walk traces share.

#include "player_body_native.h"

#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>

#include <deque>

namespace godot {

class FootIkTraceWriter {
	String path;
	size_t maximum_lines;
	std::deque<String> lines;
	int64_t captured = 0;

public:
	FootIkTraceWriter(const String &p_path, int p_maximum_lines) :
			path(p_path), maximum_lines(p_maximum_lines) {}
	void capture(const String &p_line);

	static Dictionary capture_joint_transforms(const Dictionary &p_probes); // joint name -> Node3D
	static Dictionary measure_bone_lengths(const Dictionary &p_joints, const Dictionary &p_references);
	// The connected centre and arm chains round the detailed leg trace. The body's look pose modifier caches this same complete chain, so no sample mixes a
	// final modified child with a parent the skeleton has restored. Root-relative poses part skeletal motion from travel; parent ratios show stretch.
	static Dictionary capture_body_chain(const PlayerBody *p_body);
};

} // namespace godot
