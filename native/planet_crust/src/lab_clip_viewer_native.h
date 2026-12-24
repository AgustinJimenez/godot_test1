#pragma once

// The clip viewer (tests/manual/animation/hy_clip_viewer.tscn): the clips of the GVHMR pack, the converted videos and the generated gaits, retargeted on the human avatar.
//   godot --path . res://tests/manual/animation/hy_clip_viewer.tscn -- [option=value ...]
// By itself it is a viewer: pickers by source, category and direction, a timeline and a speed, the panels of lab_clip_panels_native.h, an orbit camera (drag with the left or the
// middle button, the wheel zooms, Left and Right step through the list). Options:
//   clip=Name  prefix=HY_  yaw= pitch= dist= (degrees, m)  spin=degrees/s  raw=1 (the source skeleton)  bare=1 (no clothes)  ik=1 (the game's foot IK)  ankleh=0.06
//   extra=Name=path.json;Name2=path2.json (clips outside the pack)  converted=folder  inplace=0  hands=preset  loop=0  legs=0  trim=degrees  collar_limit=
//   armclear=0  armbody= armarm= armmargin= attack= release= thumbr= thumbomega= thumbattack= thumbrelease= thumbmax= (ArmClearance)
//   shotdir=folder only=A,B  a picture of each clip at 0.4, 1.0 and 1.6 s; with views=yaw:pitch,... one clip frozen at 1 s from each view; then quits
//   knees=1  the knees, the pelvis and the ankles of seconds 0.5 to 5.0, then quits (2: also a line per frame of the IK)
//   measure=A,B  the feet, the snaps and the pops of each clip, then quits (with the bare words pose, armturns, handpath; or handplay: the hands' path as it plays)
//   meshclip=Name  how far the hands go into the skinned meshes of the legs, then quits
// `reel=1 [prefix=HY_] [only=A,B] [seconds=2.6] [target=character.json]`: the clips rated usable one after another with their names, for --write-movie; `report=1`: also the hips' heights.

#include "lab_clip_layers_native.h"
#include "lab_clip_panels_native.h"
#include "lab_script.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/skin.hpp>

#include <memory>

namespace godot {

class ArmClearance;
class FootIKV2Modifier;

// A skinned mesh worked out on the CPU, to know where its vertices are in the skeleton's pose of now.
class ClipSkin {
	std::vector<int> bind_bones;
	std::vector<Transform3D> bind_poses;
	PackedInt32Array bones;
	PackedFloat32Array weights;
	std::vector<Transform3D> now;

public:
	MeshInstance3D *mesh = nullptr;
	int influences = 0; // per vertex
	PackedVector3Array vertices, normals;

	bool read(MeshInstance3D *p_mesh, const Skeleton3D *p_skeleton, int p_surface = 0); // false: not a skinned mesh
	double share(int p_vertex, const std::vector<int> &p_bones) const; // how much of a vertex's weight is on these bones
	void pose(const Skeleton3D *p_skeleton);
	Vector3 at(int p_vertex) const;
	Vector3 normal(int p_vertex) const;
};
std::vector<MeshInstance3D *> clip_meshes(Node *p_under);

class ClipViewer : public Node3D {
	GDCLASS(ClipViewer, Node3D)

	LabTask task;
	LabOptions options;
	Dictionary entries; // name -> catalog entry (a clip is retargeted when it is picked)
	std::map<String, std::vector<String>> categories;
	std::vector<String> shown; // the clips of the last picker
	Node3D *character = nullptr;
	Label *label = nullptr;
	Camera3D *camera = nullptr;
	MeshInstance3D *floor_mesh = nullptr;
	Vector3 focus = Vector3(0.0, 1.0, 0.0);
	bool viewer = false;
	double time = 0.0;
	double seconds = 2.6;
	Array marks; // of the reel: [clip, its second]
	double spin = 0.0;
	double speed = 1.0;

	// the pickers and the timeline
	OptionButton *source_picker = nullptr, *category_picker = nullptr, *subgroup_picker = nullptr, *picker = nullptr;
	Label *prompt = nullptr, *variation_info = nullptr, *scrub_label = nullptr;
	HSlider *scrub = nullptr;
	bool scrubbing = false;
	bool scrub_updating = false;

	// what is laid over a clip
	std::unique_ptr<ClipIdlePreview> idle;
	ClipVariationPanel *idle_panel = nullptr, *walk_panel = nullptr;
	ClipHeadSway *head_sway = nullptr;
	ClipArmSwing *arm_swing = nullptr;
	ClipShoulderLook *look = nullptr;
	ClipWalkLayer *walk = nullptr;
	ClipGaitDrift *drift = nullptr;
	bool drift_on = true;
	ClipGaitPanel *gait = nullptr; // the panel of the gait on screen, or the first
	ClipTweaksPanel *tweaks = nullptr;

	// the foot IK's host
	CharacterBody3D *ik_host = nullptr;
	ClipBodyStub *ik_body = nullptr;
	FootIKV2Modifier *ik = nullptr;
	std::map<String, double> clip_speeds;

	// pictures and reports
	String shot_dir;
	PackedStringArray shot_clips;
	std::vector<Vector2> shot_views;
	double shot_time = 0.0;
	int shot_taken = 0;
	int view_frame = 0;
	struct KneeFigure {
		String name;
		double total = 0.0, low = 1e9, high = -1e9;
		int count = 0;
	};
	std::vector<KneeFigure> knee_figures;
	double knee_time = 0.0;
	std::vector<int> watched; // the bones whose places the modifiers leave are kept for the measuring
	std::vector<Vector3> watched_at;

	String entry_text(const String &p_clip, const char *p_key, const String &p_default = String()) const;
	void list_clips(const Ref<AnimationLibrary> &p_library);
	void report_hips(const String &p_name, const Ref<Animation> &p_clip) const;
	void tune_arm_clearance();
	void attach_ik_host();
	void install_ik();
	void toggle_ik(const Variant &p_on);
	double clip_speed(const String &p_clip);

	void build_viewer(CanvasLayer *p_layer);
	void build_timeline(CanvasLayer *p_layer);
	void build_bar(CanvasLayer *p_layer);
	void build_panels(CanvasLayer *p_layer);
	String category_of(const String &p_clip) const;
	String subgroup_of(const String &p_clip) const;
	void fill_source(int p_index, const String &p_initial = String());
	void fill_category(int p_index, const String &p_initial = String());
	void fill_subgroup(int p_index, const String &p_initial = String());
	void step(int p_by);
	void pick(int p_index);
	void ensure_clip(const String &p_name);
	void face_front(const Ref<Animation> &p_clip) const;
	void trim_stance(const Ref<Animation> &p_clip, double p_degrees) const;
	void show_body(bool p_on);
	void show_shirt(bool p_on);
	void show_duration(double p_seconds);
	void refresh_variation_info();
	void hold(bool p_still) { player->set_speed_scale(p_still ? 0.0 : speed); }

	void gait_changed();
	void tweaks_changed();
	void variation_toggled();
	void tune_idle(const String &p_key);
	void tune_walk(const String &p_key);
	void play_glance();
	bool drift_wanted(const String &p_clip) const { return !ClipWalkLayer::covers(p_clip) && !ClipIdlePreview::covers(p_clip); }

	void next_of_reel();
	void shoot(double p_delta);
	void picture(const String &p_name) const;
	void knee_sample();
	void knee_report();

	void watch(const std::vector<int> &p_bones);
	void on_skeleton_updated();
	LabTask measure_clips(PackedStringArray p_names);
	LabTask measure(String p_name);
	LabTask hand_play(String p_name);
	LabTask mesh_clip_report(String p_name);

protected:
	static void _bind_methods() {}

public: // (the checks of lab_clip_checks_native.h drive a viewer)
	Skeleton3D *skeleton = nullptr;
	Dictionary roles;
	AnimationPlayer *player = nullptr;
	Ref<AnimationLibrary> library;
	std::vector<String> clips;
	int index = -1;
	ClipRawSkeleton *raw = nullptr;
	CheckBox *pause = nullptr;
	CheckBox *variation = nullptr;
	std::vector<ClipGaitPanel *> gaits;
	double yaw = 0.6; // of the camera; it opens in front of the character, who faces +z
	double pitch = 0.15;
	double distance = 1.62;

	bool has_clip(const String &p_name) const { return entries.has(p_name); }
	Dictionary entry(const String &p_name) const { return entries[p_name]; }
	String source_json(const Dictionary &p_entry) const;
	void select_clip(const String &p_name);
	void raw_toggled(bool p_on);

	void _ready() override;
	void _process(double p_delta) override;
	void _physics_process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
	void _unhandled_key_input(const Ref<InputEvent> &p_event) override;
};

} // namespace godot
