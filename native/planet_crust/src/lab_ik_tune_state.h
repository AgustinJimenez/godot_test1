#pragma once

// What the tuning panel keeps across the scene reloads of a seek, and its knobs.

#include "lab_ik_tune_panel_native.h"

#include <godot_cpp/variant/string.hpp>

namespace godot {
namespace ik_tune {

const double TOP_EDGE_Z = -2.3; // the stairs' top edge is at z -2.1: the run ends when the character has walked off it (it would fall to the floor and keep going)
const int SETTLE_FRAMES = 60; // after a seek arrives, the cloth alone keeps stepping this many frames with the body frozen (seeking at a low frame rate leaves it behind)
const int MIN_TICK = 45; // (before ~42 the character is still dropping and the cloth unsettled: those ticks are not shown)
const int SEEK_BOOST = 1; // (1 = off: a faster seek gave the cloth big steps and detached it)
const int SEEK_TAIL = 40;
const int REC_PAD = 30; // a seek runs fast up to this many ticks short of its target, then one tick per frame to the target so that the last ticks are recorded

struct Knob {
	const char *name, *label;
	double initial, min, max, step; // (initial: what the native code uses when nothing is set)
};
const int KNOB_COUNT = 10;
extern const Knob KNOBS[KNOB_COUNT];

struct State {
	double orbit_yaw = 0.0; // the feet camera's orbit
	double orbit_pitch = -0.05; // the camera starts low, about 10 cm over the floor, looking slightly up at the feet
	double orbit_zoom = 1.9; // far enough to see both shoes and the steps
	uint64_t cover_id = 0, cover_label_id = 0, cover_picture_id = 0; // the cover under the root window
	Dictionary rec; // tick -> what the scene looked like at the end of that tick; cleared when a knob changes
	Dictionary values; // knob name -> value
	String after_seek; // "play" / "step": what was pressed while the view showed a stale recording, run once the scene is back at that tick
	bool replaying = false; // the view shows a recording
	int64_t follow = 0; // camera target: 0 = both feet, 1 = left foot, 2 = right foot
	double slow = 24.0; // playing speed: 1/slow of real time
	int64_t target_tick = -1; // set by a scrub: the restarted scene runs fast to this tick and pauses
	bool paused_at_end = true;
	int64_t goto_started_ms = 0;
	bool is_paused = false; // the tree is paused
	int64_t total_ticks = 302; // the slider's range: grows with the run, and is the run's real length once the walk has ended
	bool selftest_back = false;
};
State &state();
void release_state(); // the kept Dictionaries go back to the engine while it is still alive

} // namespace ik_tune
} // namespace godot
