// PlanetLab: the checks that need no scene of their own (was tests/manual/planet/planet_lab_checks.gd).
#include "planet_lab_native.h"

#include "planet_scatter_script_native.h"
#include "planet_surface_script_native.h"
#include "planet_tile_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/cylinder_shape3d.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/static_body3d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

bool has_arg(const char *p_name) {
	return OS::get_singleton()->get_cmdline_user_args().has(p_name);
}

Vector3 random_direction(const Ref<RandomNumberGenerator> &p_rng) {
	const real_t x = (real_t)p_rng->randfn(); // (one at a time: C++ does not fix the order of a call's arguments)
	const real_t y = (real_t)p_rng->randfn();
	const real_t z = (real_t)p_rng->randfn();
	return Vector3(x, y, z).normalized();
}

// The first child of the planet that is of a class, or null.
Node *child_of_class(Node *p_parent, const char *p_class) {
	for (int i = 0; i < p_parent->get_child_count(); i++) {
		if (p_parent->get_child(i)->is_class(p_class)) {
			return p_parent->get_child(i);
		}
	}
	return nullptr;
}

} // namespace

// `--water-check` (headless): water of the crust (rivers and lakes) over a spread of points: some, not everywhere, rarely over the sea or under the ground.
bool PlanetLab::water_check() {
	if (!has_arg("--water-check")) {
		return false;
	}
	Ref<PlanetSettings> made;
	made.instantiate();
	made->set_hydrology_on(true);
	made->set_drainage_cells(96); // (the crust cuts the rivers along the drainage)
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	for (int i = 0; i < args.size(); i++) {
		if (args[i].begins_with("--seed=")) {
			made->set_world_seed(args[i].trim_prefix("--seed=").to_int());
		} else if (args[i].begins_with("--radius=")) {
			made->set_radius(args[i].trim_prefix("--radius=").to_float());
		}
	}
	const Ref<PlanetNoise> noise = PlanetNoise::create(made);
	int64_t points = 0, wet = 0, over_sea = 0, under_ground = 0;
	Vector3 widest;
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(made->get_world_seed());
	for (int index = 0; index < 40000; index++) {
		const Vector3 dir = random_direction(rng);
		const double ground = noise->height(dir.x, dir.y, dir.z);
		points++;
		const double level = noise->water_at(dir, ground);
		if (level > -INFINITY) {
			wet++;
			widest = dir;
			if (ground < 0.0) {
				over_sea++;
			}
			if (level < ground - 0.31) {
				under_ground++;
			}
		}
	}
	const String verdict = wet > 0 && wet < points / 3 && over_sea + under_ground <= points / 100 ? "PASS" : "FAIL";
	UtilityFunctions::print(vformat("WATER_CHECK %s points=%d wet=%d over_sea=%d under_ground=%d", verdict, points, wet, over_sea, under_ground));
	UtilityFunctions::print(vformat("RIVER_AT %f,%f,%f", widest.x, widest.y, widest.z));
	get_tree()->quit();
	return true;
}

// `--spawn-check` (headless): wherever a start is asked for (the sea included), the character is put on solid ground.
bool PlanetLab::spawn_check() {
	if (!has_arg("--spawn-check")) {
		return false;
	}
	Ref<PlanetSettings> made;
	made.instantiate();
	made->set_drainage_cells(96);
	made->set_world_seed(7);
	const Ref<PlanetNoise> noise = PlanetNoise::create(made);
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(7);
	int64_t failed = 0, moved = 0;
	for (int index = 0; index < 120; index++) {
		const Vector3 dir = random_direction(rng);
		const Vector3 spot = noise->solid_spawn(dir);
		if (!noise->is_solid_ground(spot)) {
			failed++;
		}
		if (spot.distance_to(dir) > 1.0e-7) {
			moved++;
		}
	}
	UtilityFunctions::print(vformat("SPAWN_CHECK %s starts=120 moved=%d not_solid=%d", failed == 0 ? "PASS" : "FAIL", moved, failed));
	get_tree()->quit();
	return true;
}

// The collision shapes of the plants (the bodies named Plants on the tiles): trunks, thick low limbs and rocks.
Dictionary PlanetLab::plant_shapes(Node *p_node) {
	Dictionary found;
	found["cylinders"] = 0;
	found["capsules"] = 0;
	found["boxes"] = 0;
	for (int i = 0; i < p_node->get_child_count(); i++) {
		Node *child = p_node->get_child(i);
		if (Object::cast_to<StaticBody3D>(child) != nullptr && child->get_name() == StringName("Plants")) {
			for (int j = 0; j < child->get_child_count(); j++) {
				const Ref<Shape3D> shape = Object::cast_to<CollisionShape3D>(child->get_child(j))->get_shape();
				const char *kind = nullptr;
				if (Object::cast_to<CylinderShape3D>(shape.ptr()) != nullptr) {
					kind = "cylinders";
				} else if (Object::cast_to<CapsuleShape3D>(shape.ptr()) != nullptr) {
					kind = "capsules";
				} else if (Object::cast_to<BoxShape3D>(shape.ptr()) != nullptr) {
					kind = "boxes";
				}
				if (kind != nullptr) {
					found[kind] = (int64_t)found[kind] + 1;
				}
			}
		} else {
			const Dictionary inner = plant_shapes(child);
			const Array keys = inner.keys();
			for (int64_t k = 0; k < keys.size(); k++) {
				found[keys[k]] = (int64_t)found[keys[k]] + (int64_t)inner[keys[k]];
			}
		}
	}
	return found;
}

// `--sway-check` (with --plants): at frame 200 the walker is put beside the nearest tree or shrub that can bend and held there; the check passes when that tree has
// been taken live and a branch of it was turned (PlanetSway).
void PlanetLab::sway_step() {
	if (!has_arg("--sway-check")) {
		return;
	}
	if (frame == 200) {
		double nearest = 1.0e9;
		const Array tiles = planet->get_surface()->get_tiles().values();
		for (int64_t t = 0; t < tiles.size(); t++) {
			PlanetTile *tile = Object::cast_to<PlanetTile>((Object *)tiles[t]);
			Node3D *holder = Object::cast_to<Node3D>((Object *)tile->get("plant_holder"));
			if (holder == nullptr || !holder->has_meta("sway_sets")) {
				continue;
			}
			const Array sets = holder->get_meta("sway_sets");
			for (int64_t s = 0; s < sets.size(); s++) {
				const Array kind = sets[s];
				const PackedFloat32Array buffer = kind[1];
				MultiMeshInstance3D *instance = Object::cast_to<MultiMeshInstance3D>((Object *)kind[0]);
				if (instance->get_multimesh()->get_mesh()->get_aabb().size.y > 3.5f) {
					continue; // (a shrub: its branches are within reach of the body)
				}
				for (int64_t index = 0; index < buffer.size() / 16; index++) {
					const Vector3 foot = holder->to_global(Vector3(buffer[index * 16 + 3], buffer[index * 16 + 7], buffer[index * 16 + 11]));
					const double gap = foot.distance_to(player->get_global_position());
					if (gap < nearest) {
						nearest = gap;
						sway_target = foot;
					}
				}
			}
		}
	}
	if (frame >= 200 && frame < 330 && sway_target != Vector3()) {
		player->set_global_position(sway_target + Vector3(0.45f, 0.3f, 0.0f)); // (the branches are at the body)
		player->set_velocity(Vector3());
	}
	Node *sway = nullptr;
	for (int i = 0; i < planet->get_child_count(); i++) {
		if (planet->get_child(i)->is_class("PlanetSway")) {
			sway = planet->get_child(i);
		}
	}
	if (sway != nullptr && frame > 210) {
		sway_worst = MAX(sway_worst, (double)sway->call("most_turned"));
	}
	if (sway != nullptr && frame >= 290 && frame < 330) {
		sway_drift = frame == 290 ? 0.0 : sway_drift;
		sway_drift = MAX(sway_drift, (double)sway->call("jitter")); // (the body stands still: no branch may keep moving)
	}
	if (frame == 330) {
		const int64_t live = sway == nullptr ? 0 : (int64_t)sway->call("live_count");
		const bool ok = sway != nullptr && live > 0 && sway_worst > 0.05 && sway_drift < 0.01;
		UtilityFunctions::print(vformat("SWAY_CHECK %s live=%d most_turned=%.2f rad still_jitter=%.4f rad/step nearest_tree=%.1f m", ok ? "PASS" : "FAIL", live, sway_worst, sway_drift,
				sway_target.distance_to(player->get_global_position())));
		get_tree()->quit(ok ? 0 : 1);
	}
}

// `--turf-check` (with --plants): after the walker has stood still for a while the short grass of the ground is made round them: thousands of tufts, no more than a
// ring's worth.
void PlanetLab::turf_step() {
	if (!has_arg("--turf-check") || frame != 600) {
		return;
	}
	Node *turf = nullptr;
	for (int i = 0; i < planet->get_child_count(); i++) {
		Node *node = planet->get_child(i);
		if (node->is_class("PlanetTurf") && !(bool)node->get("gravel")) { // (the grass, not the gravel)
			turf = node;
		}
	}
	const int64_t count = turf == nullptr ? 0 : (int64_t)turf->call("tuft_count");
	const bool ok = count > 3000 && count < 120000;
	UtilityFunctions::print(vformat("TURF_CHECK %s tufts=%d far_chunks=%d", ok ? "PASS" : "FAIL", count, turf == nullptr ? (int64_t)0 : (int64_t)turf->call("far_count")));
	get_tree()->quit(ok ? 0 : 1);
}

// `--guard-check` (with --grounded): at frame 400 the player is dropped 30 m into the crust; the crust guard must put them back on top within 100 frames.
void PlanetLab::guard_step() {
	if (!has_arg("--guard-check") || player == nullptr) {
		return;
	}
	if (frame == 400) {
		Vector3 at = player->get_global_position();
		at.y -= 30.0f;
		player->set_global_position(at);
	}
	if (frame != 500) {
		return;
	}
	Node *guard = child_of_class(planet, "PlanetCrustGuard");
	const Vector3 at = player->get_global_position();
	const double ground_height = planet->ground_at(at.x, at.z, at.y)["y"];
	const int64_t rescues = guard != nullptr ? (int64_t)guard->get("rescues") : -1;
	const bool ok = guard != nullptr && rescues >= 1 && at.y > ground_height - 10.0;
	UtilityFunctions::print(vformat("GUARD_CHECK %s rescues=%d below_ground=%.1f m", ok ? "PASS" : "FAIL", rescues, ground_height - at.y));
	get_tree()->quit(ok ? 0 : 1);
}

// `--fps`: how many triangles of the near-tree nodes belong to trees farther than the near range (a visibility range works on a whole node).
String PlanetLab::far_in_near() const {
	Camera3D *camera = planet->get_viewport()->get_camera_3d();
	if (camera == nullptr) {
		return String();
	}
	int64_t near_total = 0, far_total = 0, count = 0;
	const double limit = PlanetScatter::get_tree_full();
	const TypedArray<Node> nodes = planet->find_children("*", "MultiMeshInstance3D", true, false);
	for (int64_t i = 0; i < nodes.size(); i++) {
		MultiMeshInstance3D *node = Object::cast_to<MultiMeshInstance3D>((Object *)nodes[i]);
		const Ref<MultiMesh> multi = node->get_multimesh();
		if (multi.is_null() || multi->get_mesh().is_null() || (double)node->get_visibility_range_end() != limit) {
			continue;
		}
		const int64_t each = mesh_triangles(multi->get_mesh());
		if (each < 1500 || !node->is_visible_in_tree()) {
			continue;
		}
		const Vector3 centre = node->get_global_transform().xform(multi->get_aabb().get_center());
		if (camera->get_global_position().distance_to(centre) > limit + multi->get_aabb().size.length() * 0.5f) {
			continue; // (the node is out of range as a whole)
		}
		count++;
		for (int index = 0; index < multi->get_instance_count(); index++) {
			const Vector3 at = (node->get_global_transform() * multi->get_instance_transform(index)).origin;
			if (camera->get_global_position().distance_to(at) > limit) {
				far_total += each;
			} else {
				near_total += each;
			}
		}
	}
	return vformat("NEAR_TREES nodes=%d  triangles within %d m: %d  farther (drawn in full anyway): %d", count, (int64_t)limit, near_total, far_total);
}
