// LabGeneralPlayground: the per-frame ticks, the recording cameras, the numbers of the overlay and the contact markers (native: LabFootProbe).

#include "lab_foot_ik_native.h"
#include "lab_foot_probe_native.h"
#include "lab_gp_common.h"
#include "lab_ik_tune_panel_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_map.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
using namespace godot::gp;

void LabGeneralPlayground::_process(double p_delta) {
	if (_finished || _probe == nullptr) {
		return;
	}
	_probe->set_replaying(LabIkTunePanel::is_replaying());
	_probe->capture();
	_probe->update_markers();
	update_side_cam();
}

void LabGeneralPlayground::_physics_process(double p_delta) {
	if (Engine::get_singleton()->get_physics_frames() % 10 == 0) {
		update_station_activity();
	}
	if (_step_log) {
		log_steps();
	}
	if (_finished) {
		return;
	}
	if (_ramp_checking) {
		run_ramp_check();
		return;
	}
	if (_checking) {
		run_check();
	}
}

// --cam-side (for recordings that someone, or a video model, must judge): a camera at the character's side, close and a little above, that follows its position but
// does not turn with it, so the feet and the surface under them are seen. Switches the lab's own cameras off.
void LabGeneralPlayground::update_side_cam() {
	const PackedStringArray args = user_args();
	const bool edge_cam = args.has("--cam-edge") || args.has("--cam-edge-flip"); // (an edge: seen from in front and above, on the side of the drop)
	const bool feet_cam = args.has("--cam-feet") || args.has("--cam-feet-flip"); // (the feet: close and low at the side, its height follows the floor smoothly)
	if (!(args.has("--cam-side") || args.has("--cam-side-flip") || edge_cam || feet_cam) || player == nullptr) {
		return;
	}
	if (feet_cam && !_probe->has_markers() && _v2 != nullptr) {
		build_toe_spheres(); // tip, heel and the two sole edges of each foot, green = on the surface, red = off it
	}
	const Transform3D body_at = player->get_global_transform();
	const Vector3 position = player->get_global_position();
	if (_side_cam == nullptr) {
		_side_cam = memnew(Camera3D);
		_side_cam->set_fov(feet_cam ? 40.0 : (edge_cam ? 50.0 : 45.0));
		add_child(_side_cam);
		_side_cam_y = position.y;
		const Vector3 basis_x = body_at.basis.get_column(0).normalized();
		if (feet_cam) {
			_side_cam_offset = basis_x * (args.has("--cam-feet-flip") ? -1.0f : 1.0f);
		} else if (edge_cam) {
			_side_cam_offset = basis_x * (args.has("--cam-edge-flip") ? -2.4f : 2.4f) - body_at.basis.get_column(2).normalized() * 1.8f + Vector3(0.0, 0.9, 0.0);
		} else {
			_side_cam_offset = basis_x * (args.has("--cam-side-flip") ? -3.3f : 3.3f) + Vector3(0.0, 0.8, 0.0);
		}
		_side_cam->make_current();
	}
	Vector3 target = position + Vector3(0.0, edge_cam ? 0.35 : 0.8, 0.0);
	Vector3 look_at_point;
	bool has_look_at = false;
	const bool tuning = args.has("--ik-tune");
	const int64_t follow = tuning ? LabIkTunePanel::get_follow() : 0;
	if (feet_cam) {
		_side_cam_y = Math::lerp(_side_cam_y, (double)position.y, 0.08);
		target = Vector3(position.x, _side_cam_y + 0.15, position.z);
		if (follow > 0) { // (the tuning lab's camera toggle: look at one foot, the left or the right)
			const int foot_bone = find_bone(follow == 1 ? "LeftFoot" : "RightFoot");
			if (foot_bone >= 0) {
				const Vector3 foot_pos = pub(foot_bone).origin;
				const int toe_bone = find_bone(follow == 1 ? "LeftToeBase" : "RightToeBase");
				Vector3 goal = foot_pos; // (the middle of the shoe: between the ankle bone and the ball of the foot, at the height of the sole)
				if (toe_bone >= 0) {
					goal = foot_pos.lerp(pub(toe_bone).origin, 0.6) - Vector3(0.0, 0.02, 0.0);
				}
				_follow_pos = _has_follow_pos ? _follow_pos.lerp(goal, 0.35) : goal;
				_has_follow_pos = true;
				target = Vector3(_follow_pos.x, target.y, _follow_pos.z); // (stays at the floor-following height, so it never ends up inside a step)
				look_at_point = _follow_pos;
				has_look_at = true;
			}
		} else {
			_has_follow_pos = false;
		}
	}
	Vector3 cam_offset = _side_cam_offset;
	if (tuning) { // (drag the mouse to orbit the feet, wheel to zoom)
		cam_offset = (cam_offset * (real_t)LabIkTunePanel::get_orbit_zoom()).rotated(Vector3(0, 1, 0), LabIkTunePanel::get_orbit_yaw());
		cam_offset = cam_offset.rotated(cam_offset.cross(Vector3(0, 1, 0)).normalized(), LabIkTunePanel::get_orbit_pitch());
	}
	_side_cam->set_global_position(target + cam_offset);
	_side_cam->look_at(has_look_at ? look_at_point : target, Vector3(0, 1, 0));
	// What the recording must show: the clip, the speed, the pelvis height, the slope and the keys held.
	const int hips_bone = find_bone("Hips");
	const double hips_h = hips_bone >= 0 ? (double)(pub(hips_bone).origin.y - player->get_global_position().y) : 0.0;
	String keys;
	for (const char *action : { "sprint", "jump", "crouch" }) {
		if (InputMap::get_singleton()->has_action(action) && Input::get_singleton()->is_action_pressed(action)) {
			keys += String(" ") + String(action).to_upper();
		}
	}
	const Vector3 local_v = player->get_global_transform().basis.inverse().xform(velocity());
	String overlay;
	if (feet_cam && _v2 != nullptr) {
		const double root_dy = player->get_global_position().y - _overlay_prev_y;
		_overlay_prev_y = player->get_global_position().y;
		Object *stairs = player->get("_stair_controller");
		overlay = vformat("\nroot dy %+.1f cm/frame | climbing %s | hover %.3f m | cam snap %.3f m", root_dy * 100.0, (bool)stairs->call("is_climbing") ? "YES" : "no",
				(double)player->get("_stair_hover_offset_y"), (double)stairs->get("camera_snap_y"));
		for (int i = 0; i < 2; ++i) {
			overlay += String("\n") + foot_overlay_line(sides()[i]);
		}
	}
	CharacterBody3D *character = Object::cast_to<CharacterBody3D>(player);
	AnimationPlayer *anim = Object::cast_to<AnimationPlayer>((Object *)body()->get("anim_player"));
	LabSession::get().detail = vformat("f%d clip %s | speed %.1f (fwd %+.1f side %+.1f) m/s | hips %.2f m | floor %.0f deg | keys:%s",
			(int64_t)Engine::get_singleton()->get_physics_frames(), String(anim->get_current_animation()).get_file(), flat_speed(), (double)-local_v.z, (double)local_v.x, hips_h,
			character->is_on_floor() ? (double)Math::rad_to_deg(character->get_floor_normal().angle_to(Vector3(0, 1, 0))) : -1.0, keys.is_empty() ? String(" -") : keys) + overlay;
}

// One foot's numbers for the recording's overlay (--cam-feet): how far the sole, the toe tip and the heel are from the surface (CLIP below -1 cm, FLOAT above 3 cm
// on a planted foot), the IK's plant weight, toe lift and state, and the leg's angles from the live joints.
String LabGeneralPlayground::foot_overlay_line(const StringName &p_side) {
	const Dictionary bones = leg(p_side);
	if (bones.is_empty()) {
		return p_side;
	}
	const Vector3 hip = pub(bones["hip"]).origin;
	const Vector3 knee = pub(bones["knee"]).origin;
	const Vector3 foot = pub(bones["foot"]).origin;
	const double knee_deg = Math::rad_to_deg((hip - knee).angle_to(foot - knee)); // 180 = straight
	const Dictionary tip = tip_state(p_side);
	Variant tip_c = tip["clearance"];
	Variant heel_c = heel_clearance(p_side);
	if (tip_c.get_type() != Variant::NIL) {
		tip_c = rel(p_side, "tip", tip_c); // (the overlay reads against the flat-standing reference: 0 = resting on the surface)
	}
	if (heel_c.get_type() != Variant::NIL) {
		heel_c = rel(p_side, "heel", heel_c);
	}
	const Vector3 target = dbg("debug_target", p_side, foot);
	const Vector3 normal = dbg("debug_ground_normal", p_side, Vector3(0, 1, 0));
	const double ankle_height = _v2->get("ankle_height");
	const double sole_c = pub(bones["foot"]).origin.y - ankle_height - (target - normal * (real_t)ankle_height).y;
	const double plant = dbg("debug_plant_weight", p_side, 1.0);
	const Array edges = edge_points(p_side);
	double edge_a = edge_clearance(edges[0]);
	double edge_b = edge_clearance(edges[1]);
	if (!Math::is_nan(edge_a)) {
		edge_a = rel(p_side, "edge0", edge_a);
	}
	if (!Math::is_nan(edge_b)) {
		edge_b = rel(p_side, "edge1", edge_b);
	}
	double low = std::min(tip_c.get_type() != Variant::NIL ? (double)tip_c : 9.0, heel_c.get_type() != Variant::NIL ? (double)heel_c : 9.0);
	const double mesh_c = mesh_clearance(p_side); // (the lowest real shoe vertex over the surface under it)
	if (!Math::is_nan(mesh_c)) {
		low = std::min(low, mesh_c);
	}
	for (double edge_c : { edge_a, edge_b }) {
		if (!Math::is_nan(edge_c)) {
			low = std::min(low, edge_c);
		}
	}
	// CLIP: a marker more than 1 cm into the surface. FLOAT: every marker with a surface under it is more than 3 cm above it and the IK still counts the foot as
	// down (plant weight 0.5 or more). AIR: the same with the foot let go.
	const char *tag = low < -0.01 ? "CLIP" : ((low >= 9.0 || low <= 0.03) ? "ok" : (plant >= 0.5 ? "FLOAT" : "AIR"));
	const String line = vformat("%s %-5s tip %s heel %s sides %s %s sole %+.3f ray %.3f | plant %.2f toe_lift %.3f | knee %.0f deg | foot above root %+.3f | %s",
			p_side == StringName("left") ? "L(blue)" : "R(orange)", tag, tip_c.get_type() != Variant::NIL ? vformat("%+.3f", (double)tip_c) : String("  --  "),
			heel_c.get_type() != Variant::NIL ? vformat("%+.3f", (double)heel_c) : String("  --  "), !Math::is_nan(edge_a) ? vformat("%+.3f", edge_a) : String(" -- "),
			!Math::is_nan(edge_b) ? vformat("%+.3f", edge_b) : String(" -- "), sole_c, _probe->mid_ray_distance(p_side), plant, (double)dbg("debug_toe_lift", p_side, 0.0), knee_deg,
			foot.y - _overlay_prev_y, dbg("debug_state", p_side, "").stringify());
	return line + (!Math::is_nan(mesh_c) ? vformat(" | mesh %+.3f", mesh_c) : String());
}

// World transform of a bone as published by the modifier at the end of its last pass.
Transform3D LabGeneralPlayground::pub(int64_t p_bone) {
	_probe->set_replaying(LabIkTunePanel::is_replaying()); // (a recording of the ik-tune lab is shown: the skeleton holds the recorded pose)
	return _probe->pub(p_bone);
}

// Sphere on each toe tip (toe bone + a margin forward). Interactive only.
void LabGeneralPlayground::build_toe_spheres() {
	_probe->build_markers();
}

void LabGeneralPlayground::update_toe_spheres() {
	_probe->set_replaying(LabIkTunePanel::is_replaying());
	_probe->update_markers();
}

Ref<Resource> LabGeneralPlayground::get_sole_lines() const { return _probe->get_sole_lines(); }
Ref<Resource> LabGeneralPlayground::get_sole_line_material() const { return _probe->get_sole_line_material(); }
Ref<Resource> LabGeneralPlayground::get_tip_material_touch() const { return _probe->get_tip_material_touch(); }
Ref<Resource> LabGeneralPlayground::get_tip_material_air() const { return _probe->get_tip_material_air(); }
Dictionary LabGeneralPlayground::get_side_material() const { return _probe->get_side_material(); }
double LabGeneralPlayground::rel(const StringName &p_side, const String &p_key, double p_raw) const { return _probe->rel(p_side, p_key, p_raw); }
Array LabGeneralPlayground::edge_points(const StringName &p_side) const { return _probe->edge_points(p_side); }
double LabGeneralPlayground::edge_clearance(const Vector3 &p_point) const { return _probe->edge_clearance(p_point); }
double LabGeneralPlayground::mesh_clearance(const StringName &p_side) const { return _probe->mesh_clearance(p_side); }
Variant LabGeneralPlayground::heel_clearance(const StringName &p_side) const { return _probe->heel_clearance(p_side); }
Dictionary LabGeneralPlayground::tip_state(const StringName &p_side) const { return _probe->tip_state(p_side); }
