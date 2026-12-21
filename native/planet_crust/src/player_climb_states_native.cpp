// PlayerClimb's movement states besides the ledge hang: vault, cover, zipline, rope swing, monkey bars, pole, slide and wall run (see player_climb_native.h).

#include "player_climb_native.h"

#include "climb_overhead_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
inline double smoothstep_d(double a, double b, double x) {
	if (a == b) {
		return x < a ? 0.0 : 1.0;
	}
	const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
	return t * t * (3.0 - 2.0 * t);
}
inline double move_toward_d(double from, double to, double delta) {
	return std::abs(to - from) <= delta ? to : from + (to > from ? delta : -delta);
}
inline double fposmod_d(double x, double y) {
	double r = std::fmod(x, y);
	if (r < 0.0) {
		r += y;
	}
	return r;
}
Input *inp() {
	return Input::get_singleton();
}
inline bool is_null_variant(const Variant &v) {
	return v.get_type() == Variant::NIL || (v.get_type() == Variant::OBJECT && Object::cast_to<Object>(v) == nullptr);
}
} // namespace

// ---------------------------------------------------------------- vault

bool PlayerClimb::try_vault() {
	CharacterBody3D *p = pl();
	Object *st = _states;
	if (!st || !vault_enabled || _cooldown > 0.0 || !p->is_on_floor() || body_obj() == nullptr) {
		return false;
	}
	const Vector3 v = p->get_velocity();
	const Vector3 flat(v.x, 0.0, v.z);
	if (flat.length() < VAULT_MIN_SPEED) {
		return false;
	}
	if (!(inp()->is_action_pressed("sprint") || inp()->is_action_just_pressed("jump"))) {
		return false;
	}
	Array a;
	a.push_back(p->get_world_3d());
	a.push_back(p->get_global_position());
	a.push_back(flat.normalized());
	a.push_back((int64_t)p->get_collision_mask());
	a.push_back(exclude());
	Variant r = probe_call("find_vault", a);
	Dictionary found = r.get_type() == Variant::DICTIONARY ? Dictionary(r) : Dictionary();
	if (found.is_empty()) {
		return false;
	}
	Vector3 to_face = Vector3(found["point"]) - p->get_global_position();
	to_face.y = 0.0;
	if (to_face.length() > VAULT_START_DISTANCE) { // (still too far from it)
		return false;
	}
	_vault = found;
	_vault_from = p->get_global_position();
	_vault_speed = flat.length();
	st->call("vault_begin", p->get_global_position(), found["land"], found["normal"], found["top"], found["depth"], flat.length(), VAULT_BASE_TIME, VAULT_CLEARANCE);
	_vault_len = st->call("vault_length");
	_vault_clip = (double(found["top"]) - p->get_global_position().y < 0.95) ? "gvhmr_HY_VaultLow_s0" : "gvhmr_HY_VaultWaist_s0";
	if (!(_generated_ok && has_move_clip(String(_vault_clip)))) {
		_vault_clip = StringName();
	}
	if (_vault_clip != StringName()) {
		play_move(String(_vault_clip), 0.1, 2.5 / _vault_len * 0.6);
	}
	state = VAULT;
	vaults_made += 1;
	p->set_velocity(Vector3());
	return true;
}

void PlayerClimb::vault_step(double p_delta) {
	Object *st = _states;
	Dictionary r = st->call("vault_step", p_delta); // (the arc over the obstacle: native)
	pl()->set_global_position(r["position"]);
	face(r["facing"], p_delta);
	if (bool(r["done"])) {
		end_vault(r["velocity"]);
	}
}

void PlayerClimb::end_vault(const Vector3 &p_velocity) {
	state = FREE;
	_cooldown = 0.25;
	_vault = Dictionary();
	pl()->set_velocity(p_velocity);
	if (clips_ok) {
		_clip = StringName();
		exit_blend(400);
	}
}

// ---------------------------------------------------------------- cover

bool PlayerClimb::try_cover() {
	CharacterBody3D *p = pl();
	Object *st = _states;
	if (!st || !cover_enabled || _cooldown > 0.0 || !p->is_on_floor() || body_obj() == nullptr || !inp()->is_action_just_pressed("crouch")) {
		return false;
	}
	const Vector3 facing = -p->get_global_transform().basis.get_column(2);
	Array a;
	a.push_back(p->get_world_3d());
	a.push_back(p->get_global_position());
	a.push_back(facing);
	a.push_back((int64_t)p->get_collision_mask());
	a.push_back(exclude());
	Variant r = probe_call("find_cover", a);
	Dictionary found = r.get_type() == Variant::DICTIONARY ? Dictionary(r) : Dictionary();
	if (found.is_empty()) {
		return false;
	}
	_cover = found;
	Object *bal = balance;
	_cover_ledge = bal != nullptr && bool(bal->get("balancing")); // (on a narrow ledge: it stays standing, close to the wall it was, facing it)
	double distance = COVER_DISTANCE;
	if (_cover_ledge) {
		distance = std::clamp(double(std::abs((p->get_global_position() - Vector3(found["point"])).dot(Vector3(found["normal"])))), LEDGE_WALK_MIN_DISTANCE, COVER_DISTANCE);
		ledge_walks += 1;
	}
	st->call("cover_begin", found["normal"], COVER_SPEED, distance);
	player_obj()->set("_crouched", !_cover_ledge);
	_cover_peeking = false;
	p->set_velocity(Vector3());
	state = COVER;
	covers_taken += 1;
	return true;
}

void PlayerClimb::cover_step(double p_delta) {
	CharacterBody3D *p = pl();
	Object *po = player_obj();
	Object *st = _states;
	const Vector3 normal = _cover["normal"];
	const Vector2 input = input_vector();
	// the wall's face now: from the body toward it (-normal): the engine's ray, the rest is native
	const Vector3 mid = p->get_global_position() + Vector3(0, 1, 0) * 0.8;
	PhysicsDirectSpaceState3D *space = p->get_world_3d()->get_direct_space_state();
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(mid, mid - normal * 1.2, p->get_collision_mask(), exclude());
	Dictionary hit = space->intersect_ray(query);
	const bool found = !hit.is_empty() && std::abs(Vector3(hit["normal"]).y) <= 0.3;
	const double gap = found ? (Vector3(hit["position"]) - mid).dot(-normal) : 0.0;
	const Vector2 asked = _cover_ledge ? Vector2(-input.x, 0.0) : input; // (facing the wall, the body's right is the other way along it; and stepping back is no way out of a ledge)
	Dictionary r = st->call("cover_step", p_delta, asked, found, gap, found ? Variant(hit["normal"]) : Variant(Vector3()), inp()->is_action_just_pressed("crouch"), inp()->is_action_just_pressed("jump"));
	if (!found) {
		end_cover(Vector3()); // (the wall ended under the body)
		return;
	}
	const Vector3 hn = hit["normal"];
	_cover["normal"] = Vector3(hn.x, 0.0, hn.z).normalized();
	p->set_velocity(r["velocity"]);
	p->move_and_slide();
	const bool peek = !_cover_ledge && is_null_variant(po->call("firearm_out")) && inp()->is_action_pressed("aim"); // (pop up over the wall to look and aim, duck back down when the key is let go)
	if (peek && !_cover_peeking) {
		cover_peeks += 1;
	}
	_cover_peeking = peek;
	po->set("_crouched", !(peek || _cover_ledge));
	face(_cover_ledge ? -Vector3(r["facing"]) : Vector3(r["facing"]), p_delta);
	po->call("_update_capsule", p_delta);
	body_obj()->call("update_motion", !(peek || _cover_ledge), false, r["speed"], false, true, 0.0, p_delta, false, Vector2(input.x, 0.0));
	if (bool(r["done"])) {
		end_cover(r["exit_velocity"]);
	}
}

void PlayerClimb::end_cover(const Vector3 &p_push) {
	_cover_ledge = false;
	_cover_peeking = false;
	state = FREE;
	_cooldown = 0.2;
	_cover = Dictionary();
	player_obj()->set("_crouched", false);
	pl()->set_velocity(p_push);
	if (clips_ok) {
		_clip = StringName();
		exit_blend(200);
	}
}

// ---------------------------------------------------------------- lines overhead: zipline, bars, rope swing

// The lines of a group in the level: [the nodes, their start points, their end points].
Array PlayerClimb::lines_in(const StringName &p_group) {
	Array nodes;
	PackedVector3Array starts;
	PackedVector3Array ends;
	Node *pn = Object::cast_to<Node>(player_obj());
	TypedArray<Node> list = pn->get_tree()->get_nodes_in_group(p_group);
	for (int i = 0; i < list.size(); i++) {
		Object *line = list[i];
		if (line && line->has_method("start_point") && line->has_method("end_point")) {
			nodes.push_back(line);
			starts.push_back(line->call("start_point"));
			ends.push_back(line->call("end_point"));
		}
	}
	Array out;
	out.push_back(nodes);
	out.push_back(starts);
	out.push_back(ends);
	return out;
}

void PlayerClimb::fit_overhead(const Vector3 &p_line_point) {
	Object *h = get_hands();
	Dictionary shoulders = h ? Dictionary(h->get("shoulders")) : Dictionary();
	const bool has = h != nullptr && shoulders.has(StringName("left")) && shoulders.has(StringName("right"));
	Object *o = _overhead;
	pl()->set_global_position(o->call("fit_line", p_line_point, pl()->get_global_position(), has, has ? Variant(shoulders[StringName("left")]) : Variant(Vector3()), has ? Variant(shoulders[StringName("right")]) : Variant(Vector3()), h ? double(h->call("arm_reach")) : 0.5));
}

void PlayerClimb::begin_overhead() {
	Object *o = _overhead;
	o->call("begin", ZIP_HANDS_HEIGHT);
}

void PlayerClimb::grip_overhead(const Vector3 &p_upper, const Vector3 &p_lower) {
	Object *h = get_hands();
	if (!h) {
		return;
	}
	h->set("targets", ClimbOverheadNative::line_wrists(p_upper, p_lower, h->call("palm_length")));
	h->set("weight", 1.0);
	h->set("foot_weight", 0.0);
	Dictionary ft = h->get("foot_targets");
	ft.clear();
	h->set("hinge", false);
	h->set("lean", 0.0);
	h->set("turn_step", 0.5);
	h->set("elbow_step", 0.05);
}

bool PlayerClimb::try_zipline() {
	CharacterBody3D *p = pl();
	Object *st = _states;
	if (!st || !zipline_enabled || _cooldown > 0.0 || body_obj() == nullptr || !inp()->is_action_just_pressed("jump")) {
		return false;
	}
	Array lines = lines_in("zipline");
	Dictionary found = ClimbOverheadNative::nearest_line(lines[1], lines[2], p->get_global_position() + Vector3(0, 1, 0) * ZIP_HANDS_HEIGHT, ZIP_GRAB_RADIUS, 0.95); // (the far end of the line is cut off: not taken within 5 % of it)
	if (found.is_empty()) {
		return false;
	}
	Object *best_line = ((Array)lines[0])[int(found["index"])];
	_zip_from = best_line->call("start_point");
	_zip_to = best_line->call("end_point");
	_zip_t = double(found["t"]);
	_zip_speed = std::max(double(p->get_velocity().dot((_zip_to - _zip_from).normalized())), 1.0);
	begin_overhead();
	st->call("zip_begin", _zip_from, _zip_to, _zip_t, _zip_speed, ZIP_ACCEL, ZIP_MAX_SPEED, ZIP_HANDS_HEIGHT);
	const String clip = (_generated_ok && has_move_clip("gvhmr_HY_ZipHang_s3")) ? "gvhmr_HY_ZipHang_s3" : "gvhmr_HY_HangIdleA_s0"; // (a body hanging from a cable by both hands, swaying)
	if (_generated_ok && has_move_clip(clip)) {
		play_move(clip, 0.15, 1.0);
	}
	state = ZIP;
	ziplines_ridden += 1;
	p->set_velocity(Vector3());
	return true;
}

void PlayerClimb::zip_step(double p_delta) {
	CharacterBody3D *p = pl();
	Object *st = _states;
	Dictionary r = st->call("zip_step", p_delta, inp()->is_action_just_pressed("jump"));
	p->set_global_position(r["position"]);
	face(r["facing"], p_delta);
	const Vector3 along = (_zip_to - _zip_from).normalized();
	const Vector3 zip_hands = p->get_global_position() + Vector3(0, 1, 0) * ZIP_HANDS_HEIGHT;
	fit_overhead(zip_hands);
	grip_overhead(zip_hands + along * 0.12, zip_hands - along * 0.12); // (both hands on the line, one a little ahead)
	if (bool(r["done"])) {
		end_zip(r["velocity"]);
	}
}

void PlayerClimb::end_zip(const Vector3 &p_velocity) {
	state = FREE;
	_fade_out = get_hands() != nullptr && _ik_blend > 0.0; // (the hands let go of the line over the IK fade)
	_cooldown = 0.5;
	pl()->set_velocity(p_velocity);
	if (clips_ok) {
		_clip = StringName();
		exit_blend(300);
	}
}

bool PlayerClimb::try_swing() {
	CharacterBody3D *p = pl();
	Object *st = _states;
	if (!st || !swing_enabled || _cooldown > 0.0 || body_obj() == nullptr || !inp()->is_action_just_pressed("jump")) {
		return false;
	}
	const Vector3 hands_at = p->get_global_position() + Vector3(0, 1, 0) * ZIP_HANDS_HEIGHT;
	Object *best = nullptr;
	Dictionary best_near;
	double best_d = SWING_GRAB_RADIUS;
	Node *pn = Object::cast_to<Node>(player_obj());
	TypedArray<Node> ropes = pn->get_tree()->get_nodes_in_group("rope_swing");
	for (int i = 0; i < ropes.size(); i++) {
		Object *rope = ropes[i];
		if (!rope || !rope->has_method("nearest_point")) {
			continue;
		}
		Dictionary near = rope->call("nearest_point", hands_at);
		if (double(near["distance"]) < best_d) {
			best_d = near["distance"];
			best_near = near;
			best = rope;
		}
	}
	if (!best) {
		return false;
	}
	Node3D *best3 = Object::cast_to<Node3D>(best);
	const Vector3 grab = best_near["position"]; // (it takes hold where its hands are on the rope: the pendulum is as long as the rope above that point)
	const double pendulum = std::max(double(grab.distance_to(best3->get_global_position())), 1.2); // (as short as the native state's minimum)
	const Vector3 v = p->get_velocity();
	const Vector3 flat_velocity(v.x, 0.0, v.z);
	_swing_axis = flat_velocity.length() > 0.5 ? flat_velocity.normalized() : -p->get_global_transform().basis.get_column(2);
	st->call("swing_begin", best3->get_global_position(), pendulum, grab, v, _swing_axis, p->get_gravity().length(), ZIP_HANDS_HEIGHT, 1.2, std::max(double(best->get("length")) - 0.6, pendulum));
	set_swing_rope(best);
	_swing_pin = int(best_near["index"]);
	swing_length = 0.0; // (a swing starts from nothing: not the last one's length, phase or climbing)
	_swing_phase = 0.0;
	_swing_climb_amount = 0.0;
	swing_climbing = false;
	begin_overhead();
	state = SWING;
	swings_made += 1;
	swing_peak = 0.0;
	_swing_amplitude = 0.0;
	_swing_pose = false;
	_bar_clip = StringName();
	p->set_velocity(Vector3());
	return true;
}

void PlayerClimb::swing_step(double p_delta) {
	CharacterBody3D *p = pl();
	Object *st = _states;
	const Vector2 input = input_vector();
	const bool pumping = inp()->is_action_pressed("sprint"); // (sprint + forward / back pushes the swing; forward / back alone climb up / down the rope)
	Dictionary r = st->call("swing_step", p_delta, pumping ? -input.y : 0.0, pumping ? 0.0 : -input.y, inp()->is_action_just_pressed("jump"), inp()->is_action_just_pressed("crouch"));
	swing_climbing = !pumping && std::abs(input.y) > 0.1;
	Object *rope = get_swing_rope_obj();
	if (rope) {
		_swing_pin = int(rope->call("index_for", double(r["length"])));
	}
	p->set_global_position(r["position"]);
	face(r["facing"], p_delta);
	swing_theta = r["theta"];
	_swing_length_before = swing_length > 0.0 ? swing_length : double(r["length"]);
	swing_length = r["length"];
	swing_peak = std::max(swing_peak, std::abs(swing_theta));
	rope = get_swing_rope_obj();
	if (rope) {
		const Vector3 swing_hands = p->get_global_position() + Vector3(0, 1, 0) * ZIP_HANDS_HEIGHT;
		fit_overhead(swing_hands);
		rope->call("pin", _swing_pin, swing_hands); // (the rope's node at the hands goes with them; the part below hangs free)
		const Vector3 up_the_rope = (Object::cast_to<Node3D>(rope)->get_global_position() - swing_hands).normalized();
		_swing_phase += (_swing_length_before - swing_length) / 0.35; // (one hand-over-hand cycle every 0.35 m of rope)
		_swing_climb_amount = move_toward_d(_swing_climb_amount, swing_climbing ? 1.0 : 0.0, p_delta * 6.0);
		const double wave = std::sin(Math_TAU * _swing_phase) * 0.13 * _swing_climb_amount;
		grip_overhead(swing_hands + up_the_rope * (0.22 + wave), swing_hands - up_the_rope * wave); // (one hand over the other on the rope; climbing, they take turns reaching up)
	}
	if (_generated_ok) {
		_swing_amplitude = std::max(std::abs(swing_theta), _swing_amplitude - p_delta * 0.5); // (how much of a swing there is, falling away when it dies down)
		if (_swing_amplitude > 0.35) { // (a swing: the swing pose; back to the calm hang only when it has all but stopped)
			_swing_pose = true;
		} else if (_swing_amplitude < 0.2) {
			_swing_pose = false;
		}
		StringName clip = _swing_pose ? StringName("gvhmr_HY_RopeSwing_s2") : StringName("gvhmr_HY_ZipHang_s3");
		if (!has_move_clip(String(clip))) {
			clip = "gvhmr_HY_ZipHang_s3";
		}
		if (clip != _bar_clip && has_move_clip(String(clip))) {
			_bar_clip = clip;
			play_move(String(clip), 0.2, 1.0);
		}
	}
	if (bool(r["done"])) {
		end_bar(r["velocity"]);
	}
}

bool PlayerClimb::try_bar() {
	CharacterBody3D *p = pl();
	Object *st = _states;
	if (!st || !bars_enabled || _cooldown > 0.0 || body_obj() == nullptr || !inp()->is_action_just_pressed("jump")) {
		return false;
	}
	Array lines = lines_in("monkey_bars");
	Dictionary found = ClimbOverheadNative::nearest_line(lines[1], lines[2], p->get_global_position() + Vector3(0, 1, 0) * ZIP_HANDS_HEIGHT, ZIP_GRAB_RADIUS, 1.0);
	if (found.is_empty()) {
		return false;
	}
	Object *best_line = ((Array)lines[0])[int(found["index"])];
	begin_overhead();
	st->call("bar_begin", best_line->call("start_point"), best_line->call("end_point"), double(found["t"]), BAR_SPEED, ZIP_HANDS_HEIGHT, -p->get_global_transform().basis.get_column(2));
	_bar_clip = StringName();
	state = BAR;
	bars_grabbed += 1;
	p->set_velocity(Vector3());
	return true;
}

void PlayerClimb::bar_step(double p_delta) {
	CharacterBody3D *p = pl();
	Object *st = _states;
	const Vector2 input = input_vector();
	Dictionary r = st->call("bar_step", p_delta, -input.y, inp()->is_action_just_pressed("jump"), inp()->is_action_just_pressed("crouch"));
	p->set_global_position(r["position"]);
	face(r["facing"], p_delta);
	const Vector3 bar_hands = p->get_global_position() + Vector3(0, 1, 0) * ZIP_HANDS_HEIGHT;
	fit_overhead(bar_hands);
	const Vector3 bar_way = r["facing"];
	grip_overhead(bar_hands + bar_way * 0.16, bar_hands - bar_way * 0.16);
	if (_generated_ok) {
		const StringName clip("gvhmr_HY_ZipHang_s3"); // (the generated monkey bars clip tilted the body nearly flat while moving: the cable hang does for both, the hands are overhead)
		if (clip != _bar_clip && has_move_clip(String(clip))) {
			_bar_clip = clip;
			play_move(String(clip), 0.2, 1.0);
		}
	}
	if (bool(r["done"])) {
		end_bar(r["velocity"]);
	}
}

void PlayerClimb::end_bar(const Vector3 &p_velocity) {
	release_swing();
	state = FREE;
	_fade_out = get_hands() != nullptr && _ik_blend > 0.0; // (the hands let go of the line over the IK fade)
	_cooldown = 0.5;
	pl()->set_velocity(p_velocity);
	if (clips_ok) {
		_clip = StringName();
		exit_blend(300);
	}
}

// ---------------------------------------------------------------- pole

bool PlayerClimb::try_pole() {
	CharacterBody3D *p = pl();
	Object *st = _states;
	if (!st || !pole_enabled || _cooldown > 0.0 || body_obj() == nullptr) {
		return false;
	}
	const bool grounded = p->is_on_floor();
	if (!(grounded ? inp()->is_action_just_pressed("jump") : (p->get_velocity().y < 4.0 && inp()->is_action_pressed("jump")))) {
		return false;
	}
	const Vector3 facing = -p->get_global_transform().basis.get_column(2);
	Array a;
	a.push_back(p->get_world_3d());
	a.push_back(p->get_global_position());
	a.push_back(facing);
	a.push_back((int64_t)p->get_collision_mask());
	a.push_back(exclude());
	Variant r = probe_call("find_pole", a);
	Dictionary found = r.get_type() == Variant::DICTIONARY ? Dictionary(r) : Dictionary();
	if (found.is_empty() || double(found["top"]) - double(found["bottom"]) < 1.8) {
		return false;
	}
	_pole = found;
	const Vector3 n = found["normal"];
	_pole_angle = std::atan2(n.x, n.z);
	_pole_out = Vector3(std::sin(_pole_angle), 0.0, std::cos(_pole_angle));
	_pole_y = std::clamp(double(p->get_global_position().y), double(found["bottom"]) - 1.0, double(found["top"]) - POLE_BODY_TOP);
	_pole_moving = 0.0;
	st->call("pole_begin", found["axis"], found["radius"], found["top"], found["bottom"], _pole_angle, _pole_y, POLE_UP_SPEED, POLE_DOWN_SPEED, POLE_TURN_SPEED, POLE_OFFSET, POLE_BODY_TOP, POLE_JUMP_OUT, POLE_JUMP_UP);
	_pole_clip = "gvhmr_HY_PoleUp_s0"; // (a rope too: the generated rope clip collapses the hips, so the wrists could not stay on a thin rope; the hands are on it by IK either way)
	if (!(_generated_ok && has_move_clip(String(_pole_clip)))) {
		_pole_clip = StringName();
	}
	_pole_misses = 0;
	begin_overhead();
	state = POLE;
	poles_made += 1;
	p->set_velocity(Vector3());
	return true;
}

// Fits the body sideways to the pole: its posed shoulders at arm's reach from the pole's surface.
void PlayerClimb::fit_pole(const Vector3 &p_axis, double p_radius) {
	Object *h = get_hands();
	Dictionary shoulders = h ? Dictionary(h->get("shoulders")) : Dictionary();
	const bool has = h != nullptr && shoulders.has(StringName("left")) && shoulders.has(StringName("right"));
	Object *o = _overhead;
	pl()->set_global_position(o->call("fit_pole", p_axis, _pole_out, p_radius, pl()->get_global_position(), has, has ? Variant(shoulders[StringName("left")]) : Variant(Vector3()), has ? Variant(shoulders[StringName("right")]) : Variant(Vector3()), h ? double(h->call("arm_reach")) : 0.5));
}

// The hands on the pole: one a little above the other, each wrist on its side of the pole's surface facing the body.
void PlayerClimb::grip_pole(const Vector3 &p_axis, double p_radius) {
	Object *h = get_hands();
	if (!h) {
		return;
	}
	h->set("targets", ClimbOverheadNative::pole_wrists(p_axis, pl()->get_global_position().y, _pole_out, p_radius));
	h->set("weight", 1.0);
	h->set("foot_weight", 0.0);
	Dictionary ft = h->get("foot_targets");
	ft.clear();
	h->set("hinge", false);
	h->set("lean", 0.0);
	h->set("turn_step", 0.5);
	h->set("elbow_step", 0.05);
}

void PlayerClimb::pole_step(double p_delta) {
	CharacterBody3D *p = pl();
	Object *st = _states;
	const Vector2 input = input_vector();
	const Vector3 axis = _pole["axis"];
	const double radius = _pole["radius"];
	_pole_probe -= p_delta;
	if (_pole_probe <= 0.0) { // (the pole's ends are looked for again as the body climbs: the first look only sees a few metres of it)
		_pole_probe = 0.2;
		Array a;
		a.push_back(p->get_world_3d());
		a.push_back(Vector3(axis.x, _pole_y, axis.z) + _pole_out * (radius + 0.5));
		a.push_back(-_pole_out);
		a.push_back((int64_t)p->get_collision_mask());
		a.push_back(exclude());
		Variant rr = probe_call("find_pole", a);
		Dictionary again = rr.get_type() == Variant::DICTIONARY ? Dictionary(rr) : Dictionary();
		if (!again.is_empty()) {
			_pole_misses = 0;
			_pole["top"] = std::max(double(_pole["top"]), double(again["top"]));
			_pole["bottom"] = std::min(double(_pole["bottom"]), double(again["bottom"]));
			st->call("pole_set_ends", _pole["top"], _pole["bottom"]);
		} else if (_pole_y > double(_pole["bottom"]) + 1.0) {
			_pole_misses += 1;
			if (_pole_misses >= 3) { // (nothing there three looks running: the top of the pole is at the hands)
				_pole["top"] = _pole_y + POLE_BODY_TOP - 0.3;
				st->call("pole_set_ends", _pole["top"], _pole["bottom"]);
			}
		}
	}
	Dictionary r = st->call("pole_step", p_delta, input, inp()->is_action_just_pressed("jump"), inp()->is_action_just_pressed("crouch"));
	_pole_y = r["y"];
	_pole_out = -Vector3(r["facing"]);
	const double vertical = r["vertical"];
	p->set_global_position(r["position"]);
	face(r["facing"], p_delta);
	fit_pole(axis, radius);
	grip_pole(axis, radius);
	if (_pole_clip != StringName()) {
		Object *ap = anim_obj();
		const String clip = String("moves/") + String(_pole_clip);
		if (String(ap->get("current_animation")) != clip) {
			ap->call("play", clip, 0.15, 0.0);
		}
		ap->set("speed_scale", 1.0);
		Ref<Animation> anim = ap->call("get_animation", clip);
		if (anim.is_valid() && std::abs(vertical) > 0.05) {
			const double len = anim->get_length();
			_pole_phase = fposmod_d(_pole_phase + vertical * p_delta * 1.2, len * 2.0); // (back and forth through the clip: its loop would pop the body's height)
			ap->call("seek", _pole_phase < len ? _pole_phase : len * 2.0 - _pole_phase, true);
		}
	}
	if (bool(r["done"])) {
		end_pole(r["velocity"]);
	}
}

void PlayerClimb::end_pole(const Vector3 &p_velocity) {
	state = FREE;
	_fade_out = get_hands() != nullptr && _ik_blend > 0.0; // (the hands let go of the pole over the IK fade)
	_cooldown = 0.4;
	_pole = Dictionary();
	pl()->set_velocity(p_velocity);
	if (clips_ok) {
		_clip = StringName();
		exit_blend(300);
	}
}

// ---------------------------------------------------------------- slide

bool PlayerClimb::try_slide() {
	CharacterBody3D *p = pl();
	Object *st = _states;
	if (!st || !slide_enabled || _cooldown > 0.0 || !p->is_on_floor() || body_obj() == nullptr) {
		return false;
	}
	if (!(inp()->is_action_just_pressed("crouch") && inp()->is_action_pressed("sprint"))) {
		return false;
	}
	const Vector3 v = p->get_velocity();
	const Vector3 flat(v.x, 0.0, v.z);
	if (flat.length() < SLIDE_MIN_SPEED) {
		return false;
	}
	_slide_dir = flat.normalized();
	st->call("slide_begin", _slide_dir, flat.length(), SLIDE_TIME);
	player_obj()->set("_crouched", true);
	String clip = "gvhmr_HY_SlideLow_s2"; // (lying on the back, feet first: the picked variant; the first slide clip is the fallback)
	if (_generated_ok && !has_move_clip(clip)) {
		clip = "gvhmr_HY_SlideFeet_s0";
	}
	if (_generated_ok && has_move_clip(clip)) {
		play_move(clip, SLIDE_BLEND_IN, 1.0);
	}
	state = SLIDE;
	slides_made += 1;
	return true;
}

void PlayerClimb::slide_step(double p_delta) {
	CharacterBody3D *p = pl();
	Object *st = _states;
	Object *po = player_obj();
	Dictionary r = st->call("slide_step", p_delta); // (the speed falling to a stop: native)
	Vector3 vel = p->get_velocity();
	const Vector3 rv = r["velocity"];
	vel.x = rv.x;
	vel.z = rv.z;
	if (!p->is_on_floor()) {
		vel += p->get_gravity() * p_delta;
	}
	p->set_velocity(vel);
	p->move_and_slide();
	po->call("_update_capsule", p_delta);
	face(_slide_dir, p_delta);
	const bool jump = inp()->is_action_just_pressed("jump");
	const Vector3 nv = p->get_velocity();
	const double flat = Vector3(nv.x, 0.0, nv.z).length();
	if (bool(st->call("slide_done", flat, p->is_on_floor(), jump))) {
		state = FREE;
		_cooldown = 0.15;
		po->set("_crouched", false);
		if (jump) {
			Vector3 jv = p->get_velocity();
			jv.y = po->get("jump_velocity");
			p->set_velocity(jv);
		}
		if (clips_ok) {
			_clip = StringName();
			exit_blend(400, true, SLIDE_BLEND_OUT); // (from lying to running: slowly, over most of a second; set after the window, which resets it to the default)
		}
	}
}

// ---------------------------------------------------------------- wall run

bool PlayerClimb::try_wall_run(double p_delta) {
	CharacterBody3D *p = pl();
	Object *st = _states;
	_wr_cool = std::max(_wr_cool - p_delta, 0.0);
	if (!st || !wall_run_enabled || _wr_cool > 0.0 || _cooldown > 0.0 || p->is_on_floor() || body_obj() == nullptr) {
		return false;
	}
	const Vector3 v = p->get_velocity();
	const Vector3 flat(v.x, 0.0, v.z);
	if (flat.length() < WALLRUN_MIN_SPEED || !inp()->is_action_pressed("sprint") || v.y < -3.0) {
		return false;
	}
	Array a;
	a.push_back(p->get_world_3d());
	a.push_back(p->get_global_position());
	a.push_back(flat.normalized());
	a.push_back((int64_t)p->get_collision_mask());
	a.push_back(exclude());
	Variant r = probe_call("find_run_wall", a);
	Dictionary found = r.get_type() == Variant::DICTIONARY ? Dictionary(r) : Dictionary();
	if (found.is_empty() || double(found["ahead"]) < 0.5) {
		return false;
	}
	_wr_normal = found["normal"];
	_wr_side = found["side"];
	_wr_dir = (flat - _wr_normal * flat.dot(_wr_normal)).normalized(); // (along the wall)
	_wr_speed = std::max(double(flat.length()), WALLRUN_MIN_SPEED);
	_wr_vy = std::max(double(v.y), WALLRUN_RISE);
	_wr_t = 0.0;
	st->call("wallrun_begin", _wr_dir, _wr_speed, _wr_vy, _wr_normal, WALLRUN_TIME, WALLRUN_SINK, WALLRUN_DISTANCE, WALLRUN_KICK_OUT, WALLRUN_KICK_UP);
	_wr_clip = "gvhmr_HY_WallRun_s0";
	if (!(_generated_ok && has_move_clip(String(_wr_clip)))) {
		_wr_clip = StringName();
	}
	if (_wr_clip != StringName()) {
		play_move(String(_wr_clip), 0.12, 1.3);
	}
	state = WALLRUN;
	wall_runs_made += 1;
	p->set_velocity(Vector3());
	return true;
}

void PlayerClimb::wall_run_step(double p_delta) {
	CharacterBody3D *p = pl();
	Object *st = _states;
	Array a;
	a.push_back(p->get_world_3d());
	a.push_back(p->get_global_position());
	a.push_back(_wr_dir);
	a.push_back((int64_t)p->get_collision_mask());
	a.push_back(exclude());
	Variant rr = probe_call("find_run_wall", a);
	Dictionary found = rr.get_type() == Variant::DICTIONARY ? Dictionary(rr) : Dictionary();
	Dictionary r = st->call("wallrun_step", p_delta, !found.is_empty(), found.get("normal", Vector3()), found.get("distance", 0.0), found.get("ahead", 0.0),
			inp()->is_action_just_pressed("jump"), inp()->is_action_pressed("sprint"));
	p->set_global_position(p->get_global_position() + Vector3(r["step"]));
	face(r["facing"], p_delta);
	if (bool(r["done"])) {
		end_wall_run(r["velocity"]);
	}
}

void PlayerClimb::end_wall_run(const Vector3 &p_velocity) {
	state = FREE;
	_cooldown = 0.2;
	_wr_cool = 0.8;
	pl()->set_velocity(p_velocity);
	if (clips_ok) {
		_clip = StringName();
		exit_blend(300);
	}
}
