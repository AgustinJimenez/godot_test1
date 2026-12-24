// The checks of tests/manual/world that walk a player: into the sea, and over slopes with the foot IK graded.
#include "check_world_native.h"

#include "flat_world_level_native.h"
#include "foot_ik_modifier_native.h"
#include "foot_ik_v2_install_native.h"
#include "planet_support_native.h"
#include "player_body_native.h"

#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace {

double flat_distance(const Vector3 &p_a, const Vector3 &p_b) {
	return Vector2(p_a.x - p_b.x, p_a.z - p_b.z).length();
}

void turn_to(Node3D *p_node, double p_yaw) {
	Vector3 turned = p_node->get_rotation();
	turned.y = p_yaw;
	p_node->set_rotation(turned);
}

} // namespace

void WorldWaterWalkCheck::_ready() {
	callable_mp(this, &WorldWaterWalkCheck::begin).call_deferred();
}

LabTask WorldWaterWalkCheck::play() {
	const double min_speed = 0.4;
	const int seconds = 14;
	Input *input = Input::get_singleton();
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://levels/procedural_world.tscn");
	ProceduralWorldLevel *level = Object::cast_to<ProceduralWorldLevel>(scene->instantiate());
	add_child(level);
	ProceduralWorld *world = level->get_world();
	world->get_settings()->set_world_seed(lab_argument("--seed", "4242").to_int());
	world->rebuild();
	Player *player = Object::cast_to<Player>(level->get_player());
	Vector2 at, down;
	if (!find_shore(world, at, down)) {
		UtilityFunctions::print("WORLD_WATER_WALK_CHECK FAIL no shore found");
		get_tree()->quit(1);
		co_return;
	}
	const Vector3 spot(at.x, world->ground_height(at.x, at.y) + 0.5, at.y);
	player->set_global_position(spot);
	player->set_velocity(Vector3());
	turn_to(player, Math::atan2(-down.x, -down.y));
	world->build_around(spot);
	co_await lab_physics_frames(this, 60);
	input->action_press("move_forward", 1.0);
	Vector3 last = player->get_global_position();
	int slow_seconds = 0;
	for (int second = 0; second < seconds; second++) {
		co_await lab_physics_frames(this, 60);
		const Vector3 now = player->get_global_position();
		const double speed = flat_distance(now, last);
		last = now;
		UtilityFunctions::print(vformat("  t=%2ds  speed %.2f m/s  y %.2f  swimming %s  floor %s", second + 1, speed, now.y, world->get_swim()->get_swimming(),
				player->is_on_floor()));
		slow_seconds += second >= 6 && speed < min_speed ? 1 : 0;
	}
	// deep water: let go of the keys (the swimmer must stop), then swim off again from standing
	bool failed = slow_seconds > 0;
	if (world->get_swim()->get_swimming()) {
		input->action_release("move_forward");
		const Vector3 stop_from = player->get_global_position();
		co_await lab_physics_frames(this, 180);
		const Vector3 velocity = player->get_velocity();
		UtilityFunctions::print(vformat("  keys released for 3 s: drifted %.2f m, speed now %.2f", flat_distance(player->get_global_position(), stop_from),
				Vector2(velocity.x, velocity.z).length()));
		const Vector3 restart_from = player->get_global_position();
		input->action_press("move_forward", 1.0);
		co_await lab_physics_frames(this, 180);
		const double restarted = flat_distance(player->get_global_position(), restart_from);
		UtilityFunctions::print(vformat("  forward again for 3 s: moved %.2f m", restarted));
		failed = failed || restarted < 1.0;
	}
	// from a standstill in deep water (a jump in, a teleport): can the player start swimming?
	input->action_release("move_forward");
	const Vector2 deep_at = at + down * 120.0;
	player->set_global_position(Vector3(deep_at.x, world->get_settings()->get_sea_level() + 0.5, deep_at.y));
	player->set_velocity(Vector3());
	world->build_around(player->get_global_position());
	co_await lab_physics_frames(this, 120);
	const Vector3 from_rest = player->get_global_position();
	input->action_press("move_forward", 1.0);
	co_await lab_physics_frames(this, 180);
	const double start_moved = flat_distance(player->get_global_position(), from_rest);
	UtilityFunctions::print(vformat("  standing still in deep water, forward for 3 s: moved %.2f m (swimming %s)", start_moved, world->get_swim()->get_swimming()));
	failed = failed || start_moved < 1.0;
	input->action_release("move_forward");
	UtilityFunctions::print(vformat("WORLD_WATER_WALK_CHECK %s (%d slow seconds in the last %d)", failed ? "FAIL" : "PASS", slow_seconds, seconds - 6));
	get_tree()->quit(failed ? 1 : 0);
}

bool WorldWaterWalkCheck::find_shore(ProceduralWorld *p_world, Vector2 &r_at, Vector2 &r_down) {
	const Ref<TerrainNoise> noise = p_world->get_generator()->get_noise();
	const double sea = p_world->get_settings()->get_sea_level();
	for (int ring = 80; ring < 2500; ring += 40) {
		for (int index = 0; index < 24; index++) {
			const Vector2 at = Vector2::from_angle(Math_TAU * (double)index / 24.0 + (double)ring * 0.31) * (real_t)ring;
			const double h = noise->height(at.x, at.y);
			if (h < sea + 1.0 || h > sea + 3.0) {
				continue;
			}
			const double dx = noise->height(at.x + 2.0, at.y) - noise->height(at.x - 2.0, at.y);
			const double dz = noise->height(at.x, at.y + 2.0) - noise->height(at.x, at.y - 2.0);
			const Vector2 down = Vector2(-dx, -dz).normalized();
			const Vector2 ahead = at + down * 40.0;
			if (noise->height(ahead.x, ahead.y) < sea - 3.0) {
				r_at = at;
				r_down = down;
				return true;
			}
		}
	}
	return false;
}

void WorldIKCheck::_ready() {
	world = memnew(ProceduralWorld);
	Ref<WorldSettings> settings;
	settings.instantiate();
	settings->set_world_seed(lab_argument("--seed", "1337").to_int());
	world->set_settings(settings);
	world->set_realism(1.0);
	add_child(world);
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://actors/player/player.tscn");
	player = Object::cast_to<Player>(scene->instantiate());
	add_child(player);
	world->set_target(player);
	world->get_generator()->set_chunks_per_frame(8);
	FootIKV2InstallNative::install(player->body, player->skeleton)->set_enabled(lab_flag("--v2") && !lab_flag("--off"));
	player->skeleton->connect("skeleton_updated", callable_mp(this, &WorldIKCheck::sample_feet));
	callable_mp(this, &WorldIKCheck::begin).call_deferred();
}

LabTask WorldIKCheck::play() {
	const bool walk = lab_flag("--walk");
	// slope bands (TerrainNoise.slope, 0 flat .. 1 vertical)
	const Vector2 bands[4] = { Vector2(0.0, 0.08), Vector2(0.15, 0.3), Vector2(0.3, 0.5), Vector2(0.5, 0.62) };
	const Ref<TerrainNoise> noise = world->get_generator()->get_noise();
	UtilityFunctions::print(vformat("WORLD_IK_CHECK seed %d ik=%s", world->get_settings()->get_world_seed(), lab_flag("--v2") ? "v2" : (lab_flag("--off") ? "off" : "v1")));
	co_await stand_at(Vector2(2.0, 2.0), 0.0, false);
	std::vector<double> flat = foot_samples;
	std::sort(flat.begin(), flat.end());
	nominal = flat.empty() ? 0.0 : flat[flat.size() / 2];
	UtilityFunctions::print(vformat("  flat spawn: planted ankle %.3f m above the ground", nominal));
	for (const Vector2 &band : bands) {
		const std::vector<Vector2> spots = find_spots(band, 3);
		for (const Vector2 &spot : spots) {
			const double downhill = downhill_yaw(spot);
			co_await stand_at(spot, downhill, false);
			report(vformat("idle  slope %.2f facing downhill", noise->slope(spot.x, spot.y)));
			co_await stand_at(spot, downhill + Math_PI * 0.5, false);
			report(vformat("idle  slope %.2f across", noise->slope(spot.x, spot.y)));
			if (!walk) {
				continue;
			}
			for (const double turn : { 0.0, Math_PI, Math_PI * 0.5 }) {
				co_await stand_at(spot, downhill + turn, true);
				report(vformat("walk  slope %.2f yaw %+4.0f", noise->slope(spot.x, spot.y), Math::rad_to_deg(turn)));
			}
		}
	}
	UtilityFunctions::print(vformat("WORLD_IK_CHECK %s worst %.1f cm, %d of the graded runs over %.0f cm", failures == 0 ? "PASS" : "FAIL", worst_over_all * 100.0,
			failures, 8.0));
	get_tree()->quit(failures == 0 ? 0 : 1);
}

// The slope spots of a band: scattered land points (> 5 m above the sea) on rings 70 m apart.
std::vector<Vector2> WorldIKCheck::find_spots(const Vector2 &p_band, size_t p_count) const {
	std::vector<Vector2> spots;
	const Ref<TerrainNoise> noise = world->get_generator()->get_noise();
	for (int ring = 60; ring < 1400; ring += 70) {
		for (int index = 0; index < 12; index++) {
			const Vector2 at = Vector2::from_angle(Math_TAU * (double)index / 12.0 + (double)ring * 0.37) * (real_t)ring;
			if (noise->height(at.x, at.y) < world->get_settings()->get_sea_level() + 5.0) {
				continue;
			}
			const double steep = noise->slope(at.x, at.y);
			if (steep >= p_band.x && steep < p_band.y) {
				spots.push_back(at);
				if (spots.size() >= p_count) {
					return spots;
				}
			}
		}
	}
	return spots;
}

double WorldIKCheck::downhill_yaw(const Vector2 &p_at) const {
	const Ref<TerrainNoise> noise = world->get_generator()->get_noise();
	const double x = p_at.x, y = p_at.y;
	const double dx = noise->height(x + 1.0, y) - noise->height(x - 1.0, y);
	const double dz = noise->height(x, y + 1.0) - noise->height(x, y - 1.0);
	return Math::atan2(dx, dz); // Godot's forward is -Z
}

// Puts the player on the spot facing the yaw, lets it settle, then records both feet standing, or walking forward.
LabTask WorldIKCheck::stand_at(Vector2 p_at, double p_yaw, bool p_walking) {
	const Vector3 spot(p_at.x, world->get_generator()->get_noise()->height(p_at.x, p_at.y) + 0.4, p_at.y);
	player->set_global_position(spot);
	player->set_velocity(Vector3());
	turn_to(player, p_yaw);
	world->build_around(spot);
	co_await lab_physics_frames(this, 50);
	foot_samples.clear();
	if (p_walking) {
		Input::get_singleton()->action_press("move_forward", 1.0);
		co_await lab_physics_frames(this, 70);
		Input::get_singleton()->action_release("move_forward");
	} else {
		co_await lab_physics_frames(this, 20);
	}
}

// Every skeleton update (after all modifiers): both ankles against the real ground under them (a ray at the physics terrain, the surface the feet
// actually meet, not the smooth height formula).
void WorldIKCheck::sample_feet() {
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	for (const char *bone_name : { "LeftFoot", "RightFoot" }) {
		const int bone = player->skeleton->find_bone(bone_name);
		const Vector3 ankle = (player->skeleton->get_global_transform() * player->skeleton->get_bone_global_pose(bone)).origin;
		const Dictionary hit = space->intersect_ray(PhysicsRayQueryParameters3D::create(ankle + Vector3(0, 1, 0), ankle - Vector3(0, 3, 0), 1));
		if (!hit.is_empty()) {
			foot_samples.push_back((ankle - Vector3(hit["position"])).dot(Vector3(hit["normal"])));
		}
	}
}

// The worst float and sink of the recorded frames, against the flat ground's own height.
void WorldIKCheck::report(const String &p_title) {
	const double limit = 0.08; // m an ankle may be from its planted height
	double worst_float = 0.0, worst_sink = 0.0;
	for (const double sample : foot_samples) {
		worst_float = MAX(worst_float, sample - nominal);
		worst_sink = MIN(worst_sink, sample - nominal);
	}
	const bool bad = worst_float > limit || -worst_sink > limit;
	worst_over_all = MAX(worst_over_all, MAX(worst_float, -worst_sink));
	failures += bad ? 1 : 0;
	UtilityFunctions::print(vformat("  %s  %-34s float %+5.1f cm  sink %+5.1f cm  (%d samples)", bad ? "FAIL" : "ok  ", p_title, worst_float * 100.0,
			worst_sink * 100.0, (int64_t)foot_samples.size()));
}
