#pragma once

// The ledge lab's wall and what it grades (lab_climb_ledge_native.cpp and lab_climb_ledge_measure_native.cpp).

namespace godot {

constexpr double LEDGE_WALL_TOP = 2.5, LEDGE_WALL_HALF_WIDTH = 3.0; // the wall: x +-3, y 0..2.5, z -1..0
constexpr int SHIMMY_FRAMES = 150;
constexpr double HAND_TOLERANCE = 0.06; // m between a hand and its hold point
constexpr int CLIP_FRAMES_MAX = 50; // frames a body bone or a wrist may be inside the wall (the hands going over the edge, the let-go)
constexpr double CLIP_DEPTH_MAX = 0.12; // m, the deepest
constexpr double FINGER_GAP_MIN = -0.02; // m a finger may sink into the ledge's top (resting: 0.001 above it; a hand coming down onto its next hold is 1-1.5 cm in it for 3-4 frames)
constexpr double FINGER_GAP_MAX = 0.008; // m a finger may float above it
constexpr double TOE_IN_DEEP = 0.02; // m a toe bone (skin allowed for) may be inside the wall for no more than TOE_IN_FRAMES frames: the grab's first frames, the feet still arriving
constexpr int TOE_IN_FRAMES = 8;
constexpr double PALM_FLOAT_MAX = 0.06; // m a wrist may be over the platform's top while the body comes up (the palm lies 1.8 cm over it: the wrist bone is that far above the skin)
constexpr double TWIST_MIN = 0.1; // rad the torso must have twisted in the shimmy (it is not a rail)
constexpr double BOB_MIN = 0.03; // m the hips must have bounced (high to low)
constexpr int FOOT_STEPS_MIN = 5; // the feet must have stepped this often in the run ...
constexpr double FOOT_SPREAD_MIN = 0.12; // ... with steps of different lengths (longest - shortest, m): no two alike
constexpr int ANTIC_FRAMES_MIN = 10; // frames the arms must have been reaching before the catch (the jump predicts it)
constexpr double ANTIC_WEIGHT_MIN = 0.25; // and how far up the hands' IK must have been at the catch
constexpr double HEAD_MIN = 0.2; // rad the head must have turned toward the reaching hand (third person; none in first person)
constexpr double ADAPT_TIME_MIN = 0.5, ADAPT_TIME_MAX = 2.4; // s a catch's adaptation may take (0.5-1.6 drawn, up to 0.7 more for a hard catch)
constexpr double ADAPT_HAND_PATH = 0.04; // m each hand must travel while the catch adapts (it takes a better hold)
constexpr double ADAPT_FOOT_PATH = 0.04; // m the feet together (they swing and step)
constexpr double ADAPT_BODY_RANGE = 0.03; // m the body's height must change (it relaxes into the hang)
constexpr int FLIPS_MAX = 4; // times one of the pull-up's feedback values may reverse direction
constexpr double KNEE_BACK_MAX = 0.03; // m a knee may sit behind the hip-ankle line (away from the wall the toes face) while hanging: a knee bends the way the toes point
constexpr double SNAP_TURN_MAX = 80.0; // deg a joint of the final pose may turn in one frame in any phase
constexpr double SNAP_MOVE_MAX = 50.0; // cm a joint may move in one frame

} // namespace godot
