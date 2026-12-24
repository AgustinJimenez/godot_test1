#pragma once

// The enemies' checks and their lab (tests/manual/enemies, were GDScripts of the same names), each run by its scene:
//   godot --headless --path . res://tests/manual/enemies/<name>.tscn

#include "enemy_native.h"
#include "lab_check_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/input_event.hpp>

#include <vector>

namespace godot {

// A stand-in enemy for the noise check: counts the noises it hears.
class EnemyNoiseListener : public Node3D {
	GDCLASS(EnemyNoiseListener, Node3D)

protected:
	static void _bind_methods();

public:
	int heard = 0;
	void hear_noise(const Vector3 &p_position, double p_radius, Object *p_source) { heard++; }
};

// The damage layer: zones, resistances, armour, the hit and died signals, weapon fall-off, noise. DAMAGE_CHECK PASS / FAIL.
class EnemyDamageCheck : public LabCheck {
	GDCLASS(EnemyDamageCheck, LabCheck)
	int hits = 0;
	bool died = false;
	void on_hit(const Ref<DamageInfo> &p_info, double p_applied) { hits++; }
	void on_died() { died = true; }
	LabTask play() override;

protected:
	static void _bind_methods() {}
};

// The enemy AI on flat ground with no animation and no navmesh: decisions, senses, attacks, reactions. ENEMY_AI_CHECK PASS / FAIL.
class EnemyAICheck : public LabCheck {
	GDCLASS(EnemyAICheck, LabCheck)
	CharacterBody3D *player = nullptr;
	void player_at(const Vector3 &p_where);
	double player_health() const;
	Enemy *spawn(const Ref<EnemyDef> &p_def, const Vector3 &p_where, double p_facing_degrees = 0.0);
	LabTask play() override;

protected:
	static void _bind_methods() {}
};

// The enemies against the real Player: the pistol's stats hurt a zombie and the shot alerts a far one; a zombie reaches the player, hurts it and staggers
// it; an EnemySpawner fills its population; a killed enemy's loot becomes pickups. Run with --fixed-fps 60. ENEMY_ARENA_RESULT PASS / FAIL.
class EnemyArenaCheck : public LabCheck {
	GDCLASS(EnemyArenaCheck, LabCheck)
	bool staggered = false;
	void on_staggered(const Vector3 &p_velocity) { staggered = true; }
	LabTask play() override;

protected:
	static void _bind_methods() {}
};

// Loads the playable arena and lets it run for a while. ARENA_SMOKE PASS / FAIL.
class EnemyArenaSmoke : public LabCheck {
	GDCLASS(EnemyArenaSmoke, LabCheck)
	LabTask play() override;

protected:
	static void _bind_methods() {}
};

// Builds every definition in systems/enemies/defs/, checks that its body has every clip and sound the AI asks for, then lets each one fight a stand-in
// target for ten seconds. ENEMY_DEFS_CHECK PASS / FAIL.
class EnemyDefsCheck : public LabCheck {
	GDCLASS(EnemyDefsCheck, LabCheck)
	LabTask play() override;
	LabTask check_def(String p_id);

protected:
	static void _bind_methods() {}
};

// Prints what one enemy does next to a target: --enemy=deer.
class EnemyProbe : public LabCheck {
	GDCLASS(EnemyProbe, LabCheck)
	Enemy *enemy = nullptr;
	Health *health = nullptr;
	void on_state_changed(int p_from, int p_to);
	LabTask play() override;

protected:
	static void _bind_methods() {}
};

// Builds a zombie body and lists what it got (times, clips, bones); --skin: its materials.
class EnemyZombieBuildCheck : public LabCheck {
	GDCLASS(EnemyZombieBuildCheck, LabCheck)
	LabTask play() override;

protected:
	static void _bind_methods() {}
};

// A floor with a navmesh, a stand-in target and any enemies, to look at and to fight:
//   godot --path . res://tests/manual/enemies/enemy_lab.tscn -- --enemy=zombie_walker,zombie_runner --count=3
//   --still (no wandering) --calm (no target: they just idle / wander) --target=<metres in front of the first enemy> --clip=NAME (only that clip)
//   --distance=7 --look-y=1.0 --yaw=20 (the camera) --kill=N (everything dies at frame N: the corpses and the blood)
//   --capture=<png> --capture-frame=240, with --sheet=N --sheet-step=4: N pictures, one every 4 frames
// Keys: K kills all, Space applies a 30 damage bullet hit to the nearest enemy, N a noise at the target.
class EnemyLab : public Node3D {
	GDCLASS(EnemyLab, Node3D)
	String capture;
	int capture_frame = 240;
	int sheet = 0;
	int sheet_step = 4;
	int kill_at = -1;
	double distance = 7.0;
	double look_y = 1.0;
	double yaw = 20.0;
	int frame = 0;
	CharacterBody3D *target = nullptr;
	Camera3D *camera = nullptr;
	std::vector<ObjectID> enemies;

	void build_world();
	void spawn_enemies();
	std::vector<Enemy *> living() const;
	void kill_all();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _unhandled_key_input(const Ref<InputEvent> &p_event) override;
};

} // namespace godot
