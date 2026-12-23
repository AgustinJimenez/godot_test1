#include "player_ragdoll_native_internal.h"

namespace {
double move_toward_d(double from, double to, double delta) { return std::abs(to - from) <= delta ? to : from + (to > from ? delta : -delta); }
constexpr double LANDED_DROP = 0.7; // m the pelvis has dropped from where the fall began: the body lies
constexpr double LIMP_DROP = 0.4; // m the pelvis has dropped: it is at the floor
const char *const LIMP_FREE_JOINTS[4] = { "thigh_l", "thigh_r", "upperarm_l", "upperarm_r" }; // joints whose limits are switched off once the body lies limp
constexpr double LANDED_RELEASE = 0.35; // s over which the arm reflex lets go once it lies
constexpr double GUARD_SECONDS = 1.2;
constexpr double GUARD_FADE = 0.9;
constexpr double REACH_DISTANCE = 1.15; // m from the chest
constexpr double REACH_FORCE = 45.0; // N on each hand
constexpr double GRAB_DISTANCE = 0.16; // m: a hand this close to the wall grabs
constexpr double GRAB_HOLD = 0.9;
constexpr double GRAB_WINDOW = 1.8; // s from the start of the fall in which it reaches
constexpr double LEG_SECONDS = 0.45;
constexpr double LEG_FADE = 0.35;
constexpr double LEG_MIN_PELVIS = 0.45;
constexpr double FLOOR_REACH_FORCE = 40.0;
constexpr double FLOOR_CONTACT = 0.14; // m: a hand this close to its floor point is on the floor (the arm braces)
constexpr double IK_STEPS[3] = { 10.0, 4.0, 1.5 }; // deg

struct ArmPose {
	double upper[3];
	double lower[3];
};
// REFLEX: "cover" (the forearms in front of the face, the elbows up), "forward" (a catch), "back" (thrown out and back), "near" (the arm on the side that is falling: down to the ground), "far" (the other arm covers the head)
const ArmPose REFLEX_COVER = { { 90.0, 0.0, 50.0 }, { 125.0, 0.0, 0.0 } };
const ArmPose REFLEX_FORWARD = { { 95.0, 0.0, 5.0 }, { 20.0, 0.0, 0.0 } };
const ArmPose REFLEX_BACK = { { -30.0, 0.0, 60.0 }, { 35.0, 0.0, 0.0 } };
const ArmPose REFLEX_NEAR = { { 30.0, 0.0, 25.0 }, { 15.0, 0.0, 0.0 } };
const ArmPose REFLEX_FAR = { { 90.0, 0.0, 50.0 }, { 125.0, 0.0, 0.0 } };

struct LegPose {
	double thigh[3];
	double calf[3];
};
const LegPose LEG_LEAD_FORWARD = { { 55.0, 0.0, 0.0 }, { 15.0, 0.0, 0.0 } };
const LegPose LEG_TRAIL_FORWARD = { { -5.0, 0.0, 0.0 }, { 60.0, 0.0, 0.0 } };
const LegPose LEG_LEAD_BACK = { { -20.0, 0.0, 0.0 }, { 30.0, 0.0, 0.0 } };
const LegPose LEG_TRAIL_BACK = { { 25.0, 0.0, 0.0 }, { 50.0, 0.0, 0.0 } };
const LegPose LEG_SIDE_NEAR = { { 10.0, 0.0, 35.0 }, { 10.0, 0.0, 0.0 } };
const LegPose LEG_SIDE_FAR = { { 0.0, 0.0, 0.0 }, { 40.0, 0.0, 0.0 } };

struct MixamoName {
	const char *role;
	const char *mixamo;
};
const MixamoName MIXAMO[] = { { "pelvis", "Hips" }, { "spine_01", "Spine" }, { "spine_02", "Spine1" }, { "spine_03", "Spine2" }, { "neck_01", "Neck" }, { "Head", "Head" },
	{ "upperarm_l", "LeftArm" }, { "lowerarm_l", "LeftForeArm" }, { "hand_l", "LeftHand" }, { "thigh_l", "LeftUpLeg" }, { "calf_l", "LeftLeg" }, { "foot_l", "LeftFoot" }, { "ball_l", "LeftToeBase" },
	{ "upperarm_r", "RightArm" }, { "lowerarm_r", "RightForeArm" }, { "hand_r", "RightHand" }, { "thigh_r", "RightUpLeg" }, { "calf_r", "RightLeg" }, { "foot_r", "RightFoot" }, { "ball_r", "RightToeBase" } };

Vector3 pose_vector(const double p_pose[3]) {
	return Vector3((real_t)p_pose[0], (real_t)p_pose[1], (real_t)p_pose[2]);
}

} // namespace

void PlayerRagdoll::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_skeleton"), &PlayerRagdoll::get_skeleton);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "skeleton", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_skeleton");
	ClassDB::bind_method(D_METHOD("get_simulator"), &PlayerRagdoll::get_simulator);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "simulator", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_simulator");
	ClassDB::bind_method(D_METHOD("get_bodies"), &PlayerRagdoll::get_bodies);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "bodies", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_bodies");
	ClassDB::bind_method(D_METHOD("get_rig"), &PlayerRagdoll::get_rig);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "rig", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_rig");
	ClassDB::bind_method(D_METHOD("get_final_pose"), &PlayerRagdoll::get_final_pose);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "final_pose", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_final_pose");
	ClassDB::bind_method(D_METHOD("get_curl_strength"), &PlayerRagdoll::get_curl_strength);
	ClassDB::bind_method(D_METHOD("set_curl_strength", "value"), &PlayerRagdoll::set_curl_strength);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "curl_strength", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_curl_strength", "get_curl_strength");
	ClassDB::bind_method(D_METHOD("get_curl_pose_strength"), &PlayerRagdoll::get_curl_pose_strength);
	ClassDB::bind_method(D_METHOD("set_curl_pose_strength", "value"), &PlayerRagdoll::set_curl_pose_strength);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "curl_pose_strength", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_curl_pose_strength", "get_curl_pose_strength");
	ClassDB::bind_method(D_METHOD("get_curl_pose_strength_neck"), &PlayerRagdoll::get_curl_pose_strength_neck);
	ClassDB::bind_method(D_METHOD("set_curl_pose_strength_neck", "value"), &PlayerRagdoll::set_curl_pose_strength_neck);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "curl_pose_strength_neck", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_curl_pose_strength_neck", "get_curl_pose_strength_neck");
	ClassDB::bind_method(D_METHOD("get_grabs"), &PlayerRagdoll::get_grabs);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "grabs", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_grabs");
	ClassDB::bind_method(D_METHOD("get_reach_enabled"), &PlayerRagdoll::get_reach_enabled);
	ClassDB::bind_method(D_METHOD("set_reach_enabled", "value"), &PlayerRagdoll::set_reach_enabled);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "reach_enabled", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_reach_enabled", "get_reach_enabled");
	ClassDB::bind_method(D_METHOD("get_floor_catches"), &PlayerRagdoll::get_floor_catches);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "floor_catches", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_floor_catches");
	ClassDB::bind_method(D_METHOD("get_guard_strength"), &PlayerRagdoll::get_guard_strength);
	ClassDB::bind_method(D_METHOD("set_guard_strength", "value"), &PlayerRagdoll::set_guard_strength);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "guard_strength", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_guard_strength", "get_guard_strength");
	ClassDB::bind_method(D_METHOD("get_limp"), &PlayerRagdoll::get_limp);
	ClassDB::bind_method(D_METHOD("set_limp", "value"), &PlayerRagdoll::set_limp);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "limp", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_limp", "get_limp");

	ClassDB::bind_method(D_METHOD("lying_seconds"), &PlayerRagdoll::lying_seconds);
	ClassDB::bind_method(D_METHOD("push", "impulse"), &PlayerRagdoll::push);
	ClassDB::bind_method(D_METHOD("ik_check"), &PlayerRagdoll::ik_check);
	ClassDB::bind_method(D_METHOD("is_active"), &PlayerRagdoll::is_active);
	ClassDB::bind_method(D_METHOD("build", "skeleton", "exceptions"), &PlayerRagdoll::build, DEFVAL(Array()));
	ClassDB::bind_method(D_METHOD("step", "delta"), &PlayerRagdoll::step);
	ClassDB::bind_method(D_METHOD("start", "velocity", "impulse"), &PlayerRagdoll::start, DEFVAL(Vector3()), DEFVAL(Vector3()));
	ClassDB::bind_method(D_METHOD("stop"), &PlayerRagdoll::stop);
	ClassDB::bind_method(D_METHOD("joint_angles"), &PlayerRagdoll::joint_angles);
	ClassDB::bind_method(D_METHOD("_cache_final_pose"), &PlayerRagdoll::_cache_final_pose);
	ClassDB::bind_method(D_METHOD("pose_of", "bone_index"), &PlayerRagdoll::pose_of);
	ClassDB::bind_static_method("PlayerRagdoll", D_METHOD("decompose", "in_joint"), &PlayerRagdoll::decompose);
	ClassDB::bind_method(D_METHOD("dispose"), &PlayerRagdoll::dispose);
}

// ---------------------------------------------------------------------------------------------------------
// the rig table

PlayerRagdoll::RigEntry *PlayerRagdoll::_rig_entry(const String &p_bone) {
	for (RigEntry &entry : rig_entries) {
		if (entry.bone == p_bone) {
			return &entry;
		}
	}
	return nullptr;
}

const PlayerRagdoll::RigEntry *PlayerRagdoll::_rig_entry(const String &p_bone) const {
	for (const RigEntry &entry : rig_entries) {
		if (entry.bone == p_bone) {
			return &entry;
		}
	}
	return nullptr;
}

Dictionary PlayerRagdoll::_spec_dictionary(const BoneSpec &p_spec) const {
	Dictionary spec;
	spec["bone"] = String(p_spec.bone);
	if (p_spec.child != nullptr) {
		spec["child"] = String(p_spec.child);
	} else {
		spec["length"] = p_spec.length;
	}
	spec["radius"] = p_spec.radius;
	spec["mass"] = p_spec.mass;
	if (p_spec.root) {
		spec["root"] = true;
		return spec;
	}
	spec["flex"] = String(p_spec.flex);
	spec["swing"] = String(p_spec.swing);
	Array x, y, z, fetal;
	x.push_back(p_spec.x[0]);
	x.push_back(p_spec.x[1]);
	y.push_back(p_spec.y[0]);
	y.push_back(p_spec.y[1]);
	z.push_back(p_spec.z[0]);
	z.push_back(p_spec.z[1]);
	fetal.push_back(p_spec.fetal[0]);
	fetal.push_back(p_spec.fetal[1]);
	fetal.push_back(p_spec.fetal[2]);
	spec["x"] = x;
	spec["y"] = y;
	spec["z"] = z;
	spec["fetal"] = fetal;
	spec["k"] = p_spec.k;
	return spec;
}

Dictionary PlayerRagdoll::get_rig() const {
	Dictionary out;
	for (const RigEntry &entry : rig_entries) {
		Dictionary item;
		item["joint_basis"] = entry.joint_basis;
		item["spec"] = _spec_dictionary(*entry.spec);
		item["z_sign"] = entry.z_sign;
		item["rest_pose"] = entry.rest_pose;
		item["inertia"] = entry.inertia;
		item["axial"] = entry.axial;
		item["length"] = entry.length;
		item["twist_neutral"] = entry.twist_neutral;
		out[entry.bone] = item;
	}
	return out;
}

// The names the table's roles have on this skeleton (the roles themselves, else the Mixamo names with the prefix the rig uses).
void PlayerRagdoll::_map_names() {
	_names.clear();
	_roles.clear();
	for (const MixamoName &entry : MIXAMO) {
		if (skeleton->find_bone(entry.role) >= 0) {
			continue;
		}
		for (const char *prefix : { "mixamorig_", "mixamorig:", "mixamorig", "" }) { // ("": the Mixamo names as they are)
			const String candidate = String(prefix) + String(entry.mixamo);
			if (skeleton->find_bone(candidate) >= 0) {
				_names[String(entry.role)] = candidate;
				_roles[candidate] = String(entry.role);
				break;
			}
		}
	}
}

String PlayerRagdoll::_skeleton_name(const String &p_role) const {
	return String(_names.get(p_role, p_role));
}

int PlayerRagdoll::_bone(const String &p_role) const {
	return skeleton->find_bone(_skeleton_name(p_role));
}

String PlayerRagdoll::_role_of_bone(int p_bone_index) const {
	const String name = skeleton->get_bone_name(p_bone_index);
	return String(_roles.get(name, name));
}

// How much of the protective reflex is on now: 1 while the body falls, fading to 0 (earlier when the body is nearly still: a body that has landed stops reaching).
double PlayerRagdoll::_guard_weight() const {
	return guard_strength * dclamp(1.0 - (_time_active - GUARD_SECONDS) / GUARD_FADE, 0.0, 1.0) * _gate * dclamp(1.0 - _landed_for / LANDED_RELEASE, 0.0, 1.0);
}

// Works out the fall: the direction the body goes / leans in the body's frame and the blow's strength, from the bodies' own motion (smoothed).
void PlayerRagdoll::_update_reflex(double p_delta) {
	PhysicalBone3D *pelvis = body_of(bodies, "pelvis");
	PhysicalBone3D *head = body_of(bodies, "Head");
	if (pelvis == nullptr || head == nullptr) {
		return;
	}
	const Vector3 velocity = pelvis->get_linear_velocity();
	if (_time_active > 0.5 && (double)pelvis->get_global_position().y < _start_pelvis_y - LANDED_DROP) { // (the pelvis is down at the floor: the body has landed, the arms let go)
		_landed_for += p_delta;
	}
	if (_time_active > 0.4 && ((double)pelvis->get_global_position().y < _start_pelvis_y - LIMP_DROP || (_time_active > 0.8 && velocity.length() < 0.6f))) { // (it touches the floor, or has come to rest: the muscles let go)
		_limp_for += p_delta;
	}
	if (!_limits_eased && _limp_for > SPRAWL_TIME) { // (the hips' limit windows sit against the pose the body lands in, so a limp leg stays up where it fell: let the hips go free, the knees keep their limits)
		_limits_eased = true;
		for (const char *joint_name : LIMP_FREE_JOINTS) {
			if (PhysicalBone3D *joint = body_of(bodies, joint_name)) {
				for (const char *ax : { "x", "y", "z" }) {
					joint->set(String("joint_constraints/") + ax + "/angular_limit_enabled", false);
				}
			}
		}
	}
	const Vector3 lean = head->get_global_position() - pelvis->get_global_position();
	const Vector3 heading = Vector3(velocity.x, 0.0f, velocity.z) * 0.4f + Vector3(lean.x, 0.0f, lean.z) * 3.0f;
	const double impact = dclamp((double)velocity.length() / 10.0, 0.0, 1.0);
	Vector3 wanted(0.0f, 0.0f, (real_t)impact);
	if (heading.length() > 0.05f) {
		const Vector3 direction = heading.normalized();
		wanted = Vector3(direction.dot(_facing), direction.dot(_facing.cross(Vector3(0, 1, 0))), (real_t)impact);
	}
	_reflex = _reflex.lerp(wanted, 0.25f);
	PhysicalBone3D *foot_l = body_of(bodies, "foot_l");
	PhysicalBone3D *foot_r = body_of(bodies, "foot_r");
	if (foot_l != nullptr && foot_r != nullptr && heading.length() > 0.05f) {
		const Vector3 way = heading.normalized();
		_lead = foot_l->get_global_position().dot(way) >= foot_r->get_global_position().dot(way) ? "l" : "r";
	}
	_gate = _time_active < 0.5 ? 1.0 : dclamp(((double)velocity.length() - 0.4) / 1.0, 0.0, 1.0);
}

void PlayerRagdoll::_free_holds() {
	for (const Hold &hold : _holds) {
		if (Node *joint = Object::cast_to<Node>(ObjectDB::get_instance(hold.joint_id))) {
			joint->queue_free();
		}
	}
	_holds.clear();
}

// The hands reach for a wall in the way of the fall and hold on to it (see REACH_DISTANCE).
void PlayerRagdoll::_update_reach(double p_delta) {
	_ik_clear(); // (the targets are set again below while there is something to reach)
	for (size_t i = 0; i < _holds.size();) {
		_holds[i].left -= p_delta;
		if (_holds[i].left <= 0.0 || _time_active > GRAB_WINDOW + GRAB_HOLD + 1.0) {
			if (Node *joint = Object::cast_to<Node>(ObjectDB::get_instance(_holds[i].joint_id))) {
				joint->queue_free();
			}
			_holds.erase(_holds.begin() + (long)i);
		} else {
			i++;
		}
	}
	PhysicalBone3D *chest = body_of(bodies, "spine_03");
	PhysicalBone3D *pelvis = body_of(bodies, "pelvis");
	if (_time_active > GRAB_WINDOW || !reach_enabled || chest == nullptr || pelvis == nullptr) {
		return;
	}
	const Vector3 velocity = pelvis->get_linear_velocity();
	Vector3 heading(velocity.x, 0.0f, velocity.z);
	const Vector3 lean = body_of(bodies, "Head")->get_global_position() - pelvis->get_global_position();
	heading += Vector3(lean.x, 0.0f, lean.z) * 2.0f;
	const bool falling = velocity.y < -0.8f && _height_above_ground(chest->get_global_position()) > 0.7; // (dropping off an edge: it reaches back for the face it left)
	if ((heading.length() < 0.5f && !falling) || _holds.size() >= 2) {
		return;
	}
	const Vector3 direction = heading.length() >= 0.5f ? heading.normalized() : Vector3();
	TypedArray<RID> excluded;
	const Array body_names = bodies.keys();
	for (int i = 0; i < body_names.size(); i++) {
		excluded.push_back(body_of(bodies, body_names[i])->get_rid());
	}
	for (const uint64_t id : _exceptions) {
		if (CollisionObject3D *exception = Object::cast_to<CollisionObject3D>(ObjectDB::get_instance(id))) {
			excluded.push_back(exception->get_rid());
		}
	}
	std::vector<Vector3> candidates;
	if (direction != Vector3()) {
		candidates.push_back(direction);
	}
	if (falling) { // (and the faces to the sides of a straight drop)
		if (direction != Vector3()) {
			candidates.push_back(-direction);
			candidates.push_back((-direction + Vector3(0, -1, 0)).normalized()); // (back and down: the top of the ledge it fell off)
		} else {
			candidates.push_back(Vector3(0, 0, -1));
			candidates.push_back(Vector3(0, 0, 1));
			candidates.push_back(Vector3(-1, 0, 0));
			candidates.push_back(Vector3(1, 0, 0));
		}
	}
	Dictionary found;
	double reach_up = 0.0;
	PhysicsDirectSpaceState3D *space = skeleton->get_world_3d()->get_direct_space_state();
	for (const Vector3 &candidate : candidates) {
		Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(chest->get_global_position(),
				chest->get_global_position() + candidate * (real_t)(candidate.y < 0.0f ? REACH_DISTANCE * 1.3 : REACH_DISTANCE), 1);
		query->set_exclude(excluded);
		const Dictionary hit = space->intersect_ray(query);
		const bool is_ledge_top = candidate.y < 0.0f && !hit.is_empty() &&
				(double)((Vector3)hit["position"]).y > (double)chest->get_global_position().y - _height_above_ground(chest->get_global_position()) + 0.5; // (a surface well above the ground under the body: a ledge, not the floor)
		if (!hit.is_empty() && (std::abs((double)((Vector3)hit["normal"]).y) <= 0.6 || is_ledge_top)) {
			found = hit;
			reach_up = (candidate != direction && candidate.y >= 0.0f) ? 0.35 : 0.0; // (a face it is falling away from is held above the chest)
			break;
		}
	}
	if (found.is_empty()) {
		if (direction != Vector3()) {
			_reach_floor(chest, direction, excluded, p_delta);
		}
		return;
	}
	_brace = move_toward_d(_brace, 0.0, p_delta * 4.0);
	const Vector3 wall_point = (Vector3)found["position"] + Vector3(0, 1, 0) * (real_t)reach_up;
	const Vector3 wall_normal = found["normal"];
	const Vector3 sideways = wall_normal.cross(Vector3(0, 1, 0)).normalized() * 0.22f;
	for (const char *hand_role : { "hand_l", "hand_r" }) {
		bool already = false;
		for (const Hold &hold : _holds) {
			already = already || hold.hand == String(hand_role);
		}
		PhysicalBone3D *hand = body_of(bodies, hand_role);
		if (already || hand == nullptr) {
			continue;
		}
		const bool left = String(hand_role) == "hand_l";
		const Vector3 target = wall_point + wall_normal * 0.03f + (left ? sideways : -sideways);
		_ik[left ? 0 : 1].has_target = true;
		_ik[left ? 0 : 1].target = target;
		const Vector3 gap = target - hand->get_global_position();
		if (gap.length() < GRAB_DISTANCE) {
			PinJoint3D *joint = memnew(PinJoint3D);
			skeleton->add_child(joint);
			joint->set_global_position(hand->get_global_position());
			joint->set_node_a(joint->get_path_to(hand));
			joint->set_node_b(joint->get_path_to(Object::cast_to<Node>((Object *)found["collider"])));
			Hold hold;
			hold.joint_id = joint->get_instance_id();
			hold.left = GRAB_HOLD;
			hold.hand = hand_role;
			_holds.push_back(hold);
			grabs++;
		} else {
			hand->apply_central_impulse(gap.normalized() * (real_t)(REACH_FORCE * p_delta));
		}
	}
}

// The legs' catch: on for the first LEG_SECONDS while the pelvis is high.
double PlayerRagdoll::_leg_weight() const {
	PhysicalBone3D *pelvis = body_of(bodies, "pelvis");
	if (pelvis == nullptr || _height_above_ground(pelvis->get_global_position()) < LEG_MIN_PELVIS) {
		return 0.0;
	}
	return guard_strength * dclamp(1.0 - (_time_active - LEG_SECONDS) / LEG_FADE, 0.0, 1.0) * _gate;
}

// How far above the ground a point is (a ray down; 99 m when there is none within 30 m).
double PlayerRagdoll::_height_above_ground(const Vector3 &p_point) const {
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(p_point + Vector3(0, 1, 0) * 0.2f, p_point + Vector3(0, -1, 0) * 30.0f, 1);
	TypedArray<RID> excluded;
	const Array body_names = bodies.keys();
	for (int i = 0; i < body_names.size(); i++) {
		excluded.push_back(body_of(bodies, body_names[i])->get_rid());
	}
	for (const uint64_t id : _exceptions) {
		if (CollisionObject3D *exception = Object::cast_to<CollisionObject3D>(ObjectDB::get_instance(id))) {
			excluded.push_back(exception->get_rid());
		}
	}
	query->set_exclude(excluded);
	const Dictionary found = skeleton->get_world_3d()->get_direct_space_state()->intersect_ray(query);
	return !found.is_empty() ? (double)p_point.y - (double)((Vector3)found["position"]).y : 99.0;
}

Vector3 PlayerRagdoll::_reflex_leg_pose(const String &p_bone) const {
	const bool thigh = p_bone.begins_with("thigh");
	const String mine = p_bone.ends_with("_l") ? "l" : "r";
	const bool is_lead = mine == _lead;
	const double forward = dmax((double)_reflex.x, 0.0);
	const double back = dmax(-(double)_reflex.x, 0.0);
	const double sideways = std::abs((double)_reflex.y);
	const double near = ((_reflex.y > 0.0f) == (mine == "r")) ? sideways : 0.0; // (the right leg is on the side of +y)
	const double far = sideways - near;
	const double total = forward + back + sideways;
	const auto pick = [&](const LegPose &p_pose) { return pose_vector(thigh ? p_pose.thigh : p_pose.calf); };
	if (total < 0.05) {
		return pick(LEG_TRAIL_FORWARD);
	}
	Vector3 pose;
	pose += pick(is_lead ? LEG_LEAD_FORWARD : LEG_TRAIL_FORWARD) * (real_t)(forward / total);
	pose += pick(is_lead ? LEG_LEAD_BACK : LEG_TRAIL_BACK) * (real_t)(back / total);
	pose += pick(LEG_SIDE_NEAR) * (real_t)(near / total);
	pose += pick(LEG_SIDE_FAR) * (real_t)(far / total);
	return pose;
}

// The hands go to the floor (nothing is pinned: the arms take the weight like props): each arm whose shoulder is within an arm's length of the floor puts its hand on the floor just
// ahead of the shoulder (the arm IK finds the angles; a little impulse helps it); `_brace` stiffens the arms once a hand is down.
void PlayerRagdoll::_reach_floor(PhysicalBone3D *p_chest, const Vector3 &p_direction, const TypedArray<RID> &p_excluded, double p_delta) {
	const Vector3 sideways = p_direction.cross(Vector3(0, 1, 0)).normalized() * 0.2f;
	double down = 0.0;
	PhysicsDirectSpaceState3D *space = skeleton->get_world_3d()->get_direct_space_state();
	for (const char *hand_role : { "hand_l", "hand_r" }) {
		PhysicalBone3D *hand = body_of(bodies, hand_role);
		if (hand == nullptr) {
			continue;
		}
		const String side = String(hand_role) == "hand_l" ? "l" : "r";
		const String upper_name = "upperarm_" + side;
		const double arm_reach = _rig_entry(upper_name)->length + _rig_entry("lowerarm_" + side)->length;
		const Vector3 shoulder = body_of(bodies, upper_name)->get_global_position();
		Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(shoulder, shoulder + Vector3(0, -1, 0) * 3.0f, 1);
		query->set_exclude(p_excluded);
		const Dictionary found = space->intersect_ray(query);
		if (found.is_empty() || (double)((Vector3)found["normal"]).y < 0.6 || (double)shoulder.y - (double)((Vector3)found["position"]).y > arm_reach * 1.8) {
			continue;
		}
		const Vector3 target = (Vector3)found["position"] + Vector3(0, 1, 0) * 0.05f + p_direction * 0.2f + (side == "r" ? sideways : -sideways) * 0.5f;
		_ik[side == "l" ? 0 : 1].has_target = true;
		_ik[side == "l" ? 0 : 1].target = target;
		const Vector3 gap = target - hand->get_global_position();
		if (gap.length() < FLOOR_CONTACT) {
			down = 1.0;
			floor_catches++;
		} else {
			hand->apply_central_impulse(gap.normalized() * (real_t)(FLOOR_REACH_FORCE * p_delta));
		}
	}
	_brace = move_toward_d(_brace, down, p_delta * 8.0);
}

// The rotation of a joint for flex `p_flex` and swing `p_swing` (deg), twist 0, as the pose code builds it.
Basis PlayerRagdoll::_joint_rotation(double p_flex, double p_swing, double p_z_sign) {
	const Vector3 vector((real_t)deg2rad(p_flex), 0.0f, (real_t)(deg2rad(p_swing) * p_z_sign));
	return vector.length() > 0.0001f ? Basis(Quaternion(vector.normalized(), vector.length())) : Basis();
}

// Where the hand of `p_side` ("l" / "r") is for these angles, from the chest's present turn (world).
Vector3 PlayerRagdoll::_hand_at(const String &p_side, double p_upper_flex, double p_upper_swing, double p_elbow) const {
	const String upper_name = "upperarm_" + p_side;
	const String lower_name = "lowerarm_" + p_side;
	const Basis skeleton_basis = skeleton->get_global_transform().basis.orthonormalized();
	PhysicalBone3D *chest = body_of(bodies, "spine_03");
	const Basis chest_rest = skeleton_basis * _rig_entry("spine_03")->rest_pose.basis;
	const Basis chest_turn = chest->get_global_transform().basis.orthonormalized() * chest_rest.inverse();
	const RigEntry *upper = _rig_entry(upper_name);
	const RigEntry *lower = _rig_entry(lower_name);
	const Basis upper_joint = skeleton_basis * upper->joint_basis;
	const Basis lower_joint = skeleton_basis * lower->joint_basis;
	const Basis upper_rotation = _joint_rotation(p_upper_flex, p_upper_swing, upper->z_sign);
	const Basis lower_rotation = _joint_rotation(p_elbow, 0.0, lower->z_sign);
	const Vector3 shoulder = body_of(bodies, upper_name)->get_global_position();
	const Vector3 upper_direction = chest_turn.xform(upper_joint.xform(upper_rotation.xform(Vector3(0, 1, 0))));
	const Vector3 elbow = shoulder + upper_direction * (real_t)upper->length;
	const Vector3 lower_direction = chest_turn.xform((upper_joint * upper_rotation * upper_joint.inverse()).xform(lower_joint.xform(lower_rotation.xform(Vector3(0, 1, 0)))));
	return elbow + lower_direction * (real_t)lower->length;
}

void PlayerRagdoll::_ik_clear() {
	for (IkEntry &entry : _ik) {
		entry.has_target = false;
		entry.target = Vector3(INFINITY, INFINITY, INFINITY);
	}
}

// One coordinate-descent pass (three step sizes) for every arm that has a target.
void PlayerRagdoll::_ik_update() {
	if (body_of(bodies, "spine_03") == nullptr) {
		return;
	}
	for (int side_index = 0; side_index < 2; side_index++) {
		IkEntry &entry = _ik[side_index];
		if (!entry.has_target) {
			continue;
		}
		const String side = side_index == 0 ? "l" : "r";
		Vector3 angles = entry.angles;
		double best = (double)(_hand_at(side, angles.x, angles.y, angles.z) - entry.target).length();
		for (const double step : IK_STEPS) {
			for (int axis = 0; axis < 3; axis++) {
				for (const double direction : { -1.0, 1.0 }) {
					Vector3 trial = angles;
					trial[axis] += (real_t)(direction * step);
					const double lo = axis == 0 ? -60.0 : (axis == 1 ? -100.0 : 0.0); // IK_LIMITS: flex, swing, elbow
					const double hi = axis == 0 ? 100.0 : (axis == 1 ? 70.0 : 145.0);
					trial[axis] = (real_t)dclamp(trial[axis], lo, hi);
					const double error = (double)(_hand_at(side, trial.x, trial.y, trial.z) - entry.target).length();
					if (error < best) {
						best = error;
						angles = trial;
					}
				}
			}
		}
		entry.angles = angles;
		entry.error = best;
	}
}

// Debug: the forward kinematics against the real hand (the ragdoll's own joint angles).
String PlayerRagdoll::ik_check() const {
	String out;
	const Dictionary angles = joint_angles();
	for (const char *side : { "l", "r" }) {
		const Vector3 upper = angles.get(String("upperarm_") + side, Vector3());
		const Vector3 lower = angles.get(String("lowerarm_") + side, Vector3());
		const Vector3 predicted = _hand_at(side, upper.x, upper.z, lower.x);
		const Vector3 actual = body_of(bodies, String("hand_") + side)->get_global_position();
		out += String(side) + ": predicted " + String(Variant(predicted)) + " actual " + String(Variant(actual)) + " error " + String::num((double)predicted.distance_to(actual), 3) + "; ";
	}
	return out;
}

Vector3 PlayerRagdoll::_reflex_pose(const String &p_bone) const {
	const bool upper_kind = p_bone.begins_with("upperarm");
	const IkEntry &ik_entry = _ik[p_bone.ends_with("_r") ? 1 : 0];
	if (ik_entry.has_target) { // (a point to reach: the arm's own angles for it)
		return upper_kind ? Vector3(ik_entry.angles.x, 0.0f, ik_entry.angles.y) : Vector3(ik_entry.angles.z, 0.0f, 0.0f);
	}
	const double side = p_bone.ends_with("_r") ? 1.0 : -1.0;
	const double forward = dmax((double)_reflex.x, 0.0);
	const double back = dmax(-(double)_reflex.x, 0.0);
	const double sideways = std::abs((double)_reflex.y);
	const double near = (double)_reflex.y * side > 0.0 ? sideways : 0.0;
	const double far = (double)_reflex.y * side < 0.0 ? sideways : 0.0;
	const double total = forward + back + near + far;
	const auto pick = [&](const ArmPose &p_pose) { return pose_vector(upper_kind ? p_pose.upper : p_pose.lower); };
	const Vector3 cover = pick(REFLEX_COVER);
	if (total < 0.05) {
		return cover;
	}
	Vector3 brace;
	brace += pick(REFLEX_FORWARD) * (real_t)(forward / total);
	brace += pick(REFLEX_BACK) * (real_t)(back / total);
	brace += pick(REFLEX_NEAR) * (real_t)(near / total);
	brace += pick(REFLEX_FAR) * (real_t)(far / total);
	const double hard = dclamp(0.1 + 0.9 * (double)_reflex.z * (double)_reflex.z, 0.0, 1.0); // (a slow fall catches itself; only a hard blow goes all to the head)
	return brace.lerp(cover, (real_t)hard);
}

// Builds the bodies and joints under `p_skeleton`. `p_exceptions` are the bodies the ragdoll must not collide with (the player's own capsule).
bool PlayerRagdoll::build(Skeleton3D *p_skeleton, const Array &p_exceptions) {
	skeleton = p_skeleton;
	_map_names();
	_exceptions.clear();
	for (int i = 0; i < p_exceptions.size(); i++) {
		if (Object *exception = as_obj(p_exceptions[i])) {
			_exceptions.push_back(exception->get_instance_id());
		}
	}
	simulator = memnew(PhysicalBoneSimulator3D);
	simulator->set_name("RagdollSimulator");
	skeleton->add_child(simulator);
	skeleton->connect("skeleton_updated", Callable(this, "_cache_final_pose"));
	const Dictionary frame = _rest_frame();
	if (frame.is_empty()) {
		return false;
	}
	for (int spec_index = 0; spec_index < BONE_COUNT; spec_index++) {
		const BoneSpec &spec = BONES[spec_index];
		const String bone_name = spec.bone;
		const int bone_index = _bone(bone_name);
		if (bone_index < 0) {
			continue;
		}
		PhysicalBone3D *body = memnew(PhysicalBone3D);
		body->set_name(String("Ragdoll_") + bone_name);
		body->set("bone_name", _skeleton_name(bone_name));
		simulator->add_child(body);
		body->set_mass((real_t)spec.mass);
		body->set_friction(1.0f);
		body->set_bounce(0.0f);
		body->set_linear_damp_mode(PhysicalBone3D::DAMP_MODE_REPLACE);
		body->set_linear_damp((real_t)LINEAR_DAMP);
		body->set_angular_damp_mode(PhysicalBone3D::DAMP_MODE_REPLACE);
		body->set_angular_damp((real_t)ANGULAR_DAMP);
		const Transform3D rest = skeleton->get_bone_global_rest(bone_index);
		const Vector3 direction = _bone_direction(bone_name, spec, rest);
		const double length = _bone_length(spec, rest);
		CollisionShape3D *shape = memnew(CollisionShape3D);
		Ref<CapsuleShape3D> capsule;
		capsule.instantiate();
		capsule->set_radius((real_t)spec.radius);
		capsule->set_height((real_t)dmax(length, (double)capsule->get_radius() * 2.0 + 0.01));
		shape->set_shape(capsule);
		const Vector3 local_direction = rest.basis.inverse().xform(direction);
		shape->set_transform(Transform3D(Basis(Quaternion(Vector3(0, 1, 0), local_direction)), local_direction * (real_t)(length * 0.5)));
		if (spec.root) { // the pelvis: a wide body centred a little above the hip joint
			Ref<BoxShape3D> box;
			box.instantiate();
			box->set_size(Vector3(0.34f, 0.2f, 0.22f));
			shape->set_shape(box);
			shape->set_transform(Transform3D(Basis(), rest.basis.inverse().xform(Vector3(0.0f, 0.05f, 0.0f))));
		}
		body->add_child(shape);
		for (const uint64_t id : _exceptions) {
			if (Node *exception = Object::cast_to<Node>(ObjectDB::get_instance(id))) {
				body->add_collision_exception_with(exception);
			}
		}
		if (spec.root) {
			body->set_joint_type(PhysicalBone3D::JOINT_TYPE_NONE);
			bodies[bone_name] = body;
			continue;
		}
		_set_joint(body, spec, rest, direction, frame, bone_name, length);
		bodies[bone_name] = body;
	}
	return true;
}
