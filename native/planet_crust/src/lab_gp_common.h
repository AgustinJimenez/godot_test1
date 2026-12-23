#pragma once

// Numbers the general playground's files share.

#include "lab_general_playground_native.h"

#include <godot_cpp/variant/string_name.hpp>
#include <godot_cpp/variant/vector2.hpp>

namespace godot {
namespace gp {

const int SETTLE_FRAMES = 20;
const int WALK_FRAMES = 90; // long enough to climb every surface (~96 frames), no longer - past that it walks off and falls
const double FORWARD_FLOAT_LIMIT = 0.21; // one 0.20 m riser plus a cm
const int FORWARD_FLOAT_FRAMES = 12; // only a handful of frames may exceed TIP_FLOAT_TOLERANCE (a foot that stays up must fail)
const double PLANT_GRADED_MIN = 0.95; // ankle error is only graded for feet at least this planted
const double ANKLE_TOLERANCE = 0.06; // how far a corrected foot may end from its final target; a clamped foot is not graded
const double TILT_TOLERANCE_DEG = 12.0;
const int LATERAL_LANE = 1; // ramp15
// Live session replayed: on ramp15 across the slope (yaw ~99 deg), strafing DOWN/UPhill in passes.
const double REPLAY_START_X_OFFSET = 1.7, REPLAY_START_Z = -0.6, REPLAY_YAW_DEG = 99.0;
// Regression: idle across a ramp, downhill foot out of reach (hung ~7 cm); run, JUMP, walk/stop.
const double IDLE_START_X_OFFSET = 4.9, IDLE_START_Z = 0.19, IDLE_YAW_DEG = 89.0; // root x -3.1 (on the floor) relative to the ramp lane's x
const int LOOK_FRAMES = 30;
const double LOOK_PLANTED_MIN = 0.95; // plant weight: a foot at least this planted must lie on the surface
const double LOOK_PLANTED_LIMIT = 0.04;
const int LOOK_SETTLE = 45; // frames of the landing at the start are not graded
const double LOOK_PLANTED_FAIL = 0.08; // the planted foot may not hang higher than this while walking up and down looking to the sides
const double TURN_SLIDE_PER_FRAME = 0.003; // m a frame: a foot that stays where it is moves less; sliding with the turn moves 4 to 8 mm
const int TURN_SLIDE_LIMIT = 25; // frames of sliding allowed over both 135 degree turns
const int WRONG_WAY_LIMIT = 5; // frames the clip may disagree with the way the body moves (8 without the fix, 3 with it)
const double HEEL_PUSH_OFF_PLANT = 0.9; // plant weight under which the heel may rise (the push-off)
const int SPRINT_SLOPE_SETTLE = 45; // frames of the run before the pace and clip are graded
const double SPRINT_SLOPE_MAX_SPEED = 2.2; // m/s: the slope clips' pace cap at 30 deg is about 1.3
const int PELVIS_GRACE_FRAMES = 30; // jumping on the 45 deg ramp: pelvis drop within `pelvis_limit` after these
const double IDLE_FLOAT_LIMIT = 0.04; // stricter than the walking replay: at rest both tips on the floor
const int IDLE_SETTLE_FRAMES = 40; // idle is graded only after the walk-to-idle transition settles
const double STAIRS_EDGE_FLOAT_LIMIT = 0.04; // stairs edge, foot over a drop: slides to a safe zone
// Pass limits for the toe-tip sphere against the real ramp on a foot that is meant to be down.
const double TIP_CLIP_LIMIT = 0.02;
const double SURFACE_TIP_CLIP_LIMIT = 0.12; // the all-surfaces walk: a toe may sink this far into a ramp at its base for a few frames (the foot's rise is a spring)
const double TIP_FLOAT_LIMIT = 0.08;
const int MEASURE_AFTER = 0;
const double CLIP_TOLERANCE = 0.01;
const double REAL_WALK_CLIP_TOLERANCE = 0.06; // with the Mixamo walk the sole may sink this far into a riser for a few frames
const double TIP_CLIP_TOLERANCE = 0.01, TIP_FLOAT_TOLERANCE = 0.06, HEEL_CLIP_TOLERANCE = 0.02;
const int TIP_EVENT_LIMIT = 3; // printed per surface; the counts in the summary are complete
const double RAMP_ANGLES[3] = { 15.0, 30.0, 45.0 };
const double STAIR_HEIGHTS[3] = { 0.10, 0.20, 0.35 };
const double RAMP_RUN = 4.2; // same run as the staircases (12 treads x 0.35)
const double TREAD = 0.35;
const double RAMP_LIP = 0.2; // half the ramp box's thickness
const int STAIR_STEPS = 12;
const double LANE_SPACING = 8.0;
const int STAIR_FIRST_LANE = 4;
const double STAIR_LANE_X = 5.0, STAIR_LANE_SPACING = 5.0;
const double START_BACKOFF = 0.9;
const double LOOP_BACKOFF = 5.0; // the looped view starts this far before the surface
const int LOOP_EXTRA_FRAMES = 420;

struct Spot {
	const char *name;
	int lane;
	const char *kind;
	int index;
};
const int SPOT_COUNT = 6; // (stair035 is not walked: at stair speed the player stops at its first 0.35 m riser)
const Spot SPOTS[SPOT_COUNT] = { { "flat", 0, "flat", 0 }, { "ramp15", 1, "ramp", 0 }, { "ramp30", 2, "ramp", 1 }, { "ramp45", 3, "ramp", 2 }, { "stair010", 4, "stair", 0 }, { "stair020", 5, "stair", 1 } };

inline const StringName *sides() {
	static const StringName *made = new StringName[2]{ StringName("left"), StringName("right") };
	return made;
}

// The replays (lab_gp_tables): an Array of steps {name, input, frames, ...}.
Array idle_replay(bool p_hop);
Array look_sides_replay();
Array jump_turn_replay();
Array sprint_slope_replay();
Array crouch_replay();
Array turn_ramp_replay();
Array turn_crouch_replay();
Array turn_fast_replay();
Array turn_clips_replay();
Array turn_after_stop_replay();
Array jump_replay();
Array ramp_replay();
Dictionary replay_step(const String &p_name, const Vector2 &p_input, int p_frames);

} // namespace gp
} // namespace godot
