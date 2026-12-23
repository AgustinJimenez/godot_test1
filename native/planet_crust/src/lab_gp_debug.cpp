// LabGeneralPlayground: the diagnostic prints behind environment variables (DBG_*), `--log-steps`, and the picture of a turn seen from above (DBG_TOPDOWN).

#include "lab_gp_common.h"
#include "player_slope_clips_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
using namespace godot::gp;

namespace {
String env(const char *p_name) {
	return OS::get_singleton()->get_environment(p_name);
}

int64_t physics_frames() {
	return Engine::get_singleton()->get_physics_frames();
}
} // namespace

// Prints a STEP line each time a foot lands: the foot (relative to the body) stops moving forward and starts back (a plant), with the time since the previous step
// of either foot, steps per minute that gives, the clip and the ground speed; and a CLIP line whenever the playing clip changes.
void LabGeneralPlayground::log_steps() {
	if (player == nullptr || skeleton() == nullptr || (Object *)body()->get("anim_player") == nullptr) {
		return;
	}
	const double tick = Engine::get_singleton()->get_physics_ticks_per_second();
	const int64_t frame = physics_frames();
	const String clip = Object::cast_to<AnimationPlayer>((Object *)body()->get("anim_player"))->get_current_animation();
	if (clip != String(_step_planted.get("clip", ""))) {
		UtilityFunctions::print(vformat("CLIP t=%.2f z=%.2f %s -> %s gs=%.2f", (double)frame / tick, (double)player->get_global_position().z, _step_planted.get("clip", ""), clip, flat_speed()));
		_step_planted["clip"] = clip;
	}
	for (const char *side_name : { "Left", "Right" }) {
		const String side = side_name;
		const int bone = find_bone(side == "Left" ? "LeftFoot" : "RightFoot");
		if (bone < 0) {
			continue;
		}
		const Vector3 pos = skeleton()->get_global_transform().xform(skeleton()->get_bone_global_pose(bone).origin);
		const double forward = -player->get_global_transform().affine_inverse().xform(pos).z;
		double top = _step_planted.get(side + String("_top"), forward); // extreme in the current direction
		bool rising = _step_planted.get(side + String("_rise"), true);
		_step_planted[side + String("_f")] = forward;
		if (rising) {
			top = std::max(top, forward);
			if (forward < top - 0.04) {
				rising = false;
				if (flat_speed() > 0.3) {
					const double dt = _step_last_frame >= 0 ? (double)(frame - _step_last_frame) / tick : 0.0;
					++_step_count;
					UtilityFunctions::print(vformat("STEP #%d %s t=%.2f z=%.2f dt=%.2fs rate=%.0f/min clip=%s gs=%.2f", _step_count, side, (double)frame / tick,
							(double)player->get_global_position().z, dt, dt > 0.0 ? 60.0 / dt : 0.0, clip.trim_prefix("moves/"), flat_speed()));
					_step_last_frame = frame;
				}
				top = forward;
			}
		} else {
			top = std::min(top, forward);
			if (forward > top + 0.04) {
				rising = true;
				top = forward;
			}
		}
		_step_planted[side + String("_top")] = top;
		_step_planted[side + String("_rise")] = rising;
	}
}

// DBG_SLIP=1: the world speed of a foot the animation holds planted (plant weight 1) along the walking direction; 0 = still, negative = dragged backward.
void LabGeneralPlayground::slip_probe(const String &p_name) {
	const Callable sample = callable_mp(this, &LabGeneralPlayground::slip_sample).bind(p_name);
	if (!skeleton()->is_connected("skeleton_updated", sample)) {
		skeleton()->connect("skeleton_updated", sample);
	}
}

void LabGeneralPlayground::slip_sample(const String &p_name) { // (after the modifiers ran: the pose and the skeleton transform of one moment)
	for (int s = 0; s < 2; ++s) {
		const StringName &side = sides()[s];
		const Dictionary bones = leg(side);
		if (bones.is_empty()) {
			continue;
		}
		const Vector3 world = pub(bones["foot"]).origin;
		const double weight = dbg("debug_plant_weight", side, 1.0);
		const String key = p_name + String(side);
		const double body_z = player->get_global_position().z;
		if (weight >= 0.999 && _walk > 50) {
			if (!_slip_ep.has(key)) {
				_slip_ep[key] = Array::make(world.z, body_z, 0);
			}
			Array episode = _slip_ep[key];
			episode[2] = (int64_t)episode[2] + 1;
		} else if (_slip_ep.has(key)) {
			const Array episode = _slip_ep[key];
			if ((int64_t)episode[2] >= 15) {
				if (!_slip_log.has(key)) {
					_slip_log[key] = Array();
				}
				Array log = _slip_log[key];
				log.append(Array::make(-((double)_slip_prev[key] - (double)episode[0]), -((double)_slip_prev_body.get(key, body_z) - (double)episode[1]), (int64_t)episode[2]));
			}
			_slip_ep.erase(key);
		}
		_slip_prev_body[key] = body_z;
		if (s == 0 && _walk >= 100 && _walk < 190 && env("DBG_SLIP") == "2") {
			const Vector3 animated = dbg("debug_animated_ankle", side, Vector3());
			const Vector3 final_foot = pub(bones["foot"]).origin;
			AnimationPlayer *anim = Object::cast_to<AnimationPlayer>((Object *)body()->get("anim_player"));
			UtilityFunctions::print("DBG_SLIPF ", _walk, vformat(" anim_ankle_z=%.3f final_z=%.3f w=%.2f apos=%.2f v=%.3f stepping=%s body=%.3f", (double)animated.z, (double)final_foot.z, weight,
					anim->get_current_animation_position(), -((double)world.z - (double)_slip_prev.get(key, world.z)) * 60.0, dbg("debug_stepping", side, false), (double)-velocity().z));
		}
		_slip_prev[key] = world.z;
		if (!env("DBG_KNEE").is_empty() && _walk > 40) {
			const Vector3 hip = pub(bones["hip"]).origin;
			const Vector3 knee = pub(bones["knee"]).origin;
			const Vector3 line = pub(bones["foot"]).origin - hip;
			const Vector3 off = (knee - hip) - line * (real_t)((knee - hip).dot(line) / std::max((double)line.length_squared(), 0.0001));
			const double lat = off.dot(player->get_global_transform().basis.get_column(0));
			const double previous = _slip_prev.get(key + String("lat"), lat);
			_slip_prev[key + String("lat")] = lat;
			const double reach = ((Dictionary)dbg("debug_solve", side, Dictionary())).get("reach", 1.0);
			if (Math::abs(lat - previous) > 0.012 || _walk % 15 == 0) {
				UtilityFunctions::print("DBG_KNEE ", p_name, " ", _walk, " ", side, " pf=", physics_frames(), vformat(" lat=%.3f dlat=%+.3f stretch=%.2f w=%.2f", lat, lat - previous, line.length() / reach, weight));
			}
		}
	}
}

void LabGeneralPlayground::slip_report(const String &p_name) {
	for (int s = 0; s < 2; ++s) {
		const Array episodes = _slip_log.get(p_name + String(sides()[s]), Array());
		if (episodes.is_empty()) {
			continue;
		}
		String line;
		for (int i = 0; i < episodes.size(); ++i) {
			const Array episode = episodes[i];
			line += vformat(" [%df foot %+.3f body %+.3f]", (int64_t)episode[2], (double)episode[0], (double)episode[1]);
		}
		UtilityFunctions::print("DBG_SLIP ", p_name, " ", sides()[s], " planted episodes (world z travel forward+ of the foot vs of the body):", line);
	}
}

// DBG_STANCE=1: per slope clip, how fast the planted foot travels in the clip itself (skeleton space) against the ground speed the game walks it at.
void LabGeneralPlayground::probe_stance() {
	Skeleton3D *bones = Object::cast_to<Skeleton3D>((Object *)body()->get("skeleton"));
	AnimationPlayer *anim = Object::cast_to<AnimationPlayer>((Object *)body()->get("anim_player"));
	const int feet[2] = { find_bone("LeftFoot"), find_bone("RightFoot") };
	const int toe = find_bone("LeftToeBase");
	double forward_sign = 1.0;
	for (const char *direction : { "uphill", "downhill" }) {
		const Array angles = PlayerSlopeClips::angles();
		for (int a = 0; a < angles.size(); ++a) {
			const int64_t angle = angles[a];
			const String clip = String("moves/") + String(PlayerSlopeClips::clip_name(direction, angle));
			if (!anim->has_animation(clip)) {
				continue;
			}
			anim->play(clip);
			anim->pause();
			const double length = anim->get_current_animation_length();
			const int steps = 120;
			const double tilt = Math::deg_to_rad((double)angle * (String(direction) == "uphill" ? 1.0 : -1.0));
			PackedFloat64Array pos[2], heights[2];
			for (int i = 0; i <= steps; ++i) {
				anim->seek(length * (double)i / (double)steps, true);
				bones->force_update_all_bone_transforms();
				if (i == 0) {
					forward_sign = Math::sign((double)(bones->get_bone_global_pose(toe).origin.z - bones->get_bone_global_pose(feet[0]).origin.z));
				}
				for (int side = 0; side < 2; ++side) {
					const Vector3 p = bones->get_bone_global_pose(feet[side]).origin;
					const double f = p.z * forward_sign;
					pos[side].append(f);
					heights[side].append((p.y - f * Math::tan(tilt)) * Math::cos(tilt));
				}
			}
			const double dt = length / (double)steps;
			PackedFloat64Array speeds;
			for (int side = 0; side < 2; ++side) {
				double low = (double)INFINITY;
				for (double h : heights[side]) {
					low = std::min(low, h);
				}
				for (int i = 1; i <= steps; ++i) {
					if (heights[side][i] < low + 0.02 && heights[side][i - 1] < low + 0.02) {
						speeds.append(Math::abs(pos[side][i] - pos[side][i - 1]) / dt);
					}
				}
			}
			speeds.sort();
			const double median = speeds.size() > 0 ? speeds[speeds.size() / 2] : -1.0;
			const double reference = PlayerSlopeClips::ref_speed(clip.trim_prefix("moves/"));
			UtilityFunctions::print("DBG_STANCE ", clip.trim_prefix("moves/"), vformat(" stance_foot_speed(median, horizontal)=%.3f n=%d ref_speed=%.3f cap(0.85*ref)=%.3f ratio_stance/ref=%.3f ratio_stance/cap=%.3f",
					median, (int64_t)speeds.size(), reference, reference * 0.85, median / reference, median / (reference * 0.85)));
		}
	}
	anim->stop();
}

// The replay check's per-frame prints (DBG_REPLAY, DBG_FEETPOS, DBG_TURNCLIP, DBG_WALKFEET), before the frame is applied.
void LabGeneralPlayground::debug_step(const Dictionary &p_step, int64_t p_frames_left) {
	CharacterBody3D *character = Object::cast_to<CharacterBody3D>(player);
	const String name = p_step["name"];
	if (!env("DBG_REPLAY").is_empty() && (p_frames_left % env("DBG_REPLAY").to_int() == 0 || p_frames_left == 0)) {
		UtilityFunctions::print("DBG_REPLAY ", _walk, " ", name, " ", p_frames_left, " pos=", player->get_global_position(), " floor=", character->is_on_floor(), " n=", character->get_floor_normal(), " v=", velocity());
	}
	_segment = name;
	const bool turn_or_jump = _segment.begins_with("jt_") || _segment.begins_with("tr_");
	if (!env("DBG_FEETPOS").is_empty() && turn_or_jump) {
		const Vector3 left = pub(leg(sides()[0])["foot"]).origin;
		const Vector3 right = pub(leg(sides()[1])["foot"]).origin;
		AnimationPlayer *anim = Object::cast_to<AnimationPlayer>((Object *)body()->get("anim_player"));
		UtilityFunctions::print("DBG_FEETPOS pf=", physics_frames(), " ", _segment, vformat(" body=(%.2f,%.2f) L=(%.2f,%.2f) R=(%.2f,%.2f) v=%.2f ", (double)player->get_global_position().x, (double)player->get_global_position().z,
				(double)left.x, (double)left.z, (double)right.x, (double)right.z, flat_speed()) + vformat("plantL=%.2f plantR=%.2f floor=%s anim=%s", (double)dbg("debug_plant_weight", sides()[0], -1),
				(double)dbg("debug_plant_weight", sides()[1], -1), character->is_on_floor(), anim->get_current_animation()));
	}
	if (!env("DBG_TURNCLIP").is_empty() && (_segment.begins_with("tc_") || _segment.begins_with("tr_")) && physics_frames() % 6 == 0) {
		const Dictionary map = body()->get("_target_humanoid_map");
		const int hips = skeleton()->find_bone(String(map.get(StringName("Hips"), "Hips")));
		const Vector3 forward = skeleton()->get_bone_global_pose(hips).basis.xform(Vector3(0, 0, 1));
		AnimationPlayer *anim = Object::cast_to<AnimationPlayer>((Object *)body()->get("anim_player"));
		UtilityFunctions::print("DBG_TURNCLIP pf=", physics_frames(), " ", _segment, vformat(" hips_yaw=%.1f", (double)Math::rad_to_deg(Math::atan2(forward.x, forward.z))), " pos=", skeleton()->get_bone_global_pose(hips).origin,
				vformat(" t=%.2f", anim->get_current_animation_position()), " anim=", anim->get_current_animation(), vformat(" body_yaw=%.0f look=%.0f", (double)Math::rad_to_deg(player->get_rotation().y),
						(double)Math::rad_to_deg((double)player->get("_look_yaw"))));
	}
	const bool walking = _segment == "walk_b" || _segment == "walk_ramp3" || _segment.begins_with("jt_") || _segment.ends_with("_up") || _segment.ends_with("_down") || _segment.ends_with("_stop_a") || _segment.ends_with("_stop_b");
	if (!env("DBG_WALKFEET").is_empty() && walking && physics_frames() % std::max<int64_t>(env("DBG_WALKFEET").to_int(), 1) == 0) {
		const Dictionary left = tip_state(sides()[0]);
		const Dictionary right = tip_state(sides()[1]);
		Object *player_body = body();
		UtilityFunctions::print(vformat("DBG_WALKFEET cap=%.2f st=%.2f slope=%.0f v=%.2f pd=%.3f yaw=%.0f pf=", (double)player_body->call("slope_strafe_cap"), (double)player_body->get("_strafe_tilt_time"),
										(double)player_body->get("floor_slope_deg"), flat_speed(), (double)_v2->get("debug_pelvis_drop"), (double)Math::rad_to_deg(player->get_rotation().y)),
				physics_frames(), " ", _segment, " L ", dbg("debug_state", sides()[0], ""), "/", dbg("debug_skip_reason", sides()[0], ""), " clr=", left.get("clearance", Variant()), " gr=", left.get("grounded", Variant()),
				vformat(" plant=%.2f", (double)dbg("debug_plant_weight", sides()[0], -1)), "  R ", dbg("debug_state", sides()[1], ""), "/", dbg("debug_skip_reason", sides()[1], ""), " clr=", right.get("clearance", Variant()),
				" gr=", right.get("grounded", Variant()), vformat(" plant=%.2f", (double)dbg("debug_plant_weight", sides()[1], -1)));
	}
}

// DBG_REL, DBG_TOPDOWN and DBG_TIMELINE, before the frame is graded.
void LabGeneralPlayground::debug_measure_ramp() {
	if (!env("DBG_REL").is_empty()) {
		const int64_t from = env("DBG_REL_FROM").is_empty() ? 285 : env("DBG_REL_FROM").to_int();
		const int64_t to = env("DBG_REL_TO").is_empty() ? 298 : env("DBG_REL_TO").to_int();
		if (physics_frames() >= from && physics_frames() <= to) {
			const StringName side = env("DBG_REL_SIDE").is_empty() ? String("right") : env("DBG_REL_SIDE");
			const Basis final_basis = _v2->get("final_basis");
			const Vector3 correction = final_basis.inverse().xform(pub(leg(side)["foot"]).origin - (Vector3)dbg("debug_animated_ankle", side, Vector3()));
			Object *player_body = body();
			UtilityFunctions::print(vformat("DBG_REL vel=%.2f anim_in=", flat_speed()), player_body->get("_anim_input_smoothed"), " clip=", player_body->get("_current_motion"), " pf=", physics_frames(), " rel=", correction,
					" step=", dbg("debug_stepping", side, false), " state=", dbg("debug_state", side), "/", dbg("debug_skip_reason", side), vformat(" plant=%.2f", (double)dbg("debug_plant_weight", side, -1)), " fault=", pose_fault(side),
					" anim=", dbg("debug_animated_ankle", side), " ground=", dbg("debug_ground", side), " target=", dbg("debug_target", side), " foot=", pub(leg(side)["foot"]).origin, " surf=", dbg("debug_surface", side));
		}
	}
	const bool turning = _segment == "tr_left" || _segment == "tr_hold" || _segment == "tr_right";
	if (!env("DBG_TOPDOWN").is_empty() && turning) {
		sample_topdown();
	}
	if (!env("DBG_TIMELINE").is_empty() && turning) {
		for (int s = 0; s < 2; ++s) {
			const StringName &side = sides()[s];
			const Vector3 foot = pub(leg(side)["foot"]).origin;
			if (_tl_prev.has(side)) {
				UtilityFunctions::print("DBG_TL ", physics_frames(), " ", side, vformat(" d=%.4f", (double)foot.distance_to((Vector3)_tl_prev[side])), " step=", (int64_t)(bool)dbg("debug_stepping", side, false),
						vformat(" yaw=%.0f", (double)Math::rad_to_deg(player->get_rotation().y)), vformat(" plant=%.2f", (double)dbg("debug_plant_weight", side, -1)));
			}
			_tl_prev[side] = foot;
		}
	}
}

void LabGeneralPlayground::sample_topdown() {
	Array sample = Array::make(player->get_global_position().x, player->get_global_position().z, player->get_rotation().y);
	for (int s = 0; s < 2; ++s) {
		const Vector3 foot = pub(leg(sides()[s])["foot"]).origin;
		sample.append(foot.x);
		sample.append(foot.z);
		sample.append((bool)dbg("debug_stepping", sides()[s], false) ? 1 : 0);
	}
	_topdown.append(sample);
}

// DBG_TOPDOWN=<png path>: the turn seen from above: body outline and heading every few frames, each foot's path, start and end of every step ringed.
void LabGeneralPlayground::save_topdown() {
	if (_topdown.is_empty()) {
		return;
	}
	const int size = 900;
	const double per_m = 520.0;
	const Ref<Image> img = Image::create_empty(size, size, false, Image::FORMAT_RGB8);
	img->fill(Color(0.97, 0.97, 0.97));
	const auto value = [this](int p_sample, int p_field) {
		return (double)((Array)_topdown[p_sample])[p_field];
	};
	const Vector2 centre(value(0, 0), value(0, 1));
	const auto to_px = [&](double p_x, double p_z) {
		return Vector2i((int)(size * 0.5 + (p_x - centre.x) * per_m), (int)(size * 0.5 + (p_z - centre.y) * per_m));
	};
	const auto set = [&](int p_x, int p_y, const Color &p_color) {
		if (p_x >= 0 && p_x < size && p_y >= 0 && p_y < size) {
			img->set_pixel(p_x, p_y, p_color);
		}
	};
	const auto disc = [&](const Vector2i &p, int r, const Color &c) {
		for (int dx = -r; dx <= r; ++dx) {
			for (int dy = -r; dy <= r; ++dy) {
				if (dx * dx + dy * dy <= r * r) {
					set(p.x + dx, p.y + dy, c);
				}
			}
		}
	};
	const auto ring = [&](const Vector2i &p, int r, const Color &c) {
		for (int a = 0; a < 360; a += 3) {
			set(p.x + (int)(Math::cos(Math::deg_to_rad((double)a)) * r), p.y + (int)(Math::sin(Math::deg_to_rad((double)a)) * r), c);
		}
	};
	for (int i = 0; i < _topdown.size(); i += 6) { // body heading (faint): where the character faces
		const Vector2i p = to_px(value(i, 0), value(i, 1));
		const double yaw = value(i, 2);
		for (int t = 0; t < 70; ++t) {
			const Vector2 forward(-Math::sin(yaw), -Math::cos(yaw)); // facing -Z at yaw 0
			set(p.x + (int)(forward.x * t), p.y + (int)(forward.y * t), Color(0.82, 0.82, 0.9));
		}
	}
	// per foot: a filled disc where it RESTS (radius grows with the frames it stays: a hold), a line along every move
	for (int side = 0; side < 2; ++side) {
		const Color base = side == 0 ? Color(0.1, 0.35, 0.95) : Color(0.95, 0.15, 0.15);
		int rest_from = 0;
		Vector2i last_px;
		for (int i = 0; i < _topdown.size(); ++i) {
			const double fx = value(i, 3 + side * 3);
			const double fz = value(i, 4 + side * 3);
			const Vector2i px = to_px(fx, fz);
			if (i > 0) {
				const double moved = Vector2(fx - value(i - 1, 3 + side * 3), fz - value(i - 1, 4 + side * 3)).length();
				if (moved > 0.004) { // moving: a line segment
					for (int t = 0; t < 11; ++t) {
						const Vector2 q = Vector2(last_px).lerp(Vector2(px), t / 10.0);
						disc(Vector2i((int)q.x, (int)q.y), 1, base);
					}
					if (i - rest_from > 3) {
						disc(last_px, std::min(6 + (i - rest_from) / 3, 26), base.lightened(0.55)); // the hold that just ended
						ring(last_px, std::min(6 + (i - rest_from) / 3, 26), base);
					}
					rest_from = i;
				}
			}
			last_px = px;
		}
		disc(last_px, 10, base.lightened(0.55));
		ring(last_px, 10, base);
	}
	ring(to_px(centre.x, centre.y), 8, Color(0, 0, 0));
	const String path = env("DBG_TOPDOWN");
	img->save_png(path);
	double closest = (double)INFINITY;
	int64_t closest_at = 0;
	for (int i = 0; i < _topdown.size(); ++i) {
		const double apart = Vector2(value(i, 3) - value(i, 6), value(i, 4) - value(i, 7)).length();
		if (apart < closest) {
			closest = apart;
			closest_at = i;
		}
	}
	// how far each step carries a foot (straight line from where it rested to where it rests next), per foot
	Array lengths;
	for (int side = 0; side < 2; ++side) {
		Vector2 rest;
		bool have_rest = false, moving = false;
		for (int i = 0; i < _topdown.size(); ++i) {
			const Vector2 p(value(i, 3 + side * 3), value(i, 4 + side * 3));
			const double moved = i > 0 ? (double)p.distance_to(Vector2(value(i - 1, 3 + side * 3), value(i - 1, 4 + side * 3))) : 0.0;
			if (moved > 0.004) {
				if (!moving && i > 0) {
					rest = Vector2(value(i - 1, 3 + side * 3), value(i - 1, 4 + side * 3));
					have_rest = true;
				}
				moving = true;
			} else if (moving) {
				if (have_rest && p.distance_to(rest) > 0.03) {
					lengths.append(Math::snapped((double)p.distance_to(rest), 0.01));
				}
				moving = false;
			}
		}
	}
	double total = 0.0;
	for (int i = 0; i < lengths.size(); ++i) {
		total += (double)lengths[i];
	}
	UtilityFunctions::print(vformat("STEP_LENGTHS n=%d mean=%.3f list=%s", (int64_t)lengths.size(), total / std::max((double)lengths.size(), 1.0), lengths));
	UtilityFunctions::print("TOPDOWN saved ", path, " samples=", (int64_t)_topdown.size(), vformat(" feet_closest=%.3f at sample %d", closest, closest_at));
}
