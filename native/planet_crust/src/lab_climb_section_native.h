#pragma once

// The climb area of the general playground (it was general_playground_climb.gd); see the .cpp.

#include "lab_climb_course_native.h"

#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

#include <map>
#include <vector>

namespace godot {

class LabClimbSection : public Node {
	GDCLASS(LabClimbSection, Node)

	ClimbCourse *course = nullptr;
	Node3D *player = nullptr;
	int64_t frames = 0, fps_frames = 0, pool_hard = 0;
	int waits = 2;
	double fps_time = 0.0, pool_min_y = 0.0, pool_float_y = 0.0;
	bool ready_done = false;
	Label *stats = nullptr;
	PackedStringArray pool_failures, idle_names;
	std::vector<double> idle_steps, idle_switch_steps;
	std::map<int, Quaternion> idle_pose;

	bool arg(const char *p_flag) const;
	bool own_check() const;
	void after_frames();
	void teleport(const Vector3 &p_at, double p_yaw);
	void pads(Node *p_lab);
	Node3D *pad(Node *p_lab, const String &p_text, const Color &p_color, const Vector3 &p_at);
	void area_signs(Node *p_lab);
	void big_sign(Node *p_lab, const Vector3 &p_at, const String &p_text, const Color &p_color);
	void hud(Node *p_lab);
	void pool_step();
	void idle_check();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _physics_process(double p_delta) override;
};

} // namespace godot
