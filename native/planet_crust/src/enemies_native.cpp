#include "enemies_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/collision_object3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/fast_noise_lite.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/property_tweener.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/tween.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
Object *live(uint64_t p_id) {
	return p_id == 0 ? nullptr : ObjectDB::get_instance(p_id);
}
double smoothstep_(double p_from, double p_to, double p_x) {
	if (p_from == p_to) {
		return p_x < p_from ? 0.0 : 1.0;
	}
	const double t = CLAMP((p_x - p_from) / (p_to - p_from), 0.0, 1.0);
	return t * t * (3.0 - 2.0 * t);
}
} // namespace

#define BIND_PROP(CLASS, NAME, INFO) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &CLASS::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &CLASS::set_##NAME); \
	ADD_PROPERTY(INFO, "set_" #NAME, "get_" #NAME);
#define BIND_SIMPLE(CLASS, NAME, VARIANT) BIND_PROP(CLASS, NAME, PropertyInfo(VARIANT, #NAME))

// ---------------------------------------------------------------------------------------------------------
// AttackDef

void AttackDef::_bind_methods() {
	BIND_ENUM_CONSTANT(STRIKE);
	BIND_ENUM_CONSTANT(POUNCE);
	BIND_ENUM_CONSTANT(PROJECTILE);
	BIND_SIMPLE(AttackDef, attack_name, Variant::STRING_NAME)
	BIND_PROP(AttackDef, kind, PropertyInfo(Variant::INT, "kind", PROPERTY_HINT_ENUM, "Strike,Pounce,Projectile"))
	BIND_SIMPLE(AttackDef, clip, Variant::STRING_NAME)
	BIND_SIMPLE(AttackDef, damage, Variant::FLOAT)
	BIND_PROP(AttackDef, damage_type, PropertyInfo(Variant::INT, "damage_type", PROPERTY_HINT_ENUM, "Blunt,Slash,Pierce,Bullet,Claw,Bite,Fire,Fall,Generic,Acid"))
	BIND_SIMPLE(AttackDef, reach, Variant::FLOAT)
	BIND_SIMPLE(AttackDef, min_range, Variant::FLOAT)
	BIND_PROP(AttackDef, cone_degrees, PropertyInfo(Variant::FLOAT, "cone_degrees", PROPERTY_HINT_RANGE, "5.0,180.0,1.0"))
	BIND_SIMPLE(AttackDef, contact_time, Variant::FLOAT)
	BIND_SIMPLE(AttackDef, recover_time, Variant::FLOAT)
	BIND_SIMPLE(AttackDef, cooldown, Variant::FLOAT)
	BIND_SIMPLE(AttackDef, knockback, Variant::FLOAT)
	BIND_SIMPLE(AttackDef, stagger, Variant::FLOAT)
	BIND_SIMPLE(AttackDef, lunge_speed, Variant::FLOAT)
	BIND_SIMPLE(AttackDef, projectile_speed, Variant::FLOAT)
	BIND_SIMPLE(AttackDef, projectile_gravity, Variant::FLOAT)
	BIND_SIMPLE(AttackDef, weight, Variant::FLOAT)
	BIND_SIMPLE(AttackDef, noise_radius, Variant::FLOAT)
	ClassDB::bind_method(D_METHOD("total_time"), &AttackDef::total_time);
}

// ---------------------------------------------------------------------------------------------------------
// EnemyDef

void EnemyDef::_bind_methods() {
	BIND_ENUM_CONSTANT(HUMANOID);
	BIND_ENUM_CONSTANT(QUADRUPED);
	BIND_ENUM_CONSTANT(HUNTER);
	BIND_ENUM_CONSTANT(TERRITORIAL);
	BIND_ENUM_CONSTANT(PREDATOR);
	BIND_ENUM_CONSTANT(SKITTISH);
	BIND_SIMPLE(EnemyDef, id, Variant::STRING_NAME)
	BIND_SIMPLE(EnemyDef, display_name, Variant::STRING)
	BIND_PROP(EnemyDef, archetype, PropertyInfo(Variant::INT, "archetype", PROPERTY_HINT_ENUM, "Humanoid,Quadruped"))
	BIND_PROP(EnemyDef, temperament, PropertyInfo(Variant::INT, "temperament", PROPERTY_HINT_ENUM, "Hunter,Territorial,Predator,Skittish"))
	BIND_PROP(EnemyDef, visual_scene, PropertyInfo(Variant::OBJECT, "visual_scene", PROPERTY_HINT_RESOURCE_TYPE, "PackedScene"))
	BIND_SIMPLE(EnemyDef, clips, Variant::DICTIONARY)
	BIND_SIMPLE(EnemyDef, visual_scale, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, visual_yaw_degrees, Variant::FLOAT)
	ADD_GROUP("Body", "");
	BIND_SIMPLE(EnemyDef, capsule_radius, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, capsule_height, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, max_health, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, armor, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, resistances, Variant::DICTIONARY)
	BIND_SIMPLE(EnemyDef, head_multiplier, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, limb_multiplier, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, head_height, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, limb_height, Variant::FLOAT)
	ADD_GROUP("Movement", "");
	BIND_SIMPLE(EnemyDef, walk_speed, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, run_speed, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, turn_speed, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, acceleration, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, wander_radius, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, step_height, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, walk_clip_speed, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, stalk_clip_speed, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, run_clip_speed, Variant::FLOAT)
	ADD_GROUP("Senses", "");
	BIND_SIMPLE(EnemyDef, vision_range, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, vision_angle_deg, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, notice_time, Variant::FLOAT)
	BIND_PROP(EnemyDef, hearing_scale, PropertyInfo(Variant::FLOAT, "hearing_scale", PROPERTY_HINT_RANGE, "0.0,2.0,0.05"))
	BIND_SIMPLE(EnemyDef, smell_range, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, lose_interest_time, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, search_time, Variant::FLOAT)
	ADD_GROUP("Combat", "");
	BIND_PROP(EnemyDef, attacks, PropertyInfo(Variant::ARRAY, "attacks", PROPERTY_HINT_TYPE_STRING, "24/17:AttackDef"))
	BIND_SIMPLE(EnemyDef, flinch_time, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, flinch_damage, Variant::FLOAT)
	BIND_PROP(EnemyDef, flee_health_fraction, PropertyInfo(Variant::FLOAT, "flee_health_fraction", PROPERTY_HINT_RANGE, "0.0,1.0,0.05"))
	BIND_SIMPLE(EnemyDef, territory_radius, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, alert_radius, Variant::FLOAT)
	ADD_GROUP("Sound", "");
	BIND_SIMPLE(EnemyDef, sounds, Variant::DICTIONARY)
	BIND_SIMPLE(EnemyDef, voice_pitch, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, voice_range, Variant::FLOAT)
	ADD_GROUP("Blood", "");
	BIND_SIMPLE(EnemyDef, blood_amount, Variant::FLOAT)
	BIND_SIMPLE(EnemyDef, blood_colour, Variant::COLOR)
	ADD_GROUP("Display", "");
	BIND_SIMPLE(EnemyDef, show_health_bar, Variant::BOOL)
	BIND_SIMPLE(EnemyDef, health_bar_scale, Variant::FLOAT)
	ADD_GROUP("Death and drops", "");
	BIND_SIMPLE(EnemyDef, corpse_seconds, Variant::FLOAT)
	BIND_PROP(EnemyDef, loot, PropertyInfo(Variant::ARRAY, "loot", PROPERTY_HINT_TYPE_STRING, "27:"))
	ClassDB::bind_method(D_METHOD("pick_attack", "distance", "cooldowns"), &EnemyDef::pick_attack);
	ClassDB::bind_method(D_METHOD("max_reach"), &EnemyDef::max_reach);
	ClassDB::bind_method(D_METHOD("close_in_distance"), &EnemyDef::close_in_distance);
}

Ref<AttackDef> EnemyDef::pick_attack(double p_distance, const Dictionary &p_cooldowns) const {
	std::vector<Ref<AttackDef>> candidates;
	double total = 0.0;
	for (int i = 0; i < attacks.size(); i++) {
		Ref<AttackDef> attack = attacks[i];
		if (attack.is_null() || p_distance > attack->reach || p_distance < attack->min_range) {
			continue;
		}
		if ((double)p_cooldowns.get(attack->attack_name, 0.0) > 0.0) {
			continue;
		}
		candidates.push_back(attack);
		total += std::fmax(attack->weight, 0.0);
	}
	if (candidates.empty()) {
		return Ref<AttackDef>();
	}
	double roll = UtilityFunctions::randf() * total;
	for (const Ref<AttackDef> &attack : candidates) {
		roll -= std::fmax(attack->weight, 0.0);
		if (roll <= 0.0) {
			return attack;
		}
	}
	return candidates.back();
}

// The longest reach of any attack: how close the enemy must get before it can strike.
double EnemyDef::max_reach() const {
	double reach = 0.0;
	for (int i = 0; i < attacks.size(); i++) {
		Ref<AttackDef> attack = attacks[i];
		if (attack.is_valid()) {
			reach = std::fmax(reach, attack->reach);
		}
	}
	return reach;
}

// How close a chasing enemy walks up before it stops and strikes: inside the shortest reach of the attacks it can use point blank.
double EnemyDef::close_in_distance() const {
	double shortest = INFINITY;
	for (int i = 0; i < attacks.size(); i++) {
		Ref<AttackDef> attack = attacks[i];
		if (attack.is_valid() && attack->min_range <= 0.0) {
			shortest = std::fmin(shortest, attack->reach);
		}
	}
	if (std::isinf(shortest)) {
		shortest = max_reach();
	}
	return shortest * 0.75;
}

// ---------------------------------------------------------------------------------------------------------
// EnemyNoise

void EnemyNoise::_bind_methods() {
	ClassDB::bind_static_method("EnemyNoise", D_METHOD("emit", "tree", "position", "radius", "source"), &EnemyNoise::emit, DEFVAL(Variant()));
}

// A sound in the world that enemies may react to: every enemy in range hears it (hear_noise()), whatever its senses face.
int EnemyNoise::emit(SceneTree *p_tree, const Vector3 &p_position, double p_radius, Object *p_source) {
	if (p_tree == nullptr || p_radius <= 0.0) {
		return 0;
	}
	int heard = 0;
	const TypedArray<Node> enemies = p_tree->get_nodes_in_group("enemies");
	for (int i = 0; i < enemies.size(); i++) {
		Node *enemy = Object::cast_to<Node>((Object *)enemies[i]);
		if (enemy == nullptr || enemy == p_source || !enemy->has_method("hear_noise")) {
			continue;
		}
		Node3D *body = Object::cast_to<Node3D>(enemy);
		if (body != nullptr && (double)body->get_global_position().distance_to(p_position) <= p_radius) {
			enemy->call("hear_noise", p_position, p_radius, p_source);
			heard += 1;
		}
	}
	return heard;
}

// ---------------------------------------------------------------------------------------------------------
// BloodDecal

Ref<Texture2D> BloodDecal::_texture;
std::vector<uint64_t> BloodDecal::_alive;

void BloodDecal::_bind_methods() {
	ClassDB::bind_static_method("BloodDecal", D_METHOD("spawn", "parent", "point", "up", "radius", "colour", "grow", "life"), &BloodDecal::spawn, DEFVAL(Color(0.3f, 0.015f, 0.015f)), DEFVAL(0.6), DEFVAL(90.0));
	ClassDB::bind_static_method("BloodDecal", D_METHOD("_blotch"), &BloodDecal::_blotch);
	ClassDB::bind_method(D_METHOD("_on_exiting"), &BloodDecal::_on_exiting);
}

static const int BLOOD_MAX_ALIVE = 48;
static const int BLOOD_TEXTURE_SIZE = 128;

// A pool or splat of `radius` metres at `point` on ground whose up is `up`: it grows over `grow` seconds and goes after `life`.
BloodDecal *BloodDecal::spawn(Node *p_parent, const Vector3 &p_point, const Vector3 &p_up, double p_radius, const Color &p_colour, double p_grow, double p_life) {
	if (p_parent == nullptr || !p_parent->is_inside_tree()) {
		return nullptr;
	}
	while ((int)_alive.size() >= BLOOD_MAX_ALIVE) {
		const uint64_t oldest = _alive.front();
		_alive.erase(_alive.begin());
		if (Object *old = live(oldest)) {
			Object::cast_to<Node>(old)->queue_free();
		}
	}
	BloodDecal *decal = memnew(BloodDecal);
	decal->set_texture(Decal::TEXTURE_ALBEDO, _blotch());
	decal->set_modulate(Color(p_colour.r, p_colour.g, p_colour.b, 1.0f));
	decal->set_albedo_mix(1.0f);
	decal->set_upper_fade(0.2f);
	decal->set_lower_fade(0.2f);
	decal->set_size(Vector3((real_t)(p_radius * 0.3), 0.9f, (real_t)(p_radius * 0.3)));
	p_parent->add_child(decal);
	decal->set_global_position(p_point + p_up * 0.35f);
	// (on a slope or another part of a planet: the decal's down is the ground's down)
	if (p_up.dot(Vector3(0, 1, 0)) < 0.999f) {
		decal->set_global_basis(Basis(Quaternion(Vector3(0, 1, 0), p_up.normalized())));
	}
	decal->rotate(p_up.normalized(), (real_t)(UtilityFunctions::randf() * Math_TAU));
	_alive.push_back(decal->get_instance_id());
	Ref<Tween> tween = decal->create_tween();
	tween->tween_property(decal, "size", Vector3((real_t)(p_radius * 2.0), 0.9f, (real_t)(p_radius * 2.0)), std::fmax(p_grow, 0.05))->set_trans(Tween::TRANS_QUAD)->set_ease(Tween::EASE_OUT);
	tween->tween_property(decal, "modulate", Color(p_colour.r * 0.55f, p_colour.g * 0.4f, p_colour.b * 0.4f, 1.0f), p_life * 0.5);
	tween->tween_property(decal, "modulate:a", 0.0, p_life * 0.5);
	tween->connect("finished", Callable(decal, "queue_free"));
	decal->connect("tree_exiting", Callable(decal, "_on_exiting"));
	return decal;
}

void BloodDecal::_on_exiting() {
	const uint64_t me = get_instance_id();
	_alive.erase(std::remove(_alive.begin(), _alive.end(), me), _alive.end());
}

// One irregular blotch (a few lobes, ragged edge), made once.
Ref<Texture2D> BloodDecal::_blotch() {
	if (_texture.is_valid()) {
		return _texture;
	}
	Ref<FastNoiseLite> noise;
	noise.instantiate();
	noise->set_seed(77);
	noise->set_frequency(0.045f);
	noise->set_fractal_octaves(4);
	Ref<Image> image = Image::create(BLOOD_TEXTURE_SIZE, BLOOD_TEXTURE_SIZE, false, Image::FORMAT_RGBA8);
	for (int y = 0; y < BLOOD_TEXTURE_SIZE; y++) {
		for (int x = 0; x < BLOOD_TEXTURE_SIZE; x++) {
			const Vector2 p = Vector2((real_t)x, (real_t)y) / (real_t)BLOOD_TEXTURE_SIZE * 2.0f - Vector2(1, 1);
			const double radius = (double)p.length();
			const double ragged = 0.78 + 0.22 * (double)noise->get_noise_2d((real_t)(x * 1.3), (real_t)(y * 1.3)) * 2.0;
			const double edge = smoothstep_(ragged, ragged - 0.22, radius);
			const double drops = smoothstep_(0.62, 0.7, (double)noise->get_noise_2d((real_t)(x * 3.1 + 40.0), (real_t)(y * 3.1)) * 0.5 + 0.5);
			const double alpha = CLAMP(edge + drops * smoothstep_(1.0, 0.8, radius) * 0.7, 0.0, 1.0);
			image->set_pixel(x, y, Color(1.0f, 1.0f, 1.0f, (float)alpha));
		}
	}
	_texture = ImageTexture::create_from_image(image);
	return _texture;
}

// ---------------------------------------------------------------------------------------------------------
// EnemyProjectile

void EnemyProjectile::_bind_methods() {
	BIND_SIMPLE(EnemyProjectile, velocity, Variant::VECTOR3)
	BIND_SIMPLE(EnemyProjectile, gravity, Variant::FLOAT)
	BIND_PROP(EnemyProjectile, info, PropertyInfo(Variant::OBJECT, "info", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "DamageInfo"))
	BIND_SIMPLE(EnemyProjectile, lifetime, Variant::FLOAT)
	BIND_SIMPLE(EnemyProjectile, splash_colour, Variant::COLOR)
	ClassDB::bind_method(D_METHOD("get_shooter"), &EnemyProjectile::get_shooter);
	ClassDB::bind_method(D_METHOD("set_shooter", "value"), &EnemyProjectile::set_shooter);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "shooter", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "Node"), "set_shooter", "get_shooter");
	ClassDB::bind_static_method("EnemyProjectile", D_METHOD("launch", "parent", "from", "aim_at", "speed", "damage_info", "from_node", "arc_gravity"), &EnemyProjectile::launch, DEFVAL(12.0));
	ClassDB::bind_static_method("EnemyProjectile", D_METHOD("aim_velocity", "from", "aim_at", "speed", "g"), &EnemyProjectile::aim_velocity);
}

Object *EnemyProjectile::get_shooter() const { return live(shooter_id); }
void EnemyProjectile::set_shooter(Object *p_value) { shooter_id = p_value != nullptr ? p_value->get_instance_id() : 0; }

// A lobbed blob (acid, spit) from a ranged enemy.
EnemyProjectile *EnemyProjectile::launch(Node *p_parent, const Vector3 &p_from, const Vector3 &p_aim_at, double p_speed, const Ref<DamageInfo> &p_damage_info, Object *p_from_node, double p_arc_gravity) {
	EnemyProjectile *shot = memnew(EnemyProjectile);
	shot->info = p_damage_info;
	shot->set_shooter(p_from_node);
	shot->gravity = p_arc_gravity;
	MeshInstance3D *mesh = memnew(MeshInstance3D);
	Ref<SphereMesh> sphere;
	sphere.instantiate();
	sphere->set_radius(0.09f);
	sphere->set_height(0.18f);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(shot->splash_colour);
	material->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
	material->set_emission(shot->splash_colour);
	material->set_emission_energy_multiplier(1.6f);
	sphere->set_material(material);
	mesh->set_mesh(sphere);
	mesh->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	shot->add_child(mesh);
	p_parent->add_child(shot);
	shot->set_global_position(p_from);
	shot->velocity = aim_velocity(p_from, p_aim_at, p_speed, p_arc_gravity);
	return shot;
}

// The launch velocity that lands on `aim_at` at roughly `speed` (the lower arc; a straight line when out of range).
Vector3 EnemyProjectile::aim_velocity(const Vector3 &p_from, const Vector3 &p_aim_at, double p_speed, double p_g) {
	const Vector3 to = p_aim_at - p_from;
	const Vector3 flat(to.x, 0.0f, to.z);
	const double d = (double)flat.length();
	if (d < 0.01) {
		return Vector3(0, 1, 0) * (real_t)p_speed;
	}
	const double h = (double)to.y;
	const double s2 = p_speed * p_speed;
	const double disc = s2 * s2 - p_g * (p_g * d * d + 2.0 * h * s2);
	const double angle = disc < 0.0 ? std::atan2(h, d) : std::atan2(s2 - std::sqrt(disc), p_g * d);
	return flat.normalized() * (real_t)(p_speed * std::cos(angle)) + Vector3(0, 1, 0) * (real_t)(p_speed * std::sin(angle));
}

void EnemyProjectile::_physics_process(double p_delta) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	lifetime -= p_delta;
	if (lifetime <= 0.0) {
		queue_free();
		return;
	}
	const Vector3 from = get_global_position();
	velocity.y -= (real_t)(gravity * p_delta);
	const Vector3 to = from + velocity * (real_t)p_delta;
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(from, to, 1 | 2);
	if (CollisionObject3D *shooter = Object::cast_to<CollisionObject3D>(get_shooter())) {
		TypedArray<RID> excluded;
		excluded.push_back(shooter->get_rid());
		query->set_exclude(excluded);
	}
	const Dictionary hit = get_world_3d()->get_direct_space_state()->intersect_ray(query);
	if (hit.is_empty()) {
		set_global_position(to);
		return;
	}
	const Vector3 hit_position = hit["position"];
	const Vector3 hit_normal = hit["normal"];
	set_global_position(hit_position);
	Node *collider = Object::cast_to<Node>((Object *)hit["collider"]);
	Health *health = collider != nullptr ? Object::cast_to<Health>(collider->get_node_or_null("Health")) : nullptr;
	if (health != nullptr && info.is_valid()) {
		Ref<DamageInfo> blow = info->duplicate_at(hit_position, hit_normal, velocity.normalized());
		if (health->apply_hit(blow) > 0.0 && collider->has_method("hit")) {
			collider->call("hit", velocity.normalized() * (real_t)(info->knockback * 78.0));
		}
	}
	BloodDecal::spawn(get_parent(), get_global_position(), hit_normal, 0.35, splash_colour, 0.3, 25.0);
	queue_free();
}

// ---------------------------------------------------------------------------------------------------------
// EnemyVisual

void EnemyVisual::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_root"), &EnemyVisual::get_root);
	ClassDB::bind_method(D_METHOD("set_root", "value"), &EnemyVisual::set_root);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "root", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "Node3D"), "set_root", "get_root");
	ClassDB::bind_method(D_METHOD("get_player"), &EnemyVisual::get_player);
	ClassDB::bind_method(D_METHOD("set_player", "value"), &EnemyVisual::set_player);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "player", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "AnimationPlayer"), "set_player", "get_player");
	BIND_PROP(EnemyVisual, clips, PropertyInfo(Variant::DICTIONARY, "clips", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE))
	BIND_PROP(EnemyVisual, current, PropertyInfo(Variant::STRING_NAME, "current", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE))
	ClassDB::bind_method(D_METHOD("setup", "model", "anim_player", "clip_map"), &EnemyVisual::setup);
	ClassDB::bind_method(D_METHOD("resolve", "logical"), &EnemyVisual::resolve);
	ClassDB::bind_method(D_METHOD("has_clip", "logical"), &EnemyVisual::has_clip);
	ClassDB::bind_method(D_METHOD("length_of", "logical"), &EnemyVisual::length_of);
	ClassDB::bind_method(D_METHOD("play", "logical", "speed", "blend"), &EnemyVisual::play, DEFVAL(1.0), DEFVAL(0.2));
	ClassDB::bind_method(D_METHOD("stop"), &EnemyVisual::stop);
}

Node3D *EnemyVisual::get_root() const { return Object::cast_to<Node3D>(live(_root_id)); }
AnimationPlayer *EnemyVisual::get_player() const { return Object::cast_to<AnimationPlayer>(live(_player_id)); }

void EnemyVisual::setup(Node3D *p_model, AnimationPlayer *p_anim_player, const Dictionary &p_clip_map) {
	set_root(p_model);
	set_player(p_anim_player);
	clips = p_clip_map;
}

StringName EnemyVisual::resolve(const StringName &p_logical) const {
	AnimationPlayer *player = get_player();
	if (player == nullptr) {
		return StringName();
	}
	std::vector<StringName> order;
	order.push_back(p_logical);
	static const char *const RUN[2] = { "walk", "idle" };
	static const char *const WALK[2] = { "run", "idle" };
	static const char *const STALK[2] = { "walk", "idle" };
	if (p_logical == StringName("run")) {
		order.insert(order.end(), { StringName(RUN[0]), StringName(RUN[1]) });
	} else if (p_logical == StringName("walk")) {
		order.insert(order.end(), { StringName(WALK[0]), StringName(WALK[1]) });
	} else if (p_logical == StringName("stalk")) {
		order.insert(order.end(), { StringName(STALK[0]), StringName(STALK[1]) });
	} else if (p_logical != StringName("hit") && p_logical != StringName("death")) {
		order.push_back(StringName("idle"));
	}
	for (const StringName &name : order) {
		const StringName animation_name = clips.get(name, StringName());
		if (animation_name != StringName() && player->has_animation(animation_name)) {
			return animation_name;
		}
	}
	return StringName();
}

bool EnemyVisual::has_clip(const StringName &p_logical) const {
	return resolve(p_logical) != StringName();
}

// Seconds the clip lasts at speed 1 (0 if there is none).
double EnemyVisual::length_of(const StringName &p_logical) const {
	const StringName animation_name = resolve(p_logical);
	return animation_name != StringName() ? (double)get_player()->get_animation(animation_name)->get_length() : 0.0;
}

// Plays `logical` (a looping clip keeps going if it is already the current one). Returns how long it lasts at `speed`.
double EnemyVisual::play(const StringName &p_logical, double p_speed, double p_blend) {
	const StringName animation_name = resolve(p_logical);
	if (animation_name == StringName()) {
		return 0.0;
	}
	AnimationPlayer *player = get_player();
	const Ref<Animation> animation = player->get_animation(animation_name);
	if (current == p_logical && player->is_playing() && animation->get_loop_mode() != Animation::LOOP_NONE) {
		player->set_speed_scale((float)p_speed);
		return (double)animation->get_length() / std::fmax(p_speed, 0.01);
	}
	current = p_logical;
	player->play(animation_name, p_blend, (float)p_speed);
	return (double)animation->get_length() / std::fmax(p_speed, 0.01);
}

void EnemyVisual::stop() {
	if (AnimationPlayer *player = get_player()) {
		player->pause();
	}
}
