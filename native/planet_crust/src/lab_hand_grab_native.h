#pragma once

// The hand grab lab (tests/manual/items/hand_grab_lab.tscn): the player stands in the open and carries one item (the game's carry pose), the camera close on the hand.
//
// Without arguments it is interactive: an item on a pedestal, the keys on the screen, a slider for the grip and one for the pickup's frames, three small views of the
// hand, coloured fingers, and spheres where the hand's skin meets the item. The measures use the hand's real skin (LabHandSkin).
//
// Checks (headless ok; each prints one line per item or step and a PASS / FAIL, then quits):
//   --grab-check    each item held: the skin's distance to the item per finger, the touches in its grip area, the finger bends, the item against the legs and torso
//   --palm-check    how far the fingers go into the palm: the empty hand closed to 0.5, 0.75 and 1 of a fist, then holding each item
//   --clip-sweep    the hand's skin against itself at every grip from open to a fist, and through picking up, holding and swinging each item
//   --deform-check  the flesh against the extended hand: the relaxed poses, each item held, the animation as it is
//   --reach-check   each pickup frame by frame: the skin against the item lying in the world, the upper arm's and the wrist's angles
//   --walk-check    the bar picked up from five places round it, with the real approach
//   --slider-test   the pickup and grip sliders driven like a drag
//   --clip-fingers  prints the finger angles of the clips that hold something, against the relaxed hand's
//   --fist-profile=JSON  writes the joints of a fist in the hand's own frame
// Pictures and videos (windowed):
//   --grab-shots --shot-dir=DIR  the held item from twenty sides      --auto-demo [--orbit-360] [--clips] [--eat] [--spike-debug] each item in turn
//   --fist-demo  the empty hand closes slowly while the camera turns  --ui-shot=PNG [--pick=FRAME] [--grip=SHARE] [--select=ITEM] the lab's own screen
// Options: --items=a,b (none: the empty hand)  --demo-items=a,b  --demo-phase=FRAMES  --digit=NAME only that digit closes  --no-grip  --proxy-shape  --held-shift=x,y,z
//   --view-scale=S  --bones  --hide-skin  --show-torso  --no-finger-colors  --no-hud  --skin-radii
// Environment: NOCONTACT=1 no spheres, CONTACTS=1 spheres with --no-hud, CONTACT_DOTS=1 a dot on every touching point, FPSLOG=1; and to try a grip without editing the
//   item's file: GRIPTILT and GRIPROLL (deg), GRIPSHIFT, PALMROOM (model units), CLOSURE, GRIPSCALE, CLOSEFIT (the hand closed to this share of a fist round the item)

#include "game_items_native.h"
#include "hand_hold_ik_native.h"
#include "item_collider_native.h"
#include "lab_check_native.h"
#include "lab_hand_skin_native.h"
#include "lab_stage_native.h"
#include "player_item_hands_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/sub_viewport_container.hpp>

#include <map>
#include <vector>

namespace godot {

class HandGrabLab : public Node3D {
	GDCLASS(HandGrabLab, Node3D)

	struct SmallView {
		Camera3D *camera;
		SubViewportContainer *frame;
		Label *caption;
	};
	using Depths = std::map<String, std::pair<double, Variant>>; // a pair of hand parts -> how deep one went into the other (mm), and where

	Player *player = nullptr;
	PlayerItemHands *hands = nullptr;
	LabHandSkin skin;
	LabTask task;
	Camera3D *camera = nullptr;
	PackedStringArray items = { "apple", "stone", "metal_bar", "medikit" };
	PackedStringArray failures;
	String check_name; // the line a check's failures are printed under
	String shot_dir;
	double view_scale = 1.0;
	bool interactive = true, shots = false, checking = false, no_grip = false;
	int frame = 0;
	int64_t hand_mesh_seen = 0;

	// interactive
	String selected = "metal_bar";
	ItemPickup *pickup = nullptr; // on the pedestal; it frees itself when it is taken
	uint64_t pickup_id = 0;
	double yaw = 2.7, pitch = 0.3, distance = 0.55; // the camera round the hand (it starts in front of the character, a little to its right)
	Vector3 focus = Vector3(0.1, 1.1, -0.3);
	bool show_text = true, show_bones = false, show_contacts = true, contact_dots = false, hide_skin = false, torso_hidden = true, finger_colors = true, small_views_on = true;
	Label *text = nullptr, *grip_label = nullptr, *pick_label = nullptr;
	HSlider *grip_slider = nullptr, *pick_slider = nullptr;
	bool grip_manual = false, grip_drag = false, pick_drag = false; // manual: the slider has the grip (Z: back to the automatic one)
	std::vector<SmallView> small_views;
	MeshInstance3D *bone_lines = nullptr;
	MultiMeshInstance3D *contact_view = nullptr;
	String contact_text, deformation_text;
	int straight_frames = 0;
	Ref<Mesh> body_mesh; // the body as it is, not the painted or cut copy that is drawn
	std::map<int, Ref<ArrayMesh>> body_copies;
	Ref<StandardMaterial3D> paint;

	PlayerHandHoldIKModifier *hand() const { return Object::cast_to<PlayerHandHoldIKModifier>(hands->get_modifier()); }
	Item *carried() const { return Object::cast_to<Item>((Object *)hands->get_carried()); }
	Node3D *held_model() const { return player->body->_equipped_model; }
	MeshInstance3D *body_node() const { return player->skeleton->get_node<MeshInstance3D>("male_body"); }
	void read_skin();
	void on_pose() { skin.keep_pose(); }

	// lab_hand_grab_native.cpp: the run, the pictures, the grab check
	LabTask play();
	LabTask show_items();
	LabTask demo();
	LabTask picture(String p_path);
	void equip(const String &p_id);
	void tune();
	Vector3 hand_focus() const;
	String camera_text() const;
	void look_from(const String &p_view);
	void measure(const String &p_id);
	String measure_skin(const String &p_id);
	String grip_area_share(const String &p_id, const std::vector<Vector3> &p_points);
	double body_clearance(String &r_worst) const;

	// lab_hand_grab_ui.cpp: the interactive lab
	void build_ui();
	HSlider *add_slider(CanvasLayer *p_layer, double p_half_width, double p_top, double p_max, double p_step, Label *&r_label);
	void build_small_views(CanvasLayer *p_layer);
	void spawn_pickup(String p_id); // (a copy: it is often `selected` itself, and godot-cpp empties a string assigned to itself)
	void reset_item(String p_id);
	void start_pickup(); // from its first frame, the item back on the pedestal
	void scrub_to(double p_frame);
	void update_ui(double p_delta);
	void update_sliders();
	void update_small_views();
	void draw_bones();
	void show_skin();
	Ref<ArrayMesh> body_copy(bool p_paint, bool p_arm_only) const;
	String contact_report();
	String deformation_report();
	LabTask screen_picture(String p_path);
	void on_grip_slider(double) { grip_manual = true; }
	void on_grip_drag(bool p_on);
	void on_pick_slider(double p_value);
	void on_pick_drag(bool p_on);

	// lab_hand_grab_checks.cpp
	void fail(const String &p_what) { failures.push_back(p_what); }
	void verdict();
	LabTask pick_up_and_settle(String p_id, int p_after, Depths *p_seen = nullptr); // (looks at the clipping every frame when there is a place for it)
	LabTask close_hand(double p_share, int p_frames);
	LabTask palm_check();
	void palm_report(const String &p_label);
	LabTask clip_sweep();
	void clip_deepest(Depths &r_into) const;
	void clip_report(const String &p_label, const Depths &p_seen);
	LabTask deform_check();
	LabTask reach_check();
	LabTask walk_check();
	LabTask slider_test();
	LabTask drag_to(int p_frame);
	void slider_expect(bool p_ok, const String &p_what);
	LabTask clip_fingers();
	LabTask fist_profile(String p_path);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _physics_process(double p_delta) override;
	void _input(const Ref<InputEvent> &p_event) override;
};

constexpr double LAB_TOUCH_GAP = 0.0015; // m: skin this near the item is touching it
constexpr double LAB_PICK_FPS = 60.0;

template <typename T = Vector3>
T lab_side(const Dictionary &p_of, const char *p_key) { // a StringName key's value (the IK's debug dictionaries), or T() when it is not there
	return T(p_of.get(StringName(p_key), T()));
}

} // namespace godot
