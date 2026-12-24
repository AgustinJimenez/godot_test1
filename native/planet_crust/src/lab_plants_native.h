#pragma once

// The two hand labs for plants (tests/manual/world/plant_lab.tscn and leaf_lab.tscn), run in a window.

#include "lab_script.h"
#include "plant_species_native.h"
#include "species_registry_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>

#include <vector>

namespace godot {

// Generates plants at random and shows the results: one growth form at a time, a row per species, a column per random individual. It opens on ONE plant:
// the mouse turns the camera around it. Keys:
//   Left / Right  the previous / next individual (through every plant of every row)     Up / Down  the previous / next species (same column)
//   Mouse         turns the camera around the plant (it is captured; M gives it back, Esc too; with it free, hold the left button to turn); wheel = zoom
//   C             the view: individual, trunk, crown, branches (all orbit the plant) and overview (every plant of the form at once)
//   F / Shift+F   next / previous growth form      G  a new random set of species (new seed)     V  new random individuals
//   L (or D)      low-poly / realistic meshes      U (or A)  autumn on / off                     T  wind: calm, breeze, gale
//   H             hide / show the leaves (bare trunk and branches; trees only)                   B  trees at full detail / the lighter distance version
//   K             what kind of tree the leafy species are: as drawn, or Oak, Maple, Beech... (their leaf shape, size, branching)
//   R             put the camera back on the view's own angle and distance
//   X             free camera on / off: W A S D fly (Q down, E up, Shift fast, wheel = speed), the right mouse button held looks around
// Command line (after --): --form=CACTUS  --seed=N  --detailed  --view=overview
class PlantLab : public Node3D {
	GDCLASS(PlantLab, Node3D)

	enum View { INDIVIDUAL, TRUNK, CROWN, BRANCHES, OVERVIEW, VIEW_COUNT };

	struct Framing { // what the camera looks at and from how far
		double height, distance, pitch;
	};

	int64_t form = PlantSpecies::BROADLEAF;
	int64_t world_seed = 1337;
	bool detailed = false;
	bool autumn = false;
	bool leafless = false;
	bool free_camera = false;
	int view = INDIVIDUAL;
	int wind = 0; // 0 calm, 1 breeze, 2 gale
	int lod = 0; // 1: the lighter tree used at a distance
	int kind = -1; // -1: the leafy species as the seed drew them; else one of KINDS
	int focus_row = 0;
	int focus_column = 0;
	std::vector<Ref<PlantSpecies>> species;
	std::vector<int64_t> variants;
	std::vector<MeshInstance3D *> instances; // row by row
	std::vector<Label3D *> tags;
	Node3D *plants = nullptr;
	Camera3D *camera = nullptr;
	Label *label = nullptr;
	double gap = 7.0;
	double row_gap = 9.8;
	double plant_scale = 1.0;
	double tallest = 1.0;
	bool mouse_turns = true; // the mouse is captured and turns the camera around the plant
	double orbit_yaw = 0.4;
	double orbit_pitch = 0.15;
	double zoom = 1.0; // the wheel, on top of the view's own distance
	Transform3D frame_pose; // where the current view puts the camera
	Transform3D free_pose; // where the free camera is
	bool flying = false; // the right mouse button is held in free mode
	double yaw = 0.0;
	double pitch = 0.0;
	double fly_speed = 6.0;

	void build_stage();
	void generate_species();
	void roll_variants();
	void rebuild();
	Vector3 cell(int p_row, int p_column) const;
	bool orbiting() const { return view != OVERVIEW && !species.empty(); }
	void show_view();
	Framing framing() const;
	void place_orbit_camera();
	void place_overview_camera();
	void finish_framing();
	void sync_mouse();
	void set_free_camera(bool p_on);
	void reset_camera();
	void step_individual(int p_step);
	void orbit_input(const Ref<InputEvent> &p_event);
	void free_camera_input(const Ref<InputEvent> &p_event);
	void update_label();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
	void _unhandled_key_input(const Ref<InputEvent> &p_event) override;
};

// One leaf (or one card of leaves) of a broadleaf species, big and close, to judge and improve how a single leaf looks.
//   Mouse: left drag orbits, wheel zooms, middle / right drag moves.   Left / Right: species   Up / Down: variant
//   1 one mesh leaf   2 one leaf card (the shader draws a dozen leaves on it)   3 the whole crown, close
//   W wireframe   D low-poly / realistic   A autumn   B backlight (sun behind the leaf)   L sun moves round
//   K rain: drops of water on the leaf   G ground plane on / off (the leaf's shadow falls on it)   V only the pattern of the veins (best with T)
//   Shift + left drag: MOVE THE LIGHT (a small ball shows where it is), to look at the leaf lit from the front, the side, or through it
//   T top / front view   R new seed   P save a picture to user://leaf_lab_<n>.png
// Command line (after --): --species=N --mode=1|2|3 --seed=N --low --autumn --backlight --light=yaw,pitch --cam=yaw,pitch,distance --distance=M --wire
//   --wind=0..1 --wet=0..1 --veins --noground --nosun --noshadow --view=top|front|angle --shot=PATH (save, then quit) --all=DIR (one picture per species)
class LeafLab : public Node3D {
	GDCLASS(LeafLab, Node3D)

	enum Mode { LEAF, CARD, CROWN };

	LabTask task;
	int64_t seed_value = 1337;
	int mode = LEAF;
	bool detailed = true;
	bool autumn = false;
	bool backlight = false;
	bool wire = false;
	bool top_view = false;
	bool no_ground = false; // else a plane under the leaf, so its shadow shows (and the depth)
	bool veins_only = false; // white on black
	double wet = 0.0; // 0..1: rain on the leaf
	int64_t species_index = 0;
	int variant = 0;
	Ref<SpeciesRegistry> registry;
	std::vector<Ref<PlantSpecies>> species;
	Node3D *stage = nullptr;
	Camera3D *camera = nullptr;
	DirectionalLight3D *sun = nullptr;
	double light_yaw = -35.0; // the light's direction (degrees)
	double light_pitch = -50.0;
	MeshInstance3D *light_marker = nullptr; // a small bright ball where the light is
	MeshInstance3D *ground = nullptr;
	Label *label = nullptr;
	double yaw = 25.0;
	double pitch = -35.0;
	double distance = 1.6;
	Vector3 target = Vector3(0.0, 0.5, 0.0);
	int drag = 0;
	int pictures = 0;

	void read_arguments();
	void build_stage();
	void load_species();
	void show_leaf();
	Ref<ArrayMesh> leaf_mesh(const Ref<PlantSpecies> &p_one) const;
	Ref<ArrayMesh> card_mesh(const Ref<PlantSpecies> &p_one) const;
	String describe(const Ref<PlantSpecies> &p_one) const;
	void place_camera();
	void update_light();
	void press(Key p_code);
	void save(const String &p_path) const;
	LabTask shoot(String p_path);
	LabTask shoot_all(String p_folder);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
};

} // namespace godot
