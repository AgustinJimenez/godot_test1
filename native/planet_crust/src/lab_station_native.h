#pragma once

// The stations of the general playground (they were GDScript in tests/manual/foot_ik_v2): teleport pads, the joint flash, the stun course, the dummy drops
// and the hit reactions. Each one's header comment in its .cpp says what it does and how to check it.

#include <godot_cpp/classes/area3d.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

#include <deque>
#include <map>
#include <vector>

namespace godot {

class LabTeleportPad : public Node3D {
	GDCLASS(LabTeleportPad, Node3D)

	String label_text = "TELEPORT";
	Color color = Color(0.2, 0.85, 1.0);
	Node3D *target = nullptr;
	Vector3 arrival_position; // used when has_arrival
	bool has_arrival = false;
	double arrival_yaw = 3.14159265358979323846;
	double lock_left = 0.0;

	void on_body_entered(Node *p_body);

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void _physics_process(double p_delta) override;
	void lock();

	void set_label_text(const String &p_value) { label_text = p_value; }
	String get_label_text() const { return label_text; }
	void set_color(const Color &p_value) { color = p_value; }
	Color get_color() const { return color; }
	void set_target(Node3D *p_value) { target = p_value; }
	Node3D *get_target() const { return target; }
	void set_arrival_position(const Vector3 &p_value) {
		arrival_position = p_value;
		has_arrival = true;
	}
	Vector3 get_arrival_position() const { return arrival_position; }
	void set_arrival_yaw(double p_value) { arrival_yaw = p_value; }
	double get_arrival_yaw() const { return arrival_yaw; }
};

class LabJointFlash : public Node3D {
	GDCLASS(LabJointFlash, Node3D)

	struct Flash {
		MeshInstance3D *node;
		double age;
	};
	int64_t flash_count = 0;
	Vector3 last_origin;
	Object *modifier = nullptr;
	Skeleton3D *skeleton = nullptr;
	std::map<String, Basis> animated_previous, final_previous;
	std::map<String, std::deque<double>> animated_turns;
	std::vector<Flash> flashes;

	void check(const StringName &p_side, const StringName &p_role);
	void check_body(const StringName &p_role);
	void spawn(const Vector3 &p_position);

protected:
	static void _bind_methods();

public:
	LabJointFlash *setup(Object *p_modifier, Skeleton3D *p_skeleton);
	void _process(double p_delta) override;
	int64_t get_flash_count() const { return flash_count; }
};

class LabStunCourse : public Node3D {
	GDCLASS(LabStunCourse, Node3D)

	struct Cylinder {
		Node3D *body;
		bool slide;
		Vector3 origin;
		double amplitude, speed, phase;
		Vector3 velocity;
		double omega;
		Area3D *area;
		double radius, height, next_hit;
	};
	Node3D *player = nullptr;
	bool checking = false, connected = false, nan = false;
	std::vector<Cylinder> cylinders;
	double time = 0.0, fastest = 0.0, immune_until = 0.0;
	int64_t frame = 0, stuns = 0, recoveries = 0, recovered_frame = -1;
	String verdict;
	Label *label = nullptr;
	Vector3 foot_min, foot_max;
	bool feet_seen = false;

	void add_cylinder(bool p_slide, const Vector3 &p_origin, double p_amplitude, double p_speed, double p_phase);
	bool touches(const Cylinder &p_cylinder) const;
	void on_touched(Node *p_body, int64_t p_index);
	void on_stunned(const Vector3 &p_impulse);
	void on_recovered();
	void measure();
	void update_label();
	void judge();
	void finish(const PackedStringArray &p_problems);

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void _physics_process(double p_delta) override;

	void set_player(Node3D *p_value) { player = p_value; }
	Node3D *get_player() const { return player; }
	void set_checking(bool p_value) { checking = p_value; }
	bool get_checking() const { return checking; }
};

// What the two dummy stations share: they act only while the lab character is near (`watch`), build one dummy at a time when `staggered`, and can be switched off.
class LabDummyStation : public Node3D {
	GDCLASS(LabDummyStation, Node3D)

protected:
	bool checking = false, staggered = false, nan = false;
	Node3D *watch = nullptr;
	double active_radius = 40.0, fastest = 0.0, lowest = 1.0e300;
	String character, verdict;
	int64_t frame = 0;
	Label *label = nullptr;
	Camera3D *view_camera = nullptr;
	int build_step = 0;

	static void _bind_methods();
	virtual Vector3 watch_point() const { return Vector3(); }
	virtual int build_steps() const { return 0; }
	virtual void build(int p_step) {}
	virtual void hud() {}
	void build_next();
	void add_hud(double p_y, const Color &p_color);
	Node3D *make_dummy();
	bool watched_near(double p_margin = 0.0) const;
	void measure(Node3D *p_dummy);
	void set_camera(const Vector3 &p_eye, const Vector3 &p_target);
	void finish(const PackedStringArray &p_problems, const String &p_prefix);

public:
	void _ready() override;
	void set_active(bool p_on);
	virtual bool is_busy() const { return false; }

	void set_checking(bool p_value) { checking = p_value; }
	bool get_checking() const { return checking; }
	void set_staggered(bool p_value) { staggered = p_value; }
	bool get_staggered() const { return staggered; }
	void set_watch(Node3D *p_value) { watch = p_value; }
	Node3D *get_watch() const { return watch; }
	void set_active_radius(double p_value) { active_radius = p_value; }
	double get_active_radius() const { return active_radius; }
	void set_character(const String &p_value) { character = p_value; }
	String get_character() const { return character; }
};

class LabDummyDrops : public LabDummyStation {
	GDCLASS(LabDummyDrops, LabDummyStation)

	struct Station {
		Node3D *dummy;
		Vector3 start;
		double push, timer, lowest, travel;
		String name, state;
		int64_t stuns, recoveries;
	};
	std::vector<Station> stations;

	void add_station(int p_index, const Vector3 &p_start, double p_push, const String &p_name);
	void reset(Station &p_station);
	void on_stunned(const Vector3 &p_impulse, int64_t p_index);
	void on_recovered(int64_t p_index);
	void on_got_up(int64_t p_index);
	void judge();

protected:
	static void _bind_methods();
	Vector3 watch_point() const override { return Vector3(10.5, 0.0, 0.0); }
	int build_steps() const override { return 4; }
	void build(int p_step) override;
	void hud() override { add_hud(128.0, Color(0.6, 0.95, 1.0)); }

public:
	LabDummyDrops() { active_radius = 40.0; }
	void _physics_process(double p_delta) override;
	void _process(double p_delta) override;
	bool is_busy() const override;
};

class LabHitReactions : public LabDummyStation {
	GDCLASS(LabHitReactions, LabDummyStation)

	struct Lane {
		Node3D *dummy = nullptr;
		String kind;
		Vector3 start;
		double speed = 0.0, x = 0.0, travel = 0.0, peak = 0.0;
		Node3D *body = nullptr;
		std::vector<Node *> shapes;
		double impulse_per_ms = 0.0, lift_base = 0.0, lift_per_ms = 0.0, offset_z = 0.0;
		bool spent = false, pending_reset = false;
		int64_t stuns = 0, staggers = 0, recoveries = 0;
	};
	struct Pad {
		Node3D *dummy = nullptr;
		Vector3 start;
		Node3D *area = nullptr;
		Ref<StandardMaterial3D> material;
		double time = 0.0, timer = 0.0, travel = 0.0, peak_height = 0.0;
		String state = "stand";
		int64_t stuns = 0, recoveries = 0;
	};
	struct Crate {
		Node3D *body;
		Transform3D home;
		double moved;
	};
	std::vector<Lane> lanes;
	Pad pad;
	bool has_pad = false, started = false;
	std::vector<Crate> crates;
	double cycle_t = 0.0, best_pad = 0.0, best_crate = 0.0;
	std::vector<double> best_travel, best_peak;

	void add_lane(const String &p_kind, double p_x, double p_speed);
	void add_pad();
	void place_hitter(Lane &p_lane);
	void on_touched(Node *p_body, int64_t p_index);
	void on_lane_stunned(const Vector3 &p_impulse, int64_t p_index);
	void on_lane_staggered(const Vector3 &p_velocity, int64_t p_index);
	void on_lane_recovered(int64_t p_index);
	void on_pad_stunned(const Vector3 &p_impulse);
	void on_pad_recovered();
	void on_pad_got_up();
	void reset_crates();
	bool any_stunned() const;
	void step_pad(double p_delta);
	void judge();
	void update_view_camera();

protected:
	static void _bind_methods();
	Vector3 watch_point() const override { return Vector3(25.0, 0.0, -10.0); }
	int build_steps() const override;
	void build(int p_step) override;
	void hud() override { add_hud(160.0, Color(1.0, 0.8, 0.6)); }

public:
	LabHitReactions() { active_radius = 70.0; }
	void _physics_process(double p_delta) override;
	bool is_busy() const override { return any_stunned(); }
};

} // namespace godot
