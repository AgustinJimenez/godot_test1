#include "player_native_internal.h"

namespace {
const char *ALS_DIR = "res://assets/models/als_mannequin_standalone/full_set/";
const int ITEM_KIND_WEAPON = 3; // Item.Kind.WEAPON
const int DAMAGE_BLUNT = 0; // DamageInfo.Type.BLUNT

} // namespace

void Player::_spawn_fov_gizmo() {
	_fov_gizmo = memnew(MeshInstance3D);
	_fov_gizmo->set_mesh(_fov_mesh);
	// The mesh's vertices are written in world space each frame, so this node must ignore the Player's own transform rather than compose with it.
	_fov_gizmo->set_as_top_level(true);
	_fov_gizmo->set_visible(false);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_albedo(Color(1, 0.25, 0.25));
	_fov_gizmo->set_material_override(material);
	add_child(_fov_gizmo);
}

// Wireframe pyramid from the camera's actual global transform/fov, out to FOV_GIZMO_DISTANCE.
void Player::_update_fov_gizmo() {
	_fov_gizmo->set_visible(_debug_cam_active && show_fov_gizmo);
	if (!_fov_gizmo->is_visible()) {
		return;
	}
	const Transform3D cam_t = camera->get_global_transform();
	const double half_h = Math::tan(Math::deg_to_rad(camera->get_fov() * 0.5)) * FOV_GIZMO_DISTANCE;
	const Vector2 size = get_viewport()->get_visible_rect().size;
	const double half_w = half_h * (size.y != 0.0 ? size.x / size.y : 1.0);
	const Vector3 corners[4] = {
		cam_t.xform(Vector3(-half_w, half_h, -FOV_GIZMO_DISTANCE)),
		cam_t.xform(Vector3(half_w, half_h, -FOV_GIZMO_DISTANCE)),
		cam_t.xform(Vector3(half_w, -half_h, -FOV_GIZMO_DISTANCE)),
		cam_t.xform(Vector3(-half_w, -half_h, -FOV_GIZMO_DISTANCE)),
	};
	_fov_mesh->clear_surfaces();
	_fov_mesh->surface_begin(Mesh::PRIMITIVE_LINES);
	for (const Vector3 &corner : corners) {
		_fov_mesh->surface_add_vertex(cam_t.origin);
		_fov_mesh->surface_add_vertex(corner);
	}
	for (int i = 0; i < 4; i++) {
		_fov_mesh->surface_add_vertex(corners[i]);
		_fov_mesh->surface_add_vertex(corners[(i + 1) % 4]);
	}
	_fov_mesh->surface_end();
}

bool Player::_update_stamina(double p_delta, const Vector2 &p_input_dir) {
	// Sprint only counts while actually moving forward, standing up, and not on a slope (it is walked there: the pace caps and the slope clips play).
	const bool wants_sprint = gameplay_action_input_enabled && Input::get_singleton()->is_action_pressed("sprint") && !_crouched && p_input_dir.y < -0.1 && !body->slope_ends_sprint();
	const bool sprinting = wants_sprint && !_sprint_locked && stamina > 0.0;
	if (sprinting) {
		stamina = dmax(stamina - p_delta, 0.0);
		if (stamina == 0.0) {
			_sprint_locked = true;
		}
	} else {
		stamina = dmin(stamina + p_delta * sprint_duration / stamina_refill_time, sprint_duration);
		if (_sprint_locked && stamina >= sprint_duration * sprint_recover_fraction) {
			_sprint_locked = false;
		}
	}
	hud->call("set_stamina", stamina, sprint_duration);
	return sprinting;
}

void Player::_update_capsule(double p_delta) {
	const double target_height = _crouched ? CROUCH_CAPSULE_HEIGHT : STAND_CAPSULE_HEIGHT;
	capsule->set_height(Math::lerp((double)capsule->get_height(), target_height, 8.0 * p_delta));
	Vector3 position = collision->get_position();
	position.y = capsule->get_height() * 0.5;
	collision->set_position(position);
}

// ---------------------------------------------------------------------------------------------------------
// items

void Player::_update_weapon_equip() {
	Object *item = as_object(equipped_item);
	if (item != nullptr && (int64_t)inventory->call("count_of", item) == 0) {
		equipped_item = Variant();
	}
	if (equipped_item.get_type() == Variant::NIL && (int64_t)inventory->call("count_of", weapon->get("weapon_item")) > 0) {
		equipped_item = weapon->get("weapon_item");
	}
	_apply_equipped_item();
}

// Puts `item` in the right hand as the carried / held item (an apple, a stone, a bar: any item with a held model), or empties the hand with null.
void Player::carry_item(const Variant &p_item) {
	equipped_item = p_item;
	_apply_equipped_item();
}

bool Player::toggle_equip_item(const Variant &p_item) {
	Object *item = as_object(p_item);
	if (item == nullptr || (int)item->get("kind") != ITEM_KIND_WEAPON || (int64_t)inventory->call("count_of", item) == 0) {
		return false;
	}
	equipped_item = (as_object(equipped_item) == item) ? Variant() : p_item;
	_apply_equipped_item();
	return as_object(equipped_item) == item;
}

bool Player::is_item_equipped(const Variant &p_item) const {
	return as_object(equipped_item) == as_object(p_item);
}

void Player::_apply_equipped_item() {
	Object *item = as_object(equipped_item);
	for (int i = 0; i < firearms.size(); i++) { // the rig of the equipped item (if it is a firearm) comes out, the others go away
		Object *firearm = firearms[i];
		firearm->set("equipped", item != nullptr && as_object(firearm->get("weapon_item")) == item);
	}
	body->set_equipped_item(equipped_item); // (the hand model in the third-person view: the stick, the pistol, the machine gun, the sword...)
	if (item != nullptr && firearm_out().get_type() == Variant::NIL) {
		flashlight->set_visible(false);
	}
}

bool Player::is_firearm_item(const Variant &p_item) const {
	Object *item = as_object(p_item);
	for (int i = 0; i < firearms.size(); i++) {
		Object *firearm = firearms[i];
		if (item != nullptr && as_object(firearm->get("weapon_item")) == item) {
			return true;
		}
	}
	return false;
}

Variant Player::firearm_out() const {
	for (int i = 0; i < firearms.size(); i++) {
		Object *firearm = firearms[i];
		if ((bool)firearm->get("equipped")) {
			return firearm;
		}
	}
	return Variant();
}

void Player::_on_weapon_fired(const Variant &p_firearm) {
	// Recoil stays player-side: the weapon signals up, the player owns the head.
	Object *firearm = as_object(p_firearm);
	_look_pitch = dmin(_look_pitch + (double)firearm->get("recoil_pitch"), Math::deg_to_rad(pitch_limit_deg));
}

void Player::_on_body_action_finished(const StringName &p_name) {
	if (p_name == _pending_melee_animation) {
		_clear_pending_melee();
	}
	if (p_name != StringName("moves/unarmed_punch_jab") && p_name != StringName("moves/unarmed_punch_cross") && p_name != StringName("moves/weapon_sword_attack")) {
		return;
	}
	const double low = dmin(punch_delay_min, punch_delay_max);
	const double high = dmax(punch_delay_min, punch_delay_max);
	_punch_cooldown_left = _action_rng->randf_range(low, high);
}

void Player::_on_body_action_contact(const StringName &p_name) {
	if (p_name != _pending_melee_animation) {
		return;
	}
	const Basis aim = get_global_transform().basis * Basis(Vector3(0, 1, 0), _look_yaw) * Basis(Vector3(1, 0, 0), _look_pitch);
	melee_weapon->call("attack_from", get_world_3d(), get_global_position() + Vector3(0, 1, 0) * MELEE_ORIGIN_HEIGHT, -aim.get_column(2),
			_pending_melee_damage, _pending_melee_range, DAMAGE_BLUNT, this, _pending_melee_stats);
	_clear_pending_melee();
}

void Player::_clear_pending_melee() {
	_pending_melee_animation = StringName();
	_pending_melee_damage = 0.0;
	_pending_melee_stats = Variant();
	_pending_melee_range = 0.0;
}

// Radius (meters) at which the player's current movement noise can be heard by AI: crouching stays quiet, sprinting carries the farthest.
double Player::noise_radius() const {
	if (_crouched) {
		return 2.5;
	}
	const Vector3 vel = get_velocity();
	const double speed = Vector2(vel.x, vel.z).length();
	if (speed < 0.1) {
		return 0.0;
	}
	return Math::lerp(4.0, 9.0, dclamp(speed / sprint_speed, 0.0, 1.0));
}

// ---------------------------------------------------------------------------------------------------------
// death, stun and stagger

void Player::_on_died() {
	_dead = true;
	for (int i = 0; i < firearms.size(); i++) {
		Object *firearm = firearms[i];
		firearm->set("equipped", false);
	}
	hud->call("set_prompt", "");
	if (!_start_ragdoll(Vector3(), true)) {
		hud->call("show_death");
		return;
	}
	get_tree()->create_timer(ragdoll_death_seconds)->connect("timeout", Callable(this, "_show_death")); // (the death screen pauses the game: it comes up after the body lay there a while)
}

void Player::_show_death() {
	hud->call("show_death");
}

bool Player::_start_ragdoll(const Vector3 &p_impulse, bool p_limp) {
	if (body == nullptr || body->skeleton == nullptr) {
		return false;
	}
	if (!OS::get_singleton()->get_environment("PLAYER_NO_RAGDOLL").is_empty()) { // (a perf switch: no ragdoll is ever built, the blow does nothing)
		return false;
	}
	const TypedArray<Node> mixers = body->find_children("*", "AnimationMixer", true, false);
	for (int i = 0; i < mixers.size(); i++) {
		Object::cast_to<AnimationMixer>((Object *)mixers[i])->set_active(false);
	}
	_mixers_off = true;
	if (Object *get_up = as_object(_get_up)) {
		get_up->call("cancel"); // (hit while getting up: it falls from the pose on screen)
	}
	Ref<PlayerRagdoll> made_ragdoll;
	made_ragdoll.instantiate();
	_ragdoll = made_ragdoll;
	Object *ragdoll = as_object(_ragdoll);
	Array exceptions = Array(Array(), Variant::OBJECT, StringName("CollisionObject3D"), Variant());
	exceptions.append(this);
	if (ragdoll == nullptr || !(bool)ragdoll->call("build", body->skeleton, exceptions)) {
		if (ragdoll != nullptr) {
			ragdoll->call("dispose");
		}
		_ragdoll = Variant();
		_activate_mixers(); // (the animation must not stay switched off with no ragdoll to replace it: a frozen mid-stride pose while the capsule moves)
		return false;
	}
	body->_cloth_pose_taps_last(); // (the ragdoll's simulator was just added to the skeleton: the cloth solvers' pose tap must be after it)
	_ragdoll_taps_fixed = false;
	ragdoll->set("limp", p_limp);
	ragdoll->call("start", get_velocity(), p_impulse);
	return true;
}

// The ragdoll's simulator is added to the skeleton (and rebuilt when the simulation starts): the clothes' pose taps must run after it.
void Player::_fix_cloth_taps() {
	Object *ragdoll = as_object(_ragdoll);
	if (ragdoll != nullptr && (bool)ragdoll->call("is_active") && !_ragdoll_taps_fixed) {
		_ragdoll_taps_fixed = true;
		body->_cloth_pose_taps_last();
	}
}

void Player::_activate_mixers() {
	_mixers_off = false;
	if (body == nullptr) {
		return;
	}
	const TypedArray<Node> mixers = body->find_children("*", "AnimationMixer", true, false);
	for (int i = 0; i < mixers.size(); i++) {
		Object::cast_to<AnimationMixer>((Object *)mixers[i])->set_active(true);
	}
}

// A hit that knocks the character down for a while: it goes ragdoll with `impulse` (N s) on the chest for `seconds`, then gets up where its body ended. A hit on
// the body while it is down throws it again.
bool Player::stun(const Vector3 &p_impulse, double p_seconds) {
	if (_dead) {
		return false;
	}
	if (_stun_left > 0.0) {
		Object *ragdoll = as_object(_ragdoll);
		if (ragdoll == nullptr) {
			return false;
		}
		ragdoll->call("push", p_impulse);
		_stun_left = dmax(_stun_left, p_seconds);
		emit_signal("stunned", p_impulse);
		return true;
	}
	if (!_start_ragdoll(p_impulse)) {
		return false;
	}
	_stun_left = p_seconds;
	emit_signal("stunned", p_impulse);
	return true;
}

// A blow on the body. A small one (about 2.6 m/s of speed) is only a stagger; a bigger one (up to 3.8 m/s) is the same stagger that ends in a fall, and a
// hard one, a blow from below or one in the air is a stun at once. True if it hit.
bool Player::hit(const Vector3 &p_impulse, double p_stun_seconds) {
	if (_dead) {
		return false;
	}
	if (_stun_left > 0.0) { // (any blow on a body that is down moves it)
		return stun(p_impulse, p_stun_seconds);
	}
	const Vector3 speed_given = p_impulse / BODY_MASS;
	const Vector3 flat(speed_given.x, 0.0, speed_given.z);
	if (!is_on_floor() || speed_given.y > 2.0 || flat.length() > STAGGER_FALL_SPEED || _roll_time_left > 0.0 || free_mode_enabled) {
		return stun(p_impulse, p_stun_seconds);
	}
	_stagger_velocity = _stagger_left > 0.0 ? (_stagger_velocity * (_stagger_left / _stagger_total) + flat) : flat; // (a second blow adds to what is left of the first)
	_stagger_total = 0.5 + 0.35 * dmin(_stagger_velocity.length(), 4.0);
	_stagger_left = _stagger_total;
	_stagger_fall_seconds = _stagger_velocity.length() > STAGGER_MAX_SPEED ? p_stun_seconds : 0.0;
	emit_signal("staggered", _stagger_velocity);
	return true;
}

bool Player::is_staggering() const {
	return _stagger_left > 0.0;
}

bool Player::is_stunned() const {
	return _stun_left > 0.0;
}

// The chest leans the way the body accelerates. Third person only: the first-person view follows the head, which the lean would sway.
void Player::_update_inertia_lean(double p_delta) {
	if (body == nullptr || body->skeleton == nullptr) {
		return;
	}
	if (as_object(_inertia_lean) == nullptr) {
		_inertia_lean = Variant(memnew(PlayerInertiaLeanModifier));
		Object *lean = as_object(_inertia_lean);
		if (lean == nullptr) {
			return;
		}
		Node *lean_node = Object::cast_to<Node>(lean);
		lean_node->set_name("InertiaLean");
		body->skeleton->add_child(lean_node);
		body->skeleton->move_child(lean_node, 0); // (right after the animation, before the foot IK)
		body->_cloth_pose_taps_last();
	}
	Object *lean = as_object(_inertia_lean);
	lean->set("enabled", inertia_lean_enabled && !camera->is_current() && _stun_left <= 0.0 && _roll_time_left <= 0.0 && (climb.is_null() || !climb->is_active()));
	lean->call("update", get_velocity(), is_on_floor(), p_delta);
}

// The upper body's reaction (lean, arms out) for the stagger's strength now; its modifier is made at the first use.
void Player::_update_stagger_look(const Vector3 &p_direction, double p_amount, double p_delta) {
	if (as_object(_stagger_modifier) == nullptr) {
		if (p_amount <= 0.0 || body == nullptr || body->skeleton == nullptr) {
			return;
		}
		_stagger_modifier = Variant(memnew(PlayerStaggerModifier));
		Object *modifier = as_object(_stagger_modifier);
		if (modifier == nullptr) {
			return;
		}
		Node *modifier_node = Object::cast_to<Node>(modifier);
		modifier_node->set_name("StaggerModifier");
		body->skeleton->add_child(modifier_node);
		body->skeleton->move_child(modifier_node, 0); // (right after the animation, before the foot IK)
		body->_cloth_pose_taps_last();
	}
	as_object(_stagger_modifier)->call("update", p_direction, p_amount, p_delta);
}

void Player::_on_got_up() {
	emit_signal("got_up");
}

// The stun is over: the capsule goes to where the ragdoll's pelvis lay, the ragdoll is taken down, the animation goes on, and the pose the ragdoll lay in
// blends into it (PlayerGetUpModifier) so the body rises instead of popping.
void Player::_recover_from_stun() {
	Dictionary lying_world; // bone index -> the pose it had in the world (the ragdoll's)
	Object *ragdoll = as_object(_ragdoll);
	if (ragdoll != nullptr) {
		const int bone_count = body->skeleton->get_bone_count();
		for (int bone = 0; bone < bone_count; bone++) {
			lying_world[bone] = body->skeleton->get_global_transform() * (Transform3D)ragdoll->call("pose_of", bone);
		}
		const Dictionary bodies = ragdoll->get("bodies");
		PhysicalBone3D *pelvis = Object::cast_to<PhysicalBone3D>((Object *)bodies.get("pelvis", Variant()));
		if (pelvis != nullptr) {
			// the capsule goes on the floor under the pelvis: placed above it, it fell to the floor after the lying pose had been taken in its frame
			Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(pelvis->get_global_position() + Vector3(0, 0.3, 0), pelvis->get_global_position() + Vector3(0, -2.0, 0));
			query->set_exclude(one_exception(this));
			query->set_collision_mask(1);
			const Dictionary ground = get_world_3d()->get_direct_space_state()->intersect_ray(query);
			const double floor_y = !ground.is_empty() ? ((Vector3)ground["position"]).y + 0.002 : pelvis->get_global_position().y + 0.1;
			set_global_position(Vector3(pelvis->get_global_position().x, floor_y, pelvis->get_global_position().z));
		}
		ragdoll->call("dispose");
		_ragdoll = Variant();
	}
	set_velocity(Vector3());
	if (Object *get_up = as_object(_get_up)) {
		get_up->call("restore"); // (if this fall cut a get-up short)
	}
	_activate_mixers();
	const Variant get_up_clip = _prepare_get_up_clip(lying_world);
	if (!lying_world.is_empty()) {
		const Transform3D to_skeleton = body->skeleton->get_global_transform().affine_inverse(); // (the capsule has moved: the world poses are put in the skeleton's new frame)
		Dictionary globals;
		const Array bones = lying_world.keys();
		for (int i = 0; i < bones.size(); i++) {
			globals[bones[i]] = to_skeleton * (Transform3D)lying_world[bones[i]];
		}
		Dictionary locals;
		for (int i = 0; i < bones.size(); i++) {
			const int bone = bones[i];
			const int parent = body->skeleton->get_bone_parent(bone);
			locals[bone] = parent >= 0 ? ((Transform3D)globals[parent]).affine_inverse() * (Transform3D)globals[bone] : (Transform3D)globals[bone];
		}
		if (as_object(_get_up) == nullptr) {
			_get_up = Variant(memnew(PlayerGetUpModifier));
			Object *get_up = as_object(_get_up);
			if (get_up != nullptr) {
				Node *get_up_node = Object::cast_to<Node>(get_up);
				get_up_node->set_name("GetUpModifier");
				get_up->connect("finished", Callable(this, "_on_got_up"));
				body->skeleton->add_child(get_up_node); // (last: after the foot IK)
				body->_cloth_pose_taps_last(); // (and the cloth taps after it)
				if (body->_lib.is_valid() && body->_lib->has_animation("unarmed_crouch_idle")) {
					get_up->call("set_waypoint", body->skeleton, body->_lib->get_animation("unarmed_crouch_idle")); // (it rises through a crouch)
				}
			}
		}
		if (Object *get_up = as_object(_get_up)) {
			get_up->call("begin", locals, get_up_clip);
		}
	}
	emit_signal("recovered_from_stun");
}

// The get-up clip that fits the way the body lies (on its back: GetUp_Back; face down: GetUp_Front), and the body turned about its vertical axis so it lies
// the way the clip starts. Null when there is no fitting clip: the pose blend.
Variant Player::_prepare_get_up_clip(const Dictionary &p_lying_world) {
	const Dictionary map = body->_target_humanoid_map;
	const char *names[3] = { "Hips", "Head", "Spine2" };
	int bones[3];
	for (int i = 0; i < 3; i++) {
		bones[i] = body->skeleton->find_bone(String(map.get(names[i], "")));
	}
	if (p_lying_world.is_empty() || bones[0] == -1 || bones[1] == -1 || bones[2] == -1) {
		return Variant();
	}
	const Transform3D hips_world = p_lying_world[bones[0]];
	const Transform3D head_world = p_lying_world[bones[1]];
	const Transform3D chest_world = p_lying_world[bones[2]];
	const Basis skeleton_basis = body->skeleton->get_global_transform().basis.orthonormalized();
	const Basis chest_rest = skeleton_basis * body->skeleton->get_bone_global_rest(bones[2]).basis;
	const Vector3 chest_forward = (chest_world.basis * chest_rest.inverse()).xform(skeleton_basis.xform(Vector3(0, 0, 1))); // (the mixamo rig faces +z)
	const bool on_back = chest_forward.y > 0.0;
	Vector3 head_direction = head_world.origin - hips_world.origin;
	head_direction.y = 0.0;
	if (head_direction.length() < 0.15) {
		return Variant(); // (the head is not along the floor: it does not lie like a get-up clip starts)
	}
	const String key = on_back ? "back" : "front";
	if (!_get_up_clips.has(key)) {
		const String clip_name = on_back ? "ALS_CLF_GetUp_Back" : "ALS_CLF_GetUp_Front"; // (res://assets/models/als_mannequin_standalone/full_set/): the ALS get-ups, retargeted at first use
		_get_up_clips[key] = PlayerTempWalk::_als(body, String(ALS_DIR) + clip_name + String(".fbx"));
	}
	const Variant clip = _get_up_clips[key];
	if (clip.get_type() == Variant::NIL) {
		return Variant();
	}
	const Vector3 facing = (on_back ? -head_direction : head_direction).normalized();
	const Vector3 current = Vector3(skeleton_basis.get_column(2).x, 0.0, skeleton_basis.get_column(2).z).normalized();
	const double turn = current.signed_angle_to(facing, Vector3(0, 1, 0));
	rotate_y(turn);
	_look_yaw = UtilityFunctions::wrapf(_look_yaw - turn, -PI_D, PI_D);
	third_person_arm->set_rotation(Vector3(third_person_arm->get_rotation().x, _look_yaw, third_person_arm->get_rotation().z));
	return clip;
}

Variant Player::_current_interactable() const {
	Object *collider = interact_ray->get_collider();
	if (Node *node = Object::cast_to<Node>(collider)) {
		Node *found = node->get_node_or_null("Interactable");
		if (found != nullptr && (bool)found->get("enabled")) {
			return found;
		}
	}
	return Variant();
}

// ---------------------------------------------------------------------------------------------------------
// the ledge safety

// Prevents walking or sliding off elevated platforms/stairs into the void. Probes ahead of the capsule. If the requested direction leads over a drop larger
// than a step, reject that whole input.
Vector3 Player::_clamp_direction_to_ledge(const Vector3 &p_dir) {
	if (!ledge_safety_enabled || !is_on_floor() || p_dir.is_zero_approx() || _stair_controller->is_climbing() || get_velocity().y > JUMP_VELOCITY_THRESHOLD) {
		return p_dir;
	}
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	if (space == nullptr) {
		return p_dir;
	}
	const uint32_t mask = get_collision_mask() | (1u << 5) | 1u;
	const double probe_dist = 0.30;
	const Vector3 forward = p_dir.normalized() * probe_dist;
	const Vector3 center_p = get_global_position() + forward;
	const double probe_up = step_height + 0.1;
	const Vector3 from_p = center_p + Vector3(0, 1, 0) * probe_up;
	const Vector3 to_p = from_p + Vector3(0, -1, 0) * (probe_up + _ledge_allowed_drop());
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(from_p, to_p, mask);
	query->set_exclude(one_exception(this));
	const Dictionary hit = space->intersect_ray(query);
	const bool center_is_void = hit.is_empty() || ((Vector3)hit["position"]).y < get_global_position().y - _ledge_allowed_drop();
	if (!center_is_void) {
		return p_dir;
	}
	_ledge_direction_blocked = true;
	Vector3 vel = get_velocity();
	vel.x = 0.0;
	vel.z = 0.0;
	set_velocity(vel);
	return Vector3();
}

void Player::_nudge_to_ledge_safe_zone(double p_delta) {
	if (get_velocity().y > JUMP_VELOCITY_THRESHOLD) {
		return;
	}
	if (!ledge_safety_enabled || !is_on_floor() || !_smoothed_input_dir.is_zero_approx() || _stair_controller->is_climbing()) {
		return;
	}
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	if (space == nullptr) {
		return;
	}
	const uint32_t mask = get_collision_mask() | (1u << 5) | 1u;
	const double probe_up = 0.2;
	const double probe_down = _ledge_support_probe_down(probe_up);
	const Vector3 center_from = get_global_position() + Vector3(0, 1, 0) * probe_up;
	Ref<PhysicsRayQueryParameters3D> center_q = PhysicsRayQueryParameters3D::create(center_from, center_from + Vector3(0, -1, 0) * probe_down, mask);
	center_q->set_exclude(one_exception(this));
	const Dictionary center_hit = space->intersect_ray(center_q);
	if (!center_hit.is_empty() && ((Vector3)center_hit["normal"]).dot(Vector3(0, 1, 0)) < 0.99) {
		return;
	}
	const Vector3 offsets[4] = { Vector3(0.35, 0.0, 0.0), Vector3(-0.35, 0.0, 0.0), Vector3(0.0, 0.0, 0.35), Vector3(0.0, 0.0, -0.35) };
	Vector3 nudge_dir;
	for (const Vector3 &offset : offsets) {
		const Vector3 from_p = get_global_position() + offset + Vector3(0, 1, 0) * probe_up;
		const Vector3 to_p = from_p + Vector3(0, -1, 0) * probe_down;
		Ref<PhysicsRayQueryParameters3D> q = PhysicsRayQueryParameters3D::create(from_p, to_p, mask);
		q->set_exclude(one_exception(this));
		if (space->intersect_ray(q).is_empty()) {
			nudge_dir -= offset;
		}
	}
	if (nudge_dir.length_squared() > 0.01) {
		const Vector3 dir = nudge_dir.normalized();
		const Vector3 safe_p = get_global_position() + dir * 0.25 + Vector3(0, 1, 0) * probe_up;
		Ref<PhysicsRayQueryParameters3D> safe_q = PhysicsRayQueryParameters3D::create(safe_p, safe_p + Vector3(0, -1, 0) * probe_down, mask);
		safe_q->set_exclude(one_exception(this));
		if (!space->intersect_ray(safe_q).is_empty()) {
			set_global_position(get_global_position() + dir * (2.0 * p_delta));
		}
	}
}

double Player::_ledge_support_probe_down(double p_origin_up) const {
	return p_origin_up + step_height + LEDGE_FOOT_SUPPORT_MARGIN;
}

double Player::_ledge_allowed_drop() const {
	return dmax(step_height + LEDGE_FOOT_SUPPORT_MARGIN, ledge_short_fall_height);
}

bool Player::_no_crouch_here() const {
	return is_on_floor() && get_floor_normal().angle_to(Vector3(0, 1, 0)) >= Math::deg_to_rad(NO_CROUCH_TILT_DEG);
}
