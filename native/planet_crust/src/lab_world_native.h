#pragma once

// The hand labs of tests/manual/world that need a whole world or a panel: the procedural world lab and the tree builder.

#include "flat_world_native.h"
#include "lab_script.h"
#include "plant_species_native.h"
#include "player_native.h"
#include "tree_genome_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/check_box.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>

#include <functional>
#include <vector>

namespace godot {

// The procedural world to walk in, and its checks. Plain run: the player walks the generated world. After `--`:
//   --world-check (headless) one WORLD_CHECK line (chunk count, build time, the player standing on the ground), FLORA_CHECK and CALM_CHECK
//   --world-shots (with a window) saves world_*.png from a few viewpoints into --out=DIR (/tmp); --ground eye height round a spot, --fauna the animals,
//   --swim --splash-view beside the player as it hits the water, --prints-view the trail in fresh snow
//   --tower-check run at a tower wall, jump, climb its holds      --swim drop the player into deep water and see it float (SWIM_CHECK)
//   --perf walk 8 m/s across the world and print the frame times  --flora --calm --biomes --structures --lakes --rivers  print what the world holds
//   --seed=N --at=X,Z --hour=H --weather=NAME --autumn --realistic
class WorldLab : public Node3D {
	GDCLASS(WorldLab, Node3D)

	enum TowerState { TOWER_RUN, TOWER_JUMP, TOWER_CLIMB };

	ProceduralWorld *world = nullptr;
	Player *player = nullptr;
	Camera3D *camera = nullptr;
	String out;
	int64_t seed_value = 1337;
	Vector2 spot_at;
	int frame = 0;
	int shot_index = 0;
	bool checking = false;
	bool shots = false;
	bool ground_views = false;
	bool fauna_view = false;
	bool splash_view = false;
	bool prints_view = false;
	bool perf = false;
	bool swim_test = false;
	bool tower_test = false;
	std::vector<double> perf_times;
	double walked = 0.0;
	uint64_t last_usec = 0;
	Node3D *tower_hold = nullptr;
	Vector2 tower_spot;
	TowerState tower_state = TOWER_RUN;
	int tower_frame = 0;
	double tower_start_y = 0.0;

	void print_flora();
	void print_calm();
	void print_biomes();
	void print_structures();
	void print_lakes();
	void print_rivers();
	void run_perf(double p_delta);
	Vector2 find_deep_water();
	Vector2 find_structure(int p_kind);
	void start_tower_test();
	void run_tower_test();
	void finish_tower_test(String p_failure);
	void special_view();
	void save_view(const String &p_name);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _physics_process(double p_delta) override;
	void _process(double p_delta) override;
};

// One tree and every trait that makes it, live. The panel has a slider for each trait of the TreeGenome; move one and the tree is grown again at once.
// "Generate random" draws all the traits at random, "New dice" keeps the traits and only regrows the branches differently, the presets go back to a leafy
// tree or a conifer, "Copy properties" puts every trait on the clipboard. Mouse: drag the left button to turn around the tree, wheel to zoom, right
// button drag to pan. Command line (after --): --seed=N --lowpoly --kind=NAME (of TreeArchetypes) --dist=M --yaw=DEG --pitch=DEG
//   --focus=SHARE (the height looked at, as a share of the tree's) --shot=PATH
class TreeBuilderLab : public Node3D {
	GDCLASS(TreeBuilderLab, Node3D)

	LabTask task;
	Ref<TreeGenome> genome;
	int64_t dice = 1;
	bool detailed = true;
	bool leafless = false;
	bool windy = false;
	int lod = 0;
	double randomness = 0.3; // how far "Generate random" strays from its archetypes: 0 none .. 1 anything
	double exotic = 0.2; // how often "Generate random" pushes a trait somewhere unusual
	int pool = 0; // what "Generate random" draws: 0 anything, 1 trees only, 2 plants only
	String recipe; // what the current tree was made of
	int64_t triangles = 0;
	MeshInstance3D *tree = nullptr;
	Camera3D *camera = nullptr;
	Label *panel_info = nullptr;
	std::vector<HSlider *> sliders; // one per row of the table; null for a heading
	std::vector<Label *> value_labels;
	std::vector<OptionButton *> option_buttons;
	std::vector<CheckBox *> flag_boxes;
	Ref<PlantSpecies> species_leafy;
	Ref<PlantSpecies> species_conifer;
	double yaw = 0.6;
	double pitch = 0.15;
	double distance = 14.0;
	Vector3 target = Vector3(0.0, 4.0, 0.0);
	bool filling = false; // the panel is taking its values from the genome
	Ref<RandomNumberGenerator> random;

	void build_stage();
	void add_scale_figure();
	void build_panel();
	void add_button(Node *p_parent, const String &p_text, const Callable &p_action);
	CheckBox *add_check(Node *p_parent, const String &p_text, bool p_on, const Callable &p_action);
	void add_share(Node *p_parent, const String &p_title, double p_start);
	void add_slider(Node *p_list, int p_index);
	void add_option(Node *p_list, int p_index);
	void press_random();
	void press_dice();
	void press_preset(bool p_conifer);
	void press_copy();
	void press_kind(const String &p_kind);
	void pick_pool(int p_index) { pool = p_index; }
	void toggle_look(bool p_on, int p_which);
	void slide_share(double p_value, Label *p_label, const String &p_title);
	void slide_trait(double p_value, int p_index);
	void pick_option(int p_selected, int p_index);
	void toggle_flag(bool p_on, int p_index);
	double read_trait(int p_index) const;
	void show_genome();
	void apply_globals();
	void regrow();
	double plant_size() const;
	void place_camera();
	LabTask shoot(String p_path);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
};

} // namespace godot
