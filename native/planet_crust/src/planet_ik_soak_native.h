#pragma once

// PlanetIKSoak (was tests/manual/planet/planet_ik_soak.gd): a soak of the Foot IK v2 on the planet (AGENT_TASKS/093). The real player walks the planet through a
// script of moves (walk, jog, turn, strafe, back up, crouch, stop and go), and after every skeleton update the harness reads what the IK did and counts what looks
// wrong:
//   - a foot (ankle) that jumps further in one frame than the body and the animation can explain  (SNAP)
//   - the pelvis dropping or rising in one frame by more than a few centimetres                     (PELVIS_POP)
//   - an ankle under the ground (the collider the player walks on) by more than SINK                (SINK)
//   - an ankle floating over the ground by more than FLOAT while the body stands                    (FLOAT)
// Every event is printed with the frame, the phase and the numbers; the summary line is IK_SOAK. Run:
//   godot --headless --path . res://tests/manual/planet/planet_lab.tscn --fixed-fps 60 -- --ik-soak=120 [--seed=N]
// (`--ik-soak-log=PATH` also writes one line per frame as JSONL.)

#include "planet_world_native.h"
#include "player_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

namespace godot {

class PlanetIKSoak : public RefCounted {
	GDCLASS(PlanetIKSoak, RefCounted)

	Player *player = nullptr;
	PlanetWorld *planet = nullptr;
	Skeleton3D *skeleton = nullptr;
	Object *modifier = nullptr; // FootIKV2Modifier
	int64_t frame = 0, last_sampled = -1, phase_end = 0, step = 0, after_left = 0, events = 0;
	PackedStringArray held;
	String phase;
	double turn = 0.0;
	Dictionary previous, counts, worst, frames_in, bones;
	PackedStringArray recent; // the last frames, compact, printed with an event
	Ref<FileAccess> log;
	Vector3 start_position;

	double seconds = 120.0;
	String only; // run just this phase of the script again and again (--ik-soak-only=NAME)

	void sample();
	double ground_gap(const Vector3 &p_point) const;
	String local(const Vector3 &p_world) const;
	void note(const String &p_kind, double p_value, bool p_bad, const String &p_side);

protected:
	static void _bind_methods();

public:
	void set_seconds(double p_value) { seconds = p_value; }
	void set_only(const String &p_value) { only = p_value; }
	bool start(Player *p_player, PlanetWorld *p_planet, const String &p_log_path);
	void mark_start();
	void drive(int64_t p_frame);
	bool finished() const;
	void summary();
};

} // namespace godot
