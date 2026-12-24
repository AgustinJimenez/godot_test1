#pragma once

// Debug recorder for how the feet meet the ground, in any scene. Off by default: F10 (or the "Record foot IK"
// switch of the Esc debug page) starts and stops it, F11 marks "this looks wrong right now". While on, every
// frame writes one JSON line through FootIkTraceWriter (a rolling
// window of the last WINDOW_FRAMES frames) to user://foot_ik_live.jsonl. It measures from the outside, with its
// own rays. Native port of actors/player/foot_ik/foot_ik_recorder.gd.

#include "foot_ik_trace_writer_native.h"

#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>

#include <memory>

namespace godot {

class FootIkRecorder : public Node {
	GDCLASS(FootIkRecorder, Node)

	bool recording = false;
	std::unique_ptr<FootIkTraceWriter> writer;
	String run_id;
	int64_t frames = 0;
	int64_t marks = 0;

	Dictionary foot(PhysicsDirectSpaceState3D *p_space, const Vector3 &p_ankle, const Vector3 &p_toe, const Vector3 &p_facing);
	Dictionary ground(PhysicsDirectSpaceState3D *p_space, const Vector3 &p_at);
	bool bone_world(Object *p_body, const String &p_role, Vector3 &r_position);
	Dictionary ik_state(Object *p_body);
	void write(const Dictionary &p_frame);
	void say(const String &p_message);
	void start();
	void stop();

protected:
	static void _bind_methods();

public:
	void set_recording(bool p_value);
	bool get_recording() const { return recording; }
	void mark();

	void _ready() override;
	void _process(double p_delta) override;
	void _unhandled_key_input(const Ref<InputEvent> &p_event) override;
};

} // namespace godot
