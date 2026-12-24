#pragma once

// The human rig lab and the avatar's picture and timing tools (tests/manual/humans).

#include "lab_check_native.h"

#include "gpu_cloth_native.h"
#include "human_rig_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>

#include <vector>

namespace godot {

// A rigged base body (assets/models/humans/*_rigged.glb) whose skeleton follows the Height / Weight / Muscle sliders (HumanRig).
// Left drag turns the body, the wheel zooms. Keys: 1 rest pose, 2 arms up, 3 squat, 4 Mixamo walk (retargeted onto this skeleton), B bones on/off, G gender,
// Up/Down height.
// `-- --capture=PNG` saves a picture and quits, with --gender=Male|Female --height= --weight= --muscle= --pose=rest|armsup|squat|walk --time=SECONDS (into the
// walk) --ual=CLIP (a clip of the Universal Animation Library in place of the walk, root motion kept) --bones --yaw=DEG --face (the head and shoulders)
// --sweep=DEG (the body turns back and forth: for a video) --distance=M --clothes=OUTFIT|underwear --capture-frame=N
// --cloth: the clothes simulated (task 103); the walk then plays and the picture is taken after 150 frames. Tuning: --cloth-iterations= --cloth-substeps=
// --cloth-travel= --cloth-collider=none --cloth-peer-res= --cloth-peers=off. Measures: --cloth-overlap --cloth-dump --gpu-time.
class HumanRigLab : public Node3D {
	GDCLASS(HumanRigLab, Node3D)

	double height = 0.0, weight = 0.0, muscle = 0.0;
	String gender = "Male", pose = "rest", ual, clothes = "villager";
	bool bones_shown = false, face = false, overlap = false, dump = false, gpu_time = false;
	double yaw = 0.0, sweep = 0.0, clock = 0.0, body_turn = 0.0; // (body_turn: the body's own turn, from the drag or --sweep: the cloth reacts to it)
	double walk_time = 0.4;
	int frames = 0, capture_frame = 12;
	Vector3 sun_dir;
	Node3D *human = nullptr; // the rigged scene
	std::vector<MeshInstance3D *> accessories;
	Array garments, garment_pieces; // the outfit's recipes, inside out, and their meshes, skinned to the skeleton (the cloth solvers draw them)
	Ref<HumanRig> rig;
	Camera3D *camera = nullptr;
	MeshInstance3D *lines = nullptr;
	Label *label = nullptr;
	AnimationPlayer *player = nullptr;

	void build();
	void dress();
	void add_face();
	void add_cloth();
	void dump_cloth();
	void update_cloth_joints();
	void apply();
	void play_clip(const Ref<Animation> &p_clip);
	void play_walk();
	void play_ual();
	void pose_body();
	void draw_bones();

protected:
	static void _bind_methods() {}

public:
	// set by the cloth checks before the lab enters the tree
	bool cloth = false;
	double distance = 4.0;
	String capture_path;
	// read by them
	Skeleton3D *skeleton = nullptr;
	MeshInstance3D *mesh = nullptr;
	Node3D *cloth_root = nullptr;

	void _ready() override;
	void _process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
};

// How long a saved character takes to build: -- [--character=NAME] [--cloth] [--async] [--avatar-profile (the avatar prints its own laps)]
class HumanAvatarProfile : public LabCheck {
	GDCLASS(HumanAvatarProfile, LabCheck)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// A picture of a saved character as the game builds it (task 106), lit by a plain sun: -- --character=NAME --out=PNG [--yaw=DEG (180: the back)]
// [--face | --hips | --torso] [--cloth] [--pose (arms raised, a knee bent: wrong skinning shows as torn geometry)] [--walk [--clip=FBX] | --ual=CLIP or
// res://...scn] [--time=SECONDS] [--play (the clip plays, several pictures: PNG_FRAME)]
class HumanAvatarShot : public Node3D {
	GDCLASS(HumanAvatarShot, Node3D)

	int frames = 0;
	bool playing = false, walk = false;
	double walk_time = 0.4;
	String out, ual;
	Ref<Animation> animation;
	Skeleton3D *skeleton = nullptr;
	Camera3D *camera = nullptr;
	Vector3 camera_offset;

	Ref<Animation> make_animation();
	void apply_pose();
	void report() const;

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
};

} // namespace godot
