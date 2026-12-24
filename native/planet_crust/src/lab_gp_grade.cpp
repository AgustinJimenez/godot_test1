// LabGeneralPlayground: how a walked frame is graded (toe tip, heel, planted and swinging feet, ankle error, sole tilt, clipping).

#include "lab_foot_ik_native.h"
#include "lab_gp_common.h"

#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
using namespace godot::gp;

namespace {
Array stats_of(const Dictionary &p_by_key, const String &p_key, const Array &p_default) {
	return p_by_key.get(p_key, p_default);
}
} // namespace

// Headless checks: grade every walked frame and print the first few events per surface.
void LabGeneralPlayground::grade_tip(const StringName &p_side, const String &p_spot) {
	const Dictionary tip = tip_state(p_side);
	// At rest BOTH feet are on the floor: an idle segment grades every foot ("mid-swing" hid a bug).
	const bool at_rest = _idle_checking && p_spot.begins_with("idle");
	if (tip["clearance"].get_type() == Variant::NIL || !((bool)tip["grounded"] || at_rest)) {
		return;
	}
	const double clearance = tip["clearance"];
	_tip_clip_max = std::max(_tip_clip_max, -clearance);
	_tip_float_max = std::max(_tip_float_max, pitch_animated(p_side) ? 0.0 : clearance);
	Array stats = stats_of(_tip_by_spot, p_spot, Array::make(0.0, 0.0, 0, 0));
	stats[0] = std::max((double)stats[0], -clearance);
	stats[1] = std::max((double)stats[1], clearance);
	stats[2] = (int64_t)stats[2] + (clearance < -TIP_CLIP_TOLERANCE ? 1 : 0);
	stats[3] = (int64_t)stats[3] + (clearance > TIP_FLOAT_TOLERANCE ? 1 : 0);
	_tip_by_spot[p_spot] = stats;
	String kind = tip["event"];
	if (kind.is_empty() && at_rest) {
		kind = clearance < -TIP_CLIP_TOLERANCE ? "TIP_CLIP" : ((clearance > TIP_FLOAT_TOLERANCE && !pitch_animated(p_side)) ? "TIP_FLOAT" : "");
	}
	if (kind == "TIP_CLIP") {
		++_tip_clip_events;
	} else if (kind == "TIP_FLOAT" && !pitch_animated(p_side)) {
		++_tip_float_events;
	}
	if (kind == "TIP_FLOAT" && pitch_animated(p_side)) {
		kind = ""; // the clip's own heel-strike / rock-back pitch with the heel down: not a float (and not counted above), so not printed either
	}
	if (!kind.is_empty() && (int64_t)_tip_events_printed.get(p_spot, 0) < (_spot_loop ? 100000 : TIP_EVENT_LIMIT)) {
		_tip_events_printed[p_spot] = (int64_t)_tip_events_printed.get(p_spot, 0) + 1;
		UtilityFunctions::print(vformat("%s frame=%d spot=%s side=%s clearance=%+.3f surface=%s state=%s skip=%s", kind, (int64_t)Engine::get_singleton()->get_physics_frames(),
				p_spot, p_side, clearance, dbg("debug_surface", p_side, ""), dbg("debug_state", p_side, ""), dbg("debug_skip_reason", p_side, "")));
	}
}

// `--look-sides`: how high the lowest point of a swinging foot got over the ground (info: how far the foot is lifted in a step).
void LabGeneralPlayground::grade_lift(const StringName &p_side) {
	if (_walk < LOOK_SETTLE || !((double)dbg("debug_plant_weight", p_side, 1.0) <= 0.3 || (bool)dbg("debug_stepping", p_side, false)) || flat_speed() < 0.15) {
		return;
	}
	const Variant tip = tip_state(p_side)["clearance"];
	const Variant heel = heel_clearance(p_side);
	if (tip.get_type() == Variant::NIL || heel.get_type() == Variant::NIL) {
		return;
	}
	_lift_max[_segment] = std::max((double)_lift_max.get(_segment, 0.0), std::min((double)tip, (double)heel + 0.01));
}

// How far a foot that is planted hangs over the surface, toe tip and heel, per segment.
void LabGeneralPlayground::grade_planted(const StringName &p_side) {
	grade_lift(p_side);
	if (_walk < LOOK_SETTLE || (double)dbg("debug_plant_weight", p_side, 0.0) < LOOK_PLANTED_MIN) {
		return;
	}
	double worst = -(double)INFINITY;
	const Variant tip = tip_state(p_side)["clearance"];
	if (tip.get_type() != Variant::NIL) {
		worst = tip;
	}
	const Variant heel = heel_clearance(p_side);
	if (heel.get_type() != Variant::NIL) { // a planted heel reads ~-1 cm; a foot touches when its toe OR its heel is down
		worst = worst == -(double)INFINITY ? (double)heel + 0.01 : std::min(worst, (double)heel + 0.01);
	}
	if (worst == -(double)INFINITY) {
		return;
	}
	Array stats = stats_of(_look_stats, _segment, Array::make(0.0, 0, 0));
	stats[0] = std::max((double)stats[0], worst);
	stats[1] = (int64_t)stats[1] + (worst > LOOK_PLANTED_LIMIT ? 1 : 0);
	stats[2] = (int64_t)stats[2] + 1;
	_look_stats[_segment] = stats;
}

// The heel is graded like the toe tip; a planted heel reads ~-1 cm (HEEL_CLIP_TOLERANCE).
void LabGeneralPlayground::grade_heel(const StringName &p_side, const String &p_spot) {
	const Variant measured = heel_clearance(p_side);
	if (measured.get_type() == Variant::NIL) {
		return;
	}
	const bool at_rest = _idle_checking && p_spot.begins_with("idle");
	if (!((bool)tip_state(p_side)["grounded"] || at_rest)) {
		return;
	}
	const double clearance = measured;
	// A foot that is leaving the ground (the plant weight fading) pivots on its toe and the heel rises 10-15 cm: that is the push-off, not a float.
	const bool toeing_off = (double)dbg("debug_plant_weight", p_side, 1.0) < HEEL_PUSH_OFF_PLANT;
	_tip_clip_max = std::max(_tip_clip_max, -clearance);
	_tip_float_max = std::max(_tip_float_max, (pitch_animated(p_side) || toeing_off) ? 0.0 : clearance);
	Array stats = stats_of(_tip_by_spot, p_spot, Array::make(0.0, 0.0, 0, 0));
	stats[0] = std::max((double)stats[0], -clearance);
	stats[1] = std::max((double)stats[1], clearance);
	String kind;
	if (clearance < -HEEL_CLIP_TOLERANCE) {
		kind = "HEEL_CLIP";
		++_tip_clip_events;
		stats[2] = (int64_t)stats[2] + 1;
	} else if (clearance > TIP_FLOAT_TOLERANCE && !pitch_animated(p_side) && !toeing_off) {
		kind = "HEEL_FLOAT";
		++_tip_float_events;
		stats[3] = (int64_t)stats[3] + 1;
	}
	_tip_by_spot[p_spot] = stats;
	const String key = String("heel_") + p_spot;
	if (!kind.is_empty() && (int64_t)_tip_events_printed.get(key, 0) < (_spot_loop ? 100000 : TIP_EVENT_LIMIT)) {
		_tip_events_printed[key] = (int64_t)_tip_events_printed.get(key, 0) + 1;
		UtilityFunctions::print(vformat("%s frame=%d spot=%s side=%s clearance=%+.3f state=%s skip=%s", kind, (int64_t)Engine::get_singleton()->get_physics_frames(), p_spot,
				p_side, clearance, dbg("debug_state", p_side, ""), dbg("debug_skip_reason", p_side, "")));
	}
}

String LabGeneralPlayground::tip_summary() const {
	return vformat("tip_clip_max=%.3f tip_float_max=%.3f tip_clip_frames=%d tip_float_frames=%d ", _tip_clip_max, _tip_float_max, _tip_clip_events, _tip_float_events) +
			vformat("pelvis_excess=%.3f drift_excess=%.3f", _pelvis_excess, _drift_excess);
}

double LabGeneralPlayground::pose_fault(const StringName &p_side) const {
	return lab_foot_ik::pose_fault(Object::cast_to<FootIKV2Modifier>(_v2), p_side);
}

// Largest single-frame foot movement per surface (a snap shows even when every pose is clean).
void LabGeneralPlayground::track_foot_step(const StringName &p_side, const String &p_spot, const Vector3 &p_foot) {
	_pose_faults += pose_fault(p_side) > 0.0 ? 1 : 0;
	const Variant previous = _prev_foot.get(p_side, Variant());
	_prev_foot[p_side] = p_foot;
	if (previous.get_type() == Variant::NIL || _walk <= 2) {
		return;
	}
	const double step = p_foot.distance_to((Vector3)previous);
	if (step > _worst_step) {
		_worst_step = step;
		_worst_step_spot = vformat("%s_%s", p_side, p_spot);
	}
}

// Per-frame grade for both feet: ankle error, sole tilt and toe / heel clipping.
void LabGeneralPlayground::measure(const String &p_name) {
	for (int s = 0; s < 2; ++s) {
		const StringName &side = sides()[s];
		const Dictionary bones = leg(side);
		if (bones.is_empty()) {
			continue;
		}
		grade_tip(side, p_name);
		track_foot_step(side, p_name, pub(bones["foot"]).origin);
		// Grade against the surface the modifier ACTUALLY sampled, not a second restated ray cast.
		if (!((Dictionary)_v2->get("debug_target")).has(side) || (bool)dbg("debug_stepping", side, false)) {
			continue; // skipped by design (mid-swing / out of reach) or walking a step
		}
		const Transform3D foot = pub(bones["foot"]);
		const Vector3 ground = dbg("debug_ground", side, foot.origin);
		// Grade a foot that is down (animation OR result), so a bad correction is still measured.
		const double ankle_height = _v2->get("ankle_height");
		const double expected_y = ground.y + ankle_height;
		const Variant animated = dbg("debug_animated_ankle", side, Vector2());
		const double animated_y = animated.get_type() == Variant::VECTOR3 ? ((Vector3)animated).y : ((Vector2)animated).y;
		if (Math::abs(foot.origin.y - expected_y) > 0.05 && Math::abs(animated_y - expected_y) > 0.05) {
			continue;
		}
		// Authoritative values from the modifier itself: recomputing these in world space disagreed with its own skeleton-space result.
		const Dictionary solved = dbg("debug_solve", side, Dictionary());
		// A clamped foot is short of its floor by design, and a foot the animation is lifting (plant weight < 1) is only partly pulled to its floor.
		const bool faded = (double)dbg("debug_plant_weight", side, 1.0) < PLANT_GRADED_MIN;
		const double ankle_error = ((bool)solved.get("clamped", false) || faded || solved.has("eased")) ? 0.0 : Math::abs((double)solved.get("residual", 999.0));
		if (ankle_error > _worst_ankle) {
			_worst_ankle = ankle_error;
			_worst_ankle_spot = p_name;
		}
		const Vector3 sole = foot.basis.xform((Vector3)bones["sole_local"]).normalized();
		// The sole is laid on the surface at the plant weight too, so a fading foot is partly tilted.
		const double tilt = (faded || pitch_animated(side)) ? 0.0 : Math::abs((double)((Dictionary)dbg("debug_align", side, Dictionary())).get("after_deg", 999.0));
		if (tilt > _worst_tilt) {
			_worst_tilt = tilt;
			_worst_tilt_spot = p_name;
		}
		// The sole's contact points: the ankle and the toe, projected onto the sole plane.
		const Transform3D toe = pub(bones["toe"]);
		for (const Vector3 &point : { foot.origin - sole * (real_t)ankle_height, toe.origin + sole * (real_t)(double)bones["toe_depth"] }) {
			const double under = ground_height_under(point);
			if (Math::is_nan(under)) {
				continue;
			}
			const double clip = under - point.y;
			if (clip > _worst_clip) {
				_worst_clip = clip;
				_worst_clip_spot = p_name;
			}
		}
	}
}

double LabGeneralPlayground::ground_height_under(const Vector3 &p_point) const {
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	if (space == nullptr) {
		return (double)NAN;
	}
	const Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(p_point + Vector3(0, 0.5, 0), p_point - Vector3(0, 0.3, 0), (uint32_t)(int64_t)_v2->get("ground_mask"));
	query->set_exclude(TypedArray<RID>(Array::make(Object::cast_to<CollisionObject3D>(player)->get_rid())));
	const Dictionary hit = space->intersect_ray(query);
	return hit.is_empty() ? (double)NAN : (double)((Vector3)hit["position"]).y;
}

// A flat floor leaves the foot pitch to the animation (heel strike, toe-off): the toe or heel is then legitimately off the floor, and only clipping is graded.
bool LabGeneralPlayground::pitch_animated(const StringName &p_side) const {
	// (a swing foot raised over a LOWER tread for the riser ahead is above it on purpose: no float)
	return String(((Dictionary)dbg("debug_align", p_side, Dictionary())).get("reason", "")) == "animated" || (double)dbg("debug_look_lift", p_side, 0.0) > 0.01;
}
