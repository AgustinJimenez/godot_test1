#pragma once

#include "lab_script.h"
#include "plant_species_native.h"
#include "species_registry_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/check_box.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/spin_box.hpp>
#include <godot_cpp/classes/sub_viewport_container.hpp>
#include <godot_cpp/classes/texture2d_array.hpp>
#include <godot_cpp/classes/texture_rect.hpp>

#include <vector>

namespace godot {

// The photograph and the procedural version of one surface, as two plain squares side by side (no object, no projection, same size). Keys:
//   Left / Right  the previous / next surface      H  colour <-> height lit from the upper left      M  the photograph's other maps
//   G  the grooved oak, maple, cedar (PLANET_BARK_GROOVES)      Z  zoom 1x / 2x / 4x      X  bake at 1024 / 2048      Esc  quit
//   O  the surface as an object (rocks: a rock, barks: a trunk), photograph left, ours right: drag turns, wheel zooms, V the next rock shape / tree,
//      T the turntable, P parallax, [ ] its depth      R / C  reset / copy the boulder's numbers
// After `--`: --surface=N --height --zoom=2|4 --extra=N --object --variant=N --orbit=yaw,pitch,distance --seed=N --res=PX --param=NAME:VALUE --no-match
//   --no-turn --no-pom --pom-depth=M --shot=PATH (save a picture and quit) --save-bake=PATH --save-maps=PREFIX
class SquareCompareViewer : public Control {
	GDCLASS(SquareCompareViewer, Control)

	struct Side { // one side of the object view
		SubViewportContainer *container = nullptr;
		MeshInstance3D *instance = nullptr;
		Camera3D *camera = nullptr;
	};
	struct ExtraMap {
		String name;
		Ref<ImageTexture> texture;
	};

	LabTask task; // what the keys and the panel started: a surface shown, a bake
	LabTask object_task; // the objects of the surface shown
	int index = 0;
	bool height_mode = false;
	double zoom = 1.0;
	Ref<ImageTexture> photo_colour;
	Ref<ImageTexture> photo_height;
	Ref<ImageTexture> baked;
	Vector2 photo_range = Vector2(0.0, 1.0);
	TextureRect *left = nullptr;
	TextureRect *right = nullptr;
	Label *title = nullptr;
	bool busy = false;
	bool rebake_queued = false;
	std::vector<Ref<ImageTexture>> derived; // our bake's roughness, AO, normal and ARM maps (the boulder only)
	std::vector<ExtraMap> extra_maps; // the photograph's other maps found for this surface
	int extra = 0; // 0: colour or height (H); 1..: those maps (M)
	String shot;
	String save_maps;
	PanelContainer *panel = nullptr;
	std::vector<HSlider *> sliders;
	std::vector<Label *> labels;
	bool object_mode = false; // a rock or a tree trunk instead of the flat squares
	bool object_busy = false;
	bool object_again = false;
	Side sides[2];
	Vector3 orbit = Vector3(0.6, 0.3, 5.0); // yaw, pitch, distance
	Vector3 target = Vector3(0.0, 0.6, 0.0);
	int variant = 0; // the rock shape / tree
	double seed_value = 1.0; // the boulder rolled and turned, the other lumps re-drawn
	int resolution = 1024; // the lump rocks (the photograph stays as it is)
	bool turn = true; // the camera turns round the object by itself (a drag turns it by hand)
	bool dragging = false;
	bool pom = true; // parallax and self-shadow on the rocks (rock_pom)
	double pom_depth = 0.05; // metres the rock's whole relief is worth (rock_pom_depth)
	SpinBox *seed_box = nullptr;
	OptionButton *res_option = nullptr;
	CheckBox *pom_check = nullptr;
	CheckBox *turn_check = nullptr;
	HSlider *depth_slider = nullptr;
	Label *depth_label = nullptr;
	Ref<Image> atlas;
	Ref<Texture2DArray> bark_array;
	bool bark_grooves = false;
	Ref<SpeciesRegistry> registry;
	std::vector<Ref<PlantSpecies>> trees;

	void read_arguments();
	LabTask play();
	TextureRect *add_square(Control *p_parent);
	Side add_object_view(Control *p_row);
	void build_panel();
	HBoxContainer *build_settings();
	CheckBox *add_check(Node *p_row, const String &p_text, const Callable &p_action);
	void sync_settings();

	LabTask show_surface();
	LabTask rebake();
	void start_rebake();
	LabValue<Ref<Image>> bake(String p_kind, String p_surface);
	void load_extra_maps(const String &p_photo);
	void apply();
	void cycle_map();

	void start_objects();
	LabTask update_objects();
	void show_rock(int p_slot);
	LabTask show_tree(int p_kind);
	void put_object(int p_side, const Ref<Mesh> &p_mesh, const Ref<Material> &p_material, double p_scale);
	void orbit_cameras();

	void slide_number(double p_value, int p_index);
	void show_live_sliders();
	void end_slide(bool p_changed) { start_rebake(); }
	void pick_resolution(int p_index);
	void change_seed(double p_value);
	void toggle_pom(bool p_on);
	void toggle_turn(bool p_on) { turn = p_on; }
	void slide_depth(double p_value);
	void end_depth(bool p_changed);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _input(const Ref<InputEvent> &p_event) override;
	void _unhandled_key_input(const Ref<InputEvent> &p_event) override;
};

} // namespace godot
