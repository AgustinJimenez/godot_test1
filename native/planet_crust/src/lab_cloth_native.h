#pragma once

// The cloth labs of tests/manual: a bench without a character, and the simulated clothes of the modular male Peasant outfit.

#include "gpu_cloth_native.h"
#include "lab_check_native.h"
#include "lab_stage_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/soft_body3d.hpp>

#include <deque>
#include <map>
#include <vector>

namespace godot {

class CharacterCreator;

// A cloth test bench: cloth hangs from a rail or a post while a cylinder moves through or inside it, to see how it reacts and to put numbers on it.
//   left    a flat piece hanging from a rail, a horizontal rod passing back and forth through it (the sliders' settings)
//   middle  a tube (a sleeve, a trouser leg) round a limb: a cylinder hinged at its top, swinging like a pendulum (the sliders' settings)
//   right   the same tube with the settings the game gives the shirt (ClothSetup for the shirt recipe, and the avatar's travel)
// Every change of a slider rebuilds them (many solver settings are read only at init). Numbers under the picture: how far the free end swings against the
// pinned end, and the clipping: how deep the cloth's particles get inside the cylinder (a particle rests about 6 mm outside it; "inside" counts those more than 2 mm in).
//   godot --path . res://tests/manual/cloth/cloth_lab.tscn [-- --shot=PNG --after=SECONDS --set=slider=value ... --side]   (--shot: a picture and the numbers, then quits)
// Keys: Space pauses the motion, R rebuilds, O turns the camera by itself. Drag to turn it, wheel to zoom.
class ClothBenchLab : public Node3D {
	GDCLASS(ClothBenchLab, Node3D)

	struct Settings {
		double stiffness, bend_stiffness, damping, max_travel, inertia;
		int iterations, substeps, pinned_rows;
	};
	struct Pose { // what the cloth of a frame was simulated against
		Vector3 rod;
		double angle;
	};
	struct Sample {
		double time, value;
	};
	struct Swatch {
		bool tube = false;
		Vector3 rod_rest;
		Node3D *holder = nullptr, *collider = nullptr, *visual = nullptr, *pivot = nullptr;
		GPUClothSolver *solver = nullptr; // (none: the engine's soft body)
		SoftBody3D *soft = nullptr;
		Skeleton3D *skeleton = nullptr;
		std::deque<Sample> swing, clipping; // over the last seconds: the free end against the pinned end; the deepest particle
	};
	struct Rod { // the cylinder's axis, in the holder's frame
		Vector3 from, along;
		double radius;
		double clearance(const Vector3 &p_point) const; // below 0: inside
	};

	std::map<String, double> values; // the sliders'
	std::map<String, Label *> labels;
	std::vector<Swatch> swatches;
	std::map<uint64_t, Pose> poses; // by process frame
	Label *readout = nullptr;
	Camera3D *camera = nullptr;
	String shot;
	double shot_after = 8.0, time = 0.0;
	bool paused = false, side_view = false, turning = false;
	double yaw = 0.0, pitch = 0.0, zoom = 1.0;

	void build_ui();
	void rebuild();
	Settings game_settings(const String &p_recipe) const;
	double rod_behind() const;
	Swatch make_holder(const String &p_name, double p_x);
	void add_swatch(const String &p_name, double p_x, const Settings &p_settings, bool p_tube);
	void add_soft_curtain(const String &p_name, double p_x);
	void move(double p_delta);
	Rod rod_of(const Swatch &p_swatch, const Pose &p_pose) const;
	String measure(int p_index);

	void on_slider(double p_value, const String &p_key);
	void on_drag_ended(bool p_changed);
	void on_pause();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
	void _unhandled_key_input(const Ref<InputEvent> &p_event) override;
};

// Isolated acceptance harness for the GPU cloth on the modular male Peasant outfit. The imported body and outfit own separate but compatible skeletons: the
// garments stay on theirs and a hidden copy of the body, the collider, is skinned into that frame. (Rebinding the garments distorted them: the two skeletons' bones of
// the same name have rest positions that differ by as much as 3.4 cm.)
//   godot --path . res://tests/manual/outfit_cloth/gpu_cloth_outfit_lab.tscn -- [capture=PNG] [settle_frames=N] [cloth=false] [debug=true] [yaw_degrees=D]
class OutfitClothLab : public Node {
	GDCLASS(OutfitClothLab, Node)

	Node *creator = nullptr;
	Skeleton3D *body_skeleton = nullptr, *outfit_skeleton = nullptr;
	double time = 0.0;
	bool ready = false;
	LabTask task;

	LabTask play();
	bool setup();
	void add_solvers(MeshInstance3D *p_shirt, MeshInstance3D *p_pants, MeshInstance3D *p_body);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
};

// The Peasant outfit's coverage, three figures side by side: the body in red, the clothes in blue, both. Drag to turn, wheel to zoom.
class OutfitCoverageViewer : public Node3D {
	GDCLASS(OutfitCoverageViewer, Node3D)

	Camera3D *camera = nullptr;
	double yaw = 0.0, pitch = -0.05, distance = 4.2;
	bool turning = false;

	void build_column(double p_x, const String &p_label, bool p_body, bool p_outfit);
	void update_camera();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
};

// Renders the four hand-held props side by side to a PNG (`-- --out=PATH`), then quits.
class ItemPropsViewer : public Node3D {
	GDCLASS(ItemPropsViewer, Node3D)

	LabTask task;
	LabTask play();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
};

} // namespace godot
