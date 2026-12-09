#include "grip_logic_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_float64_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace godot;

namespace {

const double kInf = std::numeric_limits<double>::infinity();

double number(const Dictionary &d, const char *key) {
	return (double)d[String(key)];
}

// Godot's is_equal_approx for floats
bool equal_approx(double a, double b) {
	if (a == b) {
		return true;
	}
	double tolerance = 0.00001 * std::abs(a);
	if (tolerance < 0.00001) {
		tolerance = 0.00001;
	}
	return std::abs(a - b) < tolerance;
}

void read3(const Dictionary &d, const char *key, double *out) {
	const PackedFloat64Array a = d[String(key)];
	for (int i = 0; i < 3; i++) {
		out[i] = a[i];
	}
}

void read3_bool(const Dictionary &d, const char *key, bool *out) {
	const PackedInt32Array a = d[String(key)];
	for (int i = 0; i < 3; i++) {
		out[i] = a[i] != 0;
	}
}

PackedFloat64Array write3(const double *v) {
	PackedFloat64Array a;
	a.push_back(v[0]);
	a.push_back(v[1]);
	a.push_back(v[2]);
	return a;
}

PackedInt32Array write3_bool(const bool *v) {
	PackedInt32Array a;
	a.push_back(v[0] ? 1 : 0);
	a.push_back(v[1] ? 1 : 0);
	a.push_back(v[2] ? 1 : 0);
	return a;
}

} // namespace

void GripLogicNative::_bind_methods() {
	ClassDB::bind_method(D_METHOD("refine_joints", "input"), &GripLogicNative::refine_joints);
	ClassDB::bind_method(D_METHOD("shaft_search_step", "input"), &GripLogicNative::shaft_search_step);
	ClassDB::bind_method(D_METHOD("spread_step", "input"), &GripLogicNative::spread_step);
	ClassDB::bind_method(D_METHOD("thumb_hinge_close", "input"), &GripLogicNative::thumb_hinge_close);
	ClassDB::bind_method(D_METHOD("closure_step", "input"), &GripLogicNative::closure_step);
	ClassDB::bind_method(D_METHOD("thumb_open_sunk", "input"), &GripLogicNative::thumb_open_sunk);
	ClassDB::bind_method(D_METHOD("thumb_out_of_palm", "input"), &GripLogicNative::thumb_out_of_palm);
	ClassDB::bind_method(D_METHOD("thumb_guard_clear", "input"), &GripLogicNative::thumb_guard_clear);
}

Dictionary GripLogicNative::refine_joints(const Dictionary &p_input) const {
	const Dictionary c = p_input["consts"];
	const double press_max = number(c, "REFINE_PRESS_MAX");
	const double press_min = number(c, "REFINE_PRESS_MIN");
	const double fist_clip_end = number(c, "FIST_CLIP_END");
	const double extra_max = number(c, "JOINT_EXTRA_MAX");
	const double extra_max_end = number(c, "JOINT_EXTRA_MAX_END");
	const int refine_frames = (int)number(c, "JOINT_REFINE_FRAMES");
	const double unblock_gap = number(c, "JOINT_UNBLOCK_GAP");
	const int max_reopens = (int)number(c, "JOINT_REOPENS");
	const double limit_room = number(c, "JOINT_LIMIT_ROOM");
	const double cup_from_knuckle = number(c, "CUP_FROM_KNUCKLE") * 3.14159265358979323846 / 180.0;
	double max_flexion[3];
	read3(c, "MAX_FLEXION", max_flexion);

	double near[3], in_palm[3], extra[3], bends[3], flexion[3];
	bool blocked[3];
	read3(p_input, "near", near);
	read3(p_input, "in_palm", in_palm);
	read3(p_input, "extra", extra);
	read3(p_input, "bends", bends);
	read3(p_input, "flexion", flexion);
	read3_bool(p_input, "blocked", blocked);
	int spent = (int)number(p_input, "spent");
	int last_closed = (int)number(p_input, "last_closed");
	double cup = number(p_input, "cup");
	const double cup_max = number(p_input, "cup_max");
	const bool has_cup_kind = cup_max >= 0.0;
	const bool no_cup = (bool)p_input["no_cup"];
	bool cup_blocked = (bool)p_input["cup_blocked"];
	bool cup_last = (bool)p_input["cup_last"];
	int reopens = (int)number(p_input, "reopens");
	const bool under_neighbour = (bool)p_input["under_neighbour"];
	const bool is_middle = (bool)p_input["is_middle"];

	bool set_cup = false, set_cup_blocked = false, set_cup_last = false, set_last_closed = false, set_reopens = false;

	for (int k = 1; k < 3; k++) { // (the palm is in the way too)
		const double depth = in_palm[k];
		if (depth > 0.0 && near[k] != kInf) {
			near[k] = std::min(near[k], -depth - (press_max - fist_clip_end));
		}
	}
	const double step = number(c, "JOINT_EXTRA_STEP") * (1.0 - std::min((double)spent / (double)refine_frames, 1.0)) + 0.002;
	const double big_step = std::max(step, 0.01);
	bool changed = false;
	if (cup > 0.0 && under_neighbour) {
		cup = std::max(cup - 0.05, 0.0);
		cup_blocked = true;
		set_cup = set_cup_blocked = true;
		changed = true;
	}
	for (int k = 0; k < 3; k++) {
		if (near[k] != kInf && near[k] < -press_max) {
			if (k == 0 && cup_last && cup > 0.0) {
				cup = std::max(cup - big_step, 0.0);
				cup_blocked = true;
				set_cup = set_cup_blocked = true;
				changed = true;
				continue;
			}
			int culprit = k;
			if (last_closed >= 0 && last_closed < k && near[last_closed] != kInf && near[last_closed] > -press_min) {
				int giver = -1;
				for (int j = k; j > last_closed; j--) {
					const double bend_after = bends[j] - flexion[j] * big_step;
					const double coupling = j == 2 ? number(c, "JOINT_COUPLING_END") : (is_middle ? number(c, "JOINT_COUPLING_MIDDLE_FINGER") : number(c, "JOINT_COUPLING"));
					if (extra[j] > -extra_max && bend_after >= coupling * bends[j - 1]) {
						giver = j;
						break;
					}
				}
				if (giver >= 0) {
					extra[giver] = std::max(extra[giver] - big_step, -extra_max);
					changed = true;
					continue;
				}
			}
			if (last_closed >= 0 && last_closed <= k && extra[last_closed] > -extra_max) {
				culprit = last_closed;
			} else {
				for (int j = 0; j < k + 1; j++) {
					if (extra[j] > extra[culprit]) {
						culprit = j;
					}
				}
			}
			const double opened = std::max(extra[culprit] - big_step, -extra_max);
			blocked[culprit] = true;
			if (!equal_approx(opened, extra[culprit])) {
				extra[culprit] = opened;
				changed = true;
			}
		}
	}
	bool all_clear = true;
	for (int k = 0; k < 3; k++) {
		if (near[k] == kInf || near[k] <= unblock_gap) {
			all_clear = false;
		}
	}
	if (all_clear && !changed && reopens < max_reopens && (spent >= refine_frames || (blocked[0] && blocked[1] && blocked[2]))) {
		blocked[0] = blocked[1] = blocked[2] = false;
		cup_blocked = false;
		set_cup_blocked = true;
		spent = std::min(spent, refine_frames - 60);
		reopens++;
		set_reopens = true;
	} else if (!changed && near[0] != kInf && near[0] > unblock_gap && blocked[0] && reopens < max_reopens && spent >= refine_frames) {
		blocked[0] = false;
		spent = refine_frames - 60;
		reopens++;
		set_reopens = true;
	}
	if (!changed && spent < refine_frames) {
		for (int k = 0; k < 3; k++) {
			const double bend_after = bends[k] + flexion[k] * step;
			const bool cup_now = k == 0 && has_cup_kind && !no_cup && bend_after > cup_from_knuckle;
			if (near[k] != kInf && near[k] > -press_min && extra[k] < (k == 2 ? extra_max_end : extra_max) && !blocked[k] && bend_after <= max_flexion[k] - limit_room && !(cup_now && cup < cup_max && !cup_blocked)) {
				extra[k] += step;
				last_closed = k;
				set_last_closed = true;
				cup_last = false;
				set_cup_last = true;
				changed = true;
				spent++;
				break;
			}
			if (k == 0 && near[0] != kInf && near[0] > -press_min && has_cup_kind && !no_cup && cup < cup_max && !cup_blocked) {
				cup = std::min(cup + step, cup_max);
				set_cup = true;
				cup_last = true;
				set_cup_last = true;
				last_closed = 0;
				set_last_closed = true;
				changed = true;
				spent++;
				break;
			}
		}
		if (!changed) {
			spent = refine_frames;
		}
	}
	Dictionary out;
	out["near"] = write3(near);
	out["extra"] = write3(extra);
	out["blocked"] = write3_bool(blocked);
	out["spent"] = spent;
	out["last_closed"] = last_closed;
	out["cup"] = cup;
	out["cup_blocked"] = cup_blocked;
	out["cup_last"] = cup_last;
	out["reopens"] = reopens;
	out["changed"] = changed;
	out["has_cup"] = set_cup;
	out["has_cup_blocked"] = set_cup_blocked;
	out["has_cup_last"] = set_cup_last;
	out["has_last_closed"] = set_last_closed;
	out["has_reopens"] = set_reopens;
	return out;
}

Dictionary GripLogicNative::shaft_search_step(const Dictionary &p_input) const {
	const Dictionary c = p_input["consts"];
	const double press_max = number(c, "REFINE_PRESS_MAX");
	const double spread_press = number(c, "SPREAD_PRESS");
	const double clip_thumb = number(c, "FIST_CLIP_THUMB");
	const double thin_min = number(c, "SHAFT_THIN_MIN");
	const double thin_max = number(c, "SHAFT_THIN_MAX");
	const double thin_step = number(c, "SHAFT_THIN_STEP");
	const double resolution = number(c, "SHAFT_THIN_RESOLUTION");
	const double touch = number(c, "SHAFT_TOUCH");
	const double base_step = number(c, "SHAFT_BASE_STEP");
	const int refine_frames = (int)number(c, "THUMB_REFINE_FRAMES");
	double near[3], in_index[3], thumb_palm[3], thin[3], ok[3], hi[3];
	bool settled[3];
	read3(p_input, "near", near);
	read3(p_input, "in_index", in_index);
	read3(p_input, "thumb_palm", thumb_palm);
	read3(p_input, "thin", thin);
	read3(p_input, "ok", ok);
	read3(p_input, "hi", hi);
	read3_bool(p_input, "settled", settled);
	int spent = (int)number(p_input, "thumb_spent");
	int state = 0;
	if (thumb_palm[1] * 0.001 > clip_thumb && thin[0] > -thin_min) {
		thin[0] = std::max(thin[0] - base_step, -thin_min);
		for (int later = 1; later < 3; later++) {
			ok[later] = -thin_min;
			hi[later] = thin_max + 0.001;
			settled[later] = false;
		}
		state = 1;
	} else {
		for (int k = 1; k < 3; k++) {
			if (near[k] == kInf || settled[k]) {
				continue;
			}
			if (near[k] < -press_max || in_index[k] > spread_press || thumb_palm[k] * 0.001 > clip_thumb) {
				hi[k] = std::min(hi[k], thin[k]);
			} else if (near[k] > touch) {
				ok[k] = std::max(ok[k], thin[k]);
			} else {
				settled[k] = true;
				continue;
			}
			if (hi[k] - ok[k] < resolution || spent >= refine_frames) {
				thin[k] = ok[k];
				settled[k] = true;
			} else if (hi[k] > thin_max) {
				thin[k] = std::min(thin[k] + thin_step, thin_max);
				if (thin[k] >= thin_max) {
					ok[k] = thin_max;
					settled[k] = true;
				}
			} else {
				thin[k] = (ok[k] + hi[k]) * 0.5;
			}
			spent++;
			for (int later = k + 1; later < 3; later++) {
				ok[later] = -thin_min;
				hi[later] = thin_max + 0.001;
				settled[later] = false;
			}
			state = 1;
			break;
		}
	}
	Dictionary out;
	out["state"] = state;
	out["thin"] = write3(thin);
	out["ok"] = write3(ok);
	out["hi"] = write3(hi);
	out["settled"] = write3_bool(settled);
	out["thumb_spent"] = spent;
	return out;
}


Dictionary GripLogicNative::spread_step(const Dictionary &p_input) const {
	const Dictionary c = p_input["consts"];
	const double press = number(c, "SPREAD_PRESS");
	const double step = number(c, "SPREAD_STEP");
	const double spread_max = number(c, "SPREAD_MAX");
	const double extra_max = number(c, "JOINT_EXTRA_MAX");
	double index_extra[3], spread_extra[3], cup[3], pair_depths[3];
	bool index_blocked[3];
	read3(p_input, "index_extra", index_extra);
	read3(p_input, "spread_extra", spread_extra);
	read3(p_input, "cup", cup);
	read3(p_input, "pair_depths", pair_depths);
	read3_bool(p_input, "index_blocked", index_blocked);
	const double thumb_depth = number(p_input, "thumb_depth");
	bool index_thumb_blocked = false;
	bool cup_blocked[3] = { false, false, false };
	bool thumb_branch = false;
	if (thumb_depth > press) {
		thumb_branch = true;
		for (int n = 0; n < 2; n++) {
			const int joint = n == 0 ? 2 : 1;
			if (index_extra[joint] > -extra_max) {
				index_extra[joint] = std::max(index_extra[joint] - step * std::min(thumb_depth / press, 10.0), -extra_max);
				index_blocked[joint] = true;
				index_thumb_blocked = true;
				break;
			}
		}
	}
	for (int i = 0; i < 3; i++) { // the movers: Index, Ring, Pinky
		const double depth = pair_depths[i];
		if (depth > press) {
			spread_extra[i] = std::min(spread_extra[i] + step * std::min(depth / press, 3.0), spread_max);
			if (cup[i] > 0.0) {
				cup[i] = std::max(cup[i] - step * std::min(depth / press, 3.0), 0.0);
				cup_blocked[i] = true;
			}
		}
	}
	Dictionary out;
	out["thumb_branch"] = thumb_branch;
	out["index_extra"] = write3(index_extra);
	out["index_blocked"] = write3_bool(index_blocked);
	out["index_thumb_blocked"] = index_thumb_blocked;
	out["spread_extra"] = write3(spread_extra);
	out["cup"] = write3(cup);
	out["cup_blocked"] = write3_bool(cup_blocked);
	return out;
}

Dictionary GripLogicNative::thumb_hinge_close(const Dictionary &p_input) const {
	const Dictionary c = p_input["consts"];
	const double press_min = number(c, "REFINE_PRESS_MIN");
	const double flex_step = number(c, "THUMB_FLEX_STEP");
	const double max_mcp = number(c, "THUMB_BEND_MAX_MCP") * 3.14159265358979323846 / 180.0;
	const double max_ip = number(c, "THUMB_BEND_MAX_IP") * 3.14159265358979323846 / 180.0;
	double near[3];
	read3(p_input, "near", near);
	double flex0 = number(p_input, "flex0");
	double flex1 = number(p_input, "flex1");
	const bool blocked0 = (bool)p_input["blocked0"];
	const bool blocked1 = (bool)p_input["blocked1"];
	int spent = (int)number(p_input, "spent");
	bool changed = false;
	if (near[1] != kInf && near[1] > -press_min && flex0 < max_mcp && !blocked0) {
		flex0 += flex_step;
		spent++;
		changed = true;
	} else if (near[2] != kInf && near[2] > -press_min && flex1 < max_ip && !blocked1) {
		flex1 += flex_step;
		spent++;
		changed = true;
	}
	Dictionary out;
	out["flex0"] = flex0;
	out["flex1"] = flex1;
	out["spent"] = spent;
	out["changed"] = changed;
	return out;
}


Dictionary GripLogicNative::closure_step(const Dictionary &p_input) const {
	const Dictionary c = p_input["consts"];
	const double nearest = number(p_input, "nearest");
	double closure = number(p_input, "closure");
	bool done = false;
	if (nearest < -number(c, "REFINE_PRESS")) { // its skin has pressed in a little, as flesh does: back off and stop
		closure = std::max(closure - number(c, "REFINE_STEP") * number(c, "REFINE_BACK_OFF"), 0.0);
		done = true;
	} else if (closure >= number(c, "REFINE_MAX")) {
		done = true;
	} else {
		closure = std::min(closure + number(c, "REFINE_STEP"), number(c, "REFINE_MAX"));
	}
	Dictionary out;
	out["closure"] = closure;
	out["done"] = done;
	return out;
}


namespace {

struct ThumbState {
	double flex[2];
	bool blocked[2];
	double wrap_angle;
	double swing_share;
	std::vector<double> found;
};

ThumbState read_thumb_state(const Dictionary &p) {
	ThumbState t;
	const PackedFloat64Array flex = p["flex"];
	const PackedInt32Array blocked = p["blocked"];
	t.flex[0] = flex[0];
	t.flex[1] = flex[1];
	t.blocked[0] = blocked[0] != 0;
	t.blocked[1] = blocked[1] != 0;
	t.wrap_angle = number(p, "wrap_angle");
	t.swing_share = number(p, "swing_share");
	const PackedFloat64Array found = p["found"];
	for (int i = 0; i < found.size(); i++) {
		t.found.push_back(found[i]);
	}
	return t;
}

Dictionary write_thumb_state(const ThumbState &t, bool changed) {
	Dictionary out;
	PackedFloat64Array flex;
	flex.push_back(t.flex[0]);
	flex.push_back(t.flex[1]);
	out["flex"] = flex;
	PackedInt32Array blocked;
	blocked.push_back(t.blocked[0] ? 1 : 0);
	blocked.push_back(t.blocked[1] ? 1 : 0);
	out["blocked"] = blocked;
	out["wrap_angle"] = t.wrap_angle;
	out["swing_share"] = t.swing_share;
	PackedFloat64Array found;
	for (size_t i = 0; i < t.found.size(); i++) {
		found.push_back(t.found[i]);
	}
	out["found"] = found;
	out["changed"] = changed;
	return out;
}

bool open_sunk(ThumbState &t, const double *near, double speed, double flex_step, double press_max, double wrap_max) {
	const bool sunk_first = near[1] != kInf && near[1] < -press_max;
	const bool sunk_second = near[2] != kInf && near[2] < -press_max;
	const bool sunk_base = near[0] != kInf && near[0] < -press_max;
	if (!(sunk_first || sunk_second || sunk_base)) {
		return false;
	}
	if (sunk_first && t.flex[0] > 0.0) {
		t.flex[0] = std::max(t.flex[0] - flex_step * speed, 0.0);
		t.blocked[0] = true;
	} else if (sunk_second && t.flex[1] > 0.05) {
		t.flex[1] = std::max(t.flex[1] - flex_step * speed, 0.0);
		t.blocked[1] = true;
	} else if (sunk_second && t.flex[0] > 0.0) {
		t.flex[0] = std::max(t.flex[0] - flex_step * speed, 0.0);
		t.blocked[0] = true;
	} else if (t.wrap_angle < wrap_max) {
		t.wrap_angle = std::min(t.wrap_angle + 3.0 * speed, wrap_max);
	} else if (t.swing_share > 0.0) {
		t.swing_share = std::max(t.swing_share - 0.04 * speed, 0.0);
	} else {
		return false;
	}
	return true;
}

} // namespace

Dictionary GripLogicNative::thumb_open_sunk(const Dictionary &p_input) const {
	const Dictionary c = p_input["consts"];
	ThumbState t = read_thumb_state(p_input);
	double near[3];
	read3(p_input, "near", near);
	const bool changed = open_sunk(t, near, number(p_input, "speed"), number(c, "THUMB_FLEX_STEP"), number(c, "REFINE_PRESS_MAX"), number(c, "THUMB_WRAP_ANGLE_MAX"));
	return write_thumb_state(t, changed);
}

Dictionary GripLogicNative::thumb_out_of_palm(const Dictionary &p_input) const {
	const Dictionary c = p_input["consts"];
	ThumbState t = read_thumb_state(p_input);
	double near[3];
	read3(p_input, "near", near);
	const double deepest = number(p_input, "deepest");
	const double clip_thumb = number(c, "FIST_CLIP_THUMB");
	if (deepest <= clip_thumb) {
		return write_thumb_state(t, false);
	}
	const double step = number(c, "THUMB_FLEX_STEP") * std::min(deepest / clip_thumb, 4.0);
	const double clear_gap = number(c, "THUMB_CLEAR_GAP");
	const bool on_shaft = (bool)p_input["on_shaft"];
	bool changed = true;
	if (t.flex[1] > 0.05) {
		t.flex[1] = std::max(t.flex[1] - step, 0.0);
		t.blocked[1] = true;
	} else if (t.flex[0] > 0.0) {
		t.flex[0] = std::max(t.flex[0] - step, 0.0);
		t.blocked[0] = true;
	} else if (t.swing_share > 0.0 && !on_shaft && (near[1] == kInf || near[1] > clear_gap) && (near[2] == kInf || near[2] > clear_gap)) {
		t.swing_share = std::max(t.swing_share - 0.04 * std::min(deepest / clip_thumb, 4.0), 0.0);
		if (t.found.size() == 4) {
			t.found[1] = std::min(t.found[1], t.swing_share);
		}
	} else {
		changed = false;
	}
	return write_thumb_state(t, changed);
}

Dictionary GripLogicNative::thumb_guard_clear(const Dictionary &p_input) const {
	const Dictionary c = p_input["consts"];
	ThumbState t = read_thumb_state(p_input);
	double near[3];
	read3(p_input, "near", near);
	const double clear_gap = number(c, "THUMB_CLEAR_GAP");
	bool changed = false;
	if (t.found.size() == 4 && (near[1] == kInf || near[1] > clear_gap) && (near[2] == kInf || near[2] > clear_gap)) {
		t.wrap_angle = std::max(t.wrap_angle - 0.5, t.found[0]);
		t.swing_share = std::min(t.swing_share + 0.01, t.found[1]);
		t.flex[0] = std::min(t.flex[0] + 0.01, t.found[2]);
		t.flex[1] = std::min(t.flex[1] + 0.01, t.found[3]);
		changed = true;
	}
	return write_thumb_state(t, changed);
}
