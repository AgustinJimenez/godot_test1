static Array DEBUG_ROLES() { return arr({Variant(StringName("Hips")), Variant(StringName("Spine1")), Variant(StringName("Spine2")), Variant(StringName("Head")), Variant(StringName("LeftArm")), Variant(StringName("RightArm")), Variant(StringName("LeftForeArm")), Variant(StringName("RightForeArm")), Variant(StringName("LeftUpLeg")), Variant(StringName("RightUpLeg")), Variant(StringName("LeftLeg")), Variant(StringName("RightLeg")), Variant(StringName("LeftFoot")), Variant(StringName("RightFoot"))}); }
static Array FINGERS() { return arr({Variant(String("Index")), Variant(String("Middle")), Variant(String("Ring")), Variant(String("Pinky")), Variant(String("Thumb"))}); }
static Dictionary CURL_LIMITS() { return dict({{Variant(String("Index")), arr({Variant(double(1.5)), Variant(double(1.8)), Variant(double(1.2))})}, {Variant(String("Middle")), arr({Variant(double(1.5)), Variant(double(1.8)), Variant(double(1.2))})}, {Variant(String("Ring")), arr({Variant(double(1.5)), Variant(double(1.8)), Variant(double(1.2))})}, {Variant(String("Pinky")), arr({Variant(double(1.5)), Variant(double(1.8)), Variant(double(1.2))})}, {Variant(String("Thumb")), arr({Variant(double(1.0)), Variant(double(1.2)), Variant(double(1.2))})}}); }
static Array MAX_FLEXION() { return arr({Variant(double(1.75)), Variant(double(2.0)), Variant(double(1.66))}); }
static constexpr double GRIP_OPEN = 1.0;
static constexpr double ARM_BACK_MAX = 30.0;
static constexpr double ARM_UP_MAX = 75.0;
static constexpr double ARM_OUT_MAX = 85.0;
static constexpr double ARM_ACROSS_MAX = 30.0;
static constexpr double ARM_WRIST_MAX = 30.0;
static constexpr double ELBOW_FOLLOW = 0.5;
static constexpr double FOREARM_TWIST = 0.5;
static constexpr double GRIP_RATE = 10.0;
static Dictionary FINGER_SPREAD() { return dict({{Variant(String("Index")), Variant(double(0.26))}, {Variant(String("Middle")), Variant(double(0.0))}, {Variant(String("Ring")), Variant(double(0.24))}, {Variant(String("Pinky")), Variant(double(0.5))}}); }
static Dictionary RELAX_FLEXION() { return dict({{Variant(String("Index")), arr({Variant(double(0.28)), Variant(double(0.30)), Variant(double(0.09))})}, {Variant(String("Middle")), arr({Variant(double(0.42)), Variant(double(0.23)), Variant(double(0.16))})}, {Variant(String("Ring")), arr({Variant(double(0.37)), Variant(double(0.24)), Variant(double(0.21))})}, {Variant(String("Pinky")), arr({Variant(double(0.33)), Variant(double(0.35)), Variant(double(0.21))})}, {Variant(String("Thumb")), arr({Variant(double(0.56)), Variant(double(-0.17)), Variant(double(0.0))})}}); }
static Dictionary EMPTY_FIST_FLEXION() { return dict({{Variant(String("Index")), arr({Variant(double(1.57)), Variant(double(1.75)), Variant(double(1.05))})}, {Variant(String("Middle")), arr({Variant(double(1.6)), Variant(double(1.75)), Variant(double(1.05))})}, {Variant(String("Ring")), arr({Variant(double(1.6)), Variant(double(1.75)), Variant(double(1.05))})}, {Variant(String("Pinky")), arr({Variant(double(1.6)), Variant(double(1.7)), Variant(double(1.0))})}, {Variant(String("Thumb")), arr({Variant(double(0.8)), Variant(double(-0.2)), Variant(double(0.2))})}}); }
static Dictionary FIST_FLEXION() { return dict({{Variant(String("Index")), arr({Variant(double(1.45)), Variant(double(1.65)), Variant(double(1.05))})}, {Variant(String("Middle")), arr({Variant(double(1.5)), Variant(double(1.7)), Variant(double(1.1))})}, {Variant(String("Ring")), arr({Variant(double(1.5)), Variant(double(1.7)), Variant(double(1.1))})}, {Variant(String("Pinky")), arr({Variant(double(1.5)), Variant(double(1.65)), Variant(double(1.0))})}, {Variant(String("Thumb")), arr({Variant(double(0.8)), Variant(double(-0.2)), Variant(double(0.2))})}}); }
static Dictionary RELAX_SPREAD() { return dict({{Variant(String("Index")), Variant(double(0.04))}, {Variant(String("Middle")), Variant(double(0.0))}, {Variant(String("Ring")), Variant(double(0.04))}, {Variant(String("Pinky")), Variant(double(0.1))}}); }
static constexpr double PALM_SKIN = 0.018;
static constexpr double COVERAGE_SLICE = 0.008;
static constexpr double PALM_GAP = 0.0045;
static Dictionary PALM_CUP() { return dict({{Variant(String("Ring")), Variant(double(0.3))}, {Variant(String("Pinky")), Variant(double(0.5))}}); }
static constexpr double CUP_FROM_KNUCKLE = 70.0;
static constexpr double METACARPAL_BASE = 0.35;
static constexpr double METACARPAL_SKIN = 1.0;
static constexpr int64_t REFINE_BUDGET_US = 4000;
static constexpr double PALM_SHIFT = 0.02;
static Dictionary FINGER_RADIUS() { return dict({{Variant(String("Index")), Variant(double(0.0115))}, {Variant(String("Middle")), Variant(double(0.0115))}, {Variant(String("Ring")), Variant(double(0.011))}, {Variant(String("Pinky")), Variant(double(0.0095))}, {Variant(String("Thumb")), Variant(double(0.015))}}); }
static constexpr bool CLOSE_LIKE_A_FIST = true;
static constexpr double CLOSE_CONTACT_SHARE = 1.0;
static constexpr double THUMB_WRAP_ANGLE = 65.0;
static constexpr double THUMB_SWING_MAX = 45.0;
static constexpr double THUMB_BEND_MAX_MCP = 60.0;
static constexpr double THUMB_BEND_MAX_IP = 80.0;
static constexpr double THUMB_CLEAR_GAP = 0.002;
static constexpr double THUMB_WRAP_ANGLE_MAX = 75.0;
static Array THUMB_SHAFT_THICKNESS() { return arr({Variant(double(0.024)), Variant(double(0.021)), Variant(double(0.015))}); }
static constexpr double SHAFT_THIN_STEP = 0.0008;
static Array SHAFT_THIN_START() { return arr({Variant(double(0.0)), Variant(double(0.006)), Variant(double(0.006))}); }
static constexpr double SHAFT_TOUCH = 0.0005;
static constexpr double THUMB_ROUND_CLEAR = 0.012;
static constexpr double THUMB_SEARCH_FROM = 0.85;
static constexpr double SHAFT_BASE_STEP = 0.002;
static constexpr int64_t CONTACT_VIEW_AFTER_US = 3000;
static constexpr int64_t SHAFT_FRAME_BUDGET_US = 2500;
static constexpr int64_t SHAFT_STEPS_PER_FRAME = 24;
static constexpr double SHAFT_THIN_RESOLUTION = 0.0006;
static constexpr double SHAFT_THIN_MAX = 0.012;
static constexpr double SHAFT_THIN_MIN = 0.025;
static constexpr double THUMB_SHAFT_AXIAL = 0.45;
static constexpr double THUMB_WRAP_PAST = 0.016;
static constexpr double THUMB_WRAP_MIN_HALF = 0.15;
static constexpr double THUMB_REACH_OPEN = 0.5;
static constexpr double JOINT_EXTRA_STEP = 0.02;
static constexpr int64_t JOINT_REFINE_FRAMES = 400;
static constexpr double JOINT_COUPLING = 0.4;
static constexpr double JOINT_COUPLING_MIDDLE_FINGER = 0.3;
static constexpr double JOINT_COUPLING_END = 0.3;
static constexpr double JOINT_UNBLOCK_GAP = 0.003;
static constexpr int64_t JOINT_REOPENS = 2;
static constexpr double JOINT_EXTRA_MAX_END = 0.9;
static constexpr double JOINT_LIMIT_ROOM = 0.06;
static constexpr double JOINT_EXTRA_MAX = 0.5;
static constexpr double THUMB_FLEX_STEP = 0.03;
static constexpr int64_t THUMB_REFINE_FRAMES = 200;
static constexpr double REFINE_PRESS = 0.0012;
static constexpr double REFINE_PRESS_MIN = 0.0008;
static constexpr double REFINE_PRESS_MAX = 0.0016;
static constexpr int64_t HELD_CHECK_EVERY = 4;
static constexpr double REFINE_STEP = 0.012;
static constexpr double REFINE_BACK_OFF = 3.0;
static constexpr double REFINE_MAX = 0.62;
static constexpr double SINK_BACK_OFF = 0.004;
static constexpr double GRIP_SKIN = 0.0015;
static constexpr double ELBOW_OUT = 0.9;
static constexpr double RELAX_SCALE_DEFAULT = 0.4;
static constexpr double FIST_THUMB_IP_BEND = 70.0;
static constexpr int64_t FIST_THUMB_PULL_PASSES = 12;
static constexpr double FIST_THUMB_PULL_MAX = 0.03;
static constexpr double FIST_THUMB_LAY = 1.2;
static constexpr double FIST_THUMB_LIFT = 0.05;
static constexpr double FIST_THUMB_SWING = 60.0;
static Array SKIN_CLIP_PAIRS() { return arr({arr({Variant(String("Thumb")), Variant(String("Index"))}), arr({Variant(String("Thumb")), Variant(String("Middle"))}), arr({Variant(String("Thumb")), Variant(String("Ring"))}), arr({Variant(String("Thumb")), Variant(String("Palm"))}), arr({Variant(String("Index")), Variant(String("Middle"))}), arr({Variant(String("Middle")), Variant(String("Ring"))}), arr({Variant(String("Ring")), Variant(String("Pinky"))}), arr({Variant(String("Index")), Variant(String("Palm"))}), arr({Variant(String("Middle")), Variant(String("Palm"))}), arr({Variant(String("Ring")), Variant(String("Palm"))}), arr({Variant(String("Pinky")), Variant(String("Palm"))})}); }
static constexpr double SKIN_CLIP_SIDEWAYS = 0.004;
static constexpr double FIST_THUMB_START = 0.6;
static constexpr double FIST_THUMB_PRESS = 0.001;
static constexpr double SPREAD_PRESS = 0.0008;
static constexpr double SPREAD_STEP = 0.02;
static constexpr double SPREAD_MAX = 0.3;
static constexpr int64_t SPREAD_CHECKS = 120;
static constexpr double FIST_THUMB_OFF_MAX = 0.02;
static constexpr double FIST_THUMB_OUT = 0.5;
static constexpr double FIST_THUMB_BOW = 0.015;
static constexpr double FIST_THUMB_BOW_OUT = 3.0;
static constexpr double MESH_INSIDE_CHECK = 0.002;
static constexpr int64_t FIST_CHECK_EVERY = 3;
static constexpr double FIST_CLIP_THUMB = 0.001;
static constexpr double FIST_CLIP_MIDDLE = 0.0015;
static constexpr double FIST_CLIP_END = 0.0015;
static constexpr double FIST_RELIEF_STEP = 0.1;
static Array FIST_RELIEF_MAX() { return arr({Variant(double(0.6)), Variant(double(0.9)), Variant(double(0.9))}); }
static Array THUMB_FIST_FLESH() { return arr({Variant(double(0.013)), Variant(double(0.012)), Variant(double(0.010))}); }
static Vector3 FIST_THUMB_META_AIM() { return Vector3(real_t(1.0), real_t(0.6), real_t(0.5)); }
static constexpr double FIST_THUMB_META_SHARE = 0.5;
static constexpr double FIST_THUMB_ROOM = 1.1;
static constexpr double FIST_THUMB_OVER = 1.0;
static constexpr double CLOSE_LIMIT_KNUCKLE = 0.9;
static constexpr double CLOSE_LIMIT = 1.0;
static Dictionary FINGER_INDEX() { return dict({{Variant(String("Index")), Variant(int64_t(0))}, {Variant(String("Middle")), Variant(int64_t(1))}, {Variant(String("Ring")), Variant(int64_t(2))}, {Variant(String("Pinky")), Variant(int64_t(3))}, {Variant(String("Thumb")), Variant(int64_t(4))}}); }
