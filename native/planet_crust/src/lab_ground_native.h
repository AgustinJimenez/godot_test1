#pragma once

// The ground lab (tests/manual/ground/ground_lab.tscn): a flat patch of the real ground shader (planet_ground), with the real small stones (PlanetTurf's gravel) and the sun of your choice. It stays open
// with an orbit camera (drag to circle the focus, wheel to zoom, middle drag to move the focus) and a panel of sliders. With `out=` it saves one picture and quits, so a look can be reproduced from the
// command line and compared with a photograph (put the photo outside the project and pass it as `ref=`: it is placed beside the render).
//   godot --path . res://tests/manual/ground/ground_lab.tscn -- out=E:/path/picture.png [options]
//     soil=laterite|brown|sand|black|grey|forest   the soil: its colour, iron, organic matter, stones, depth, how pale its rock is
//     view=low|eye|down|photo|far|top|macro   25 cm above the ground | standing, looking down ahead (the default) | nearly straight down | as near as a photo | looking out | from above | a hand's breadth
//     pitch=DEG dist=M yaw=DEG fx=X fz=Z   the camera over the ground, its distance, the way it looks and the point it looks at (key C in the open lab copies all of these)
//     any slider by its name (the ROWS table in the .cpp): sun_elevation=38 stones=0.5 iron=0.9 seed=2 tilt=70 fov=55 mosaic_height=0.05 cliff_lip=0.12 ...   sun=ELEVATION,AZIMUTH both at once
//     chips=0   no stones   no_patch=1   no dark patch under them   scan_strength=0..1   and mosaic_on, layer_patches, layer_bump, layer_micro, layer_surface, layer_meadow, cliff_procedural = 0|1
//     aa=off|fxaa|smaa|taa|msaa   antialiasing (the game's TAA ghosts: the lab starts with it off)   ssao=0   no SSAO and SSIL
//     size=1600x900   frames=N   capture after N rendered frames (40; 400 for --gpu-profile)   sweep=DEG   turn that much per frame (compare AA while moving)
//     bake=PIXELS bakesize=METRES   the plates' heights drawn into a picture round the focus that the parallax march reads (PlanetGroundBake; 2048 and 12 m: 6 mm a pixel), instead of working the pattern
//       out at every step   bakehdr=0   8 bits instead of 16-bit floats   bake_scroll=X,Z   start the picture that far away and scroll it back (a check)   bake_redraw=1   draw all of it every frame
//     dents=1   a trail of footprints, the oldest dent_age=150 seconds old
// Prints GROUND_LAB with the numbers of the run.

#include "planet_ground_bake_native.h"
#include "planet_prints_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/v_box_container.hpp>

#include <map>

namespace godot {

class GroundLab : public Node {
	GDCLASS(GroundLab, Node)

	struct Slider {
		HSlider *slider;
		Label *number;
	};

	std::map<String, double> values; // what the sliders change
	std::map<String, Slider> sliders;
	String soil_name = "laterite";
	bool chips_on = true, live = false;
	bool rebuild_wanted = false, chips_wanted = false, bake_dirty = false; // done when the mouse button is up: a dragged slider changes many times a second
	int frames = 0;

	Vector3 focus = Vector3(0.0, 0.0, -0.5); // the camera looks at it from `distance` away, `pitch` above the ground, `yaw` round it
	double yaw = 0.0, pitch = 0.9, distance = 2.2;
	Camera3D *camera = nullptr;
	DirectionalLight3D *sun = nullptr;
	Ref<Environment> environment;
	Node3D *ground = nullptr, *chips = nullptr; // the stones lean over with the patch
	PlanetGroundBake *bake = nullptr; // null: the heights are worked out at every step
	Ref<PlanetDents> dents;
	Label *readout = nullptr;

	void choose_view(const String &p_view);
	void place_camera();
	void place_sun();
	void set_antialiasing(const String &p_mode);
	void choose_soil(const String &p_name);
	void send_bake();
	void follow_bake();
	void add_footprints();
	MeshInstance3D *make_ground() const;
	void rebuild();
	void rebuild_chips();
	void build_panel();
	String view_text() const;
	void save_picture();

	void on_slider(double p_value, const String &p_key);
	void on_soil(int p_index);
	void on_antialiasing(int p_index);
	void on_layer(bool p_on, const String &p_layer);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
};

} // namespace godot
