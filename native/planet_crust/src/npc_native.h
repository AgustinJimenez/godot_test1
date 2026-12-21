#pragma once

// Native ports of the NPC helper classes (they were GDScript in components/): Perception, NPCController, WorldHealthBar.

#include "enemy_native.h"
#include "game_items_native.h"

#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/quad_mesh.hpp>

namespace godot {

class Perception : public Node {
	GDCLASS(Perception, Node)

public:
	double vision_range = 10.0;
	double vision_angle_deg = 60.0;
	double eye_height = 1.6;
	double target_height = 1.0;
	int line_of_sight_mask = 1;

protected:
	static void _bind_methods();

public:
#define PA(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(TYPE p_value) { NAME = p_value; }
	PA(vision_range, double)
	PA(vision_angle_deg, double)
	PA(eye_height, double)
	PA(target_height, double)
	PA(line_of_sight_mask, int)
#undef PA
	bool can_see(Node3D *p_target);
	bool can_hear(Node3D *p_target);
};

class NPCController : public Node {
	GDCLASS(NPCController, Node)

public:
	enum Disposition { FRIENDLY, NEUTRAL, SUSPICIOUS, HOSTILE };
	enum Behavior { IDLE, PATROL, INVESTIGATE, CHASE, ATTACK, SEARCH, FLEE };

	int initial_disposition = HOSTILE;
	int initial_behavior = PATROL;
	int disposition = HOSTILE;
	int behavior = PATROL;

protected:
	static void _bind_methods();

public:
	int get_initial_disposition() const { return initial_disposition; }
	void set_initial_disposition(int p_value) { initial_disposition = p_value; }
	int get_initial_behavior() const { return initial_behavior; }
	void set_initial_behavior(int p_value) { initial_behavior = p_value; }
	int get_disposition() const { return disposition; }
	void set_disposition_value(int p_value) { disposition = p_value; }
	int get_behavior() const { return behavior; }
	void set_behavior_value(int p_value) { behavior = p_value; }

	void _ready() override;
	void set_disposition(int p_value);
	void set_behavior(int p_value);
	bool is_hostile() const { return disposition == HOSTILE; }
	void become_hostile();
	void _update_hostile_group();
};

class WorldHealthBar : public Node3D {
	GDCLASS(WorldHealthBar, Node3D)

public:
	double max_visible_distance = 7.0;
	double damaged_reveal_time = 3.0;

private:
	double _damaged_time_left = 0.0;
	Node3D *_actor = nullptr;
	Health *_health = nullptr;
	NPCController *_npc_controller = nullptr;
	Ref<QuadMesh> _fill_mesh;
	MeshInstance3D *_fill = nullptr;

protected:
	static void _bind_methods();

public:
	double get_max_visible_distance() const { return max_visible_distance; }
	void set_max_visible_distance(double p_value) { max_visible_distance = p_value; }
	double get_damaged_reveal_time() const { return damaged_reveal_time; }
	void set_damaged_reveal_time(double p_value) { damaged_reveal_time = p_value; }

	void _ready() override;
	void _process(double p_delta) override;
	void _build_meshes();
	Ref<Material> _make_material(const Color &p_color);
	void _on_health_changed(double p_current, double p_max_value);
	void _refresh_current_health();
	void _on_damaged(double p_amount);
	void _on_died();
	void _refresh_fill(double p_current, double p_max_value);
};

} // namespace godot

VARIANT_ENUM_CAST(godot::NPCController::Disposition);
VARIANT_ENUM_CAST(godot::NPCController::Behavior);
