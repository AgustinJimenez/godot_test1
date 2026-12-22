#pragma once

// The trace analysers and the script parse check (were scripts/analyze_trace.gd, analyze_joint_trace.gd, analyze_v2_trace.gd and parse_all.gd). Each is the
// root of a scene in scripts/: godot --headless --path . res://scripts/<name>.tscn -- [flags]

#include <godot_cpp/classes/node.hpp>

namespace godot {

// foot_ik traces (scripts/trace.sh).
class ToolAnalyzeTrace : public Node {
	GDCLASS(ToolAnalyzeTrace, Node)

	int64_t printed_chars = 0;

	void println(const String &p_line = String());
	void token_footer();
	Array load_frames(const String &p_path, int64_t p_last_n, const String &p_anim, int64_t p_step, bool p_changes_only);
	void cmd_summary(const Array &p_frames);
	void cmd_arrows(const Array &p_frames);
	void cmd_feet(const Array &p_frames);
	void cmd_diff(const Array &p_frames);
	void cmd_bones(const Array &p_frames, const PackedStringArray &p_bones);
	void cmd_anomalies(const Array &p_frames);
	void cmd_inspect(const Array &p_frames, int64_t p_target);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
};

// Snaps in a whole-skeleton joint trace (scripts/trace_joints.sh).
class ToolAnalyzeJointTrace : public Node {
	GDCLASS(ToolAnalyzeJointTrace, Node)

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
};

// The Foot IK v2 lab trace (scripts/trace_v2.sh).
class ToolAnalyzeV2Trace : public Node {
	GDCLASS(ToolAnalyzeV2Trace, Node)

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
};

// Loads every script outside addons/ and reports the ones that do not parse (scripts/check.sh).
class ToolParseAll : public Node {
	GDCLASS(ToolParseAll, Node)

	static void scan(const String &p_dir, PackedStringArray &r_bad);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
};

} // namespace godot
