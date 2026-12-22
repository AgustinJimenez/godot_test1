#pragma once

// ObjectLibrary (tools/object_library) and UassetClipViewer (tools/uasset_anim): two interactive viewers.

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

#include <vector>

namespace godot {

// Searchable 3D browser for reusable ObjectCatalog resources.
class ObjectLibrary : public Node3D {
	GDCLASS(ObjectLibrary, Node3D)

	Ref<Resource> catalog;
	Array visible_entries;
	std::vector<uint64_t> entry_buttons;
	Ref<Resource> selected;
	uint64_t model_id = 0;
	bool orbiting = false;
	double orbit_yaw = 0.55, orbit_pitch = 0.18, orbit_distance = 3.0, framed_distance = 3.0;
	Vector3 orbit_target = Vector3(0.0f, 0.5f, 0.0f);

	template <class T>
	T *at(const char *p_path) const { return Object::cast_to<T>(get_node_or_null(NodePath(p_path))); }
	Node3D *model() const;
	void setup_catalog();
	void refresh_entries();
	void select_entry(const Ref<Resource> &p_entry);
	void sync_button_selection();
	void update_details();
	void load_preview();
	void frame_model();
	AABB calculate_bounds() const;
	void zoom(double p_factor);
	void reset_view();
	void update_camera();
	void copy_selected_path();
	void restore_copy_text();
	void on_filter_changed(const String &p_text);
	void on_category_selected(int64_t p_index);

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
	void set_catalog(const Ref<Resource> &p_catalog) { catalog = p_catalog; }
	Ref<Resource> get_catalog() const { return catalog; }
};

// The converted Unreal clips as they are, with no retargeting and no character: the mannequin's skeleton drawn as lines (left blue, right red, the middle white, the
// IK and twist bones dim), playing the clip's own keys.
//   godot --path . res://tools/uasset_anim/clip_viewer.tscn     [-- --clip=anim_Jog_Loop_Fwd --side|--front --shot=PNG --after=SECONDS]
// Left / Right: another clip. Space: pause. Up / Down: speed. F: the camera follows the pelvis (on) or stays (off: the root's walk shows). Drag: turn. Wheel: zoom.
// S: side view, A: front view. M: the body (capsules along the bones) on or off. L: the bone lines on or off.
class UassetClipViewer : public Node3D {
	GDCLASS(UassetClipViewer, Node3D)

	struct Segment {
		int parent, bone;
		uint64_t cylinder, joint;
		bool head;
	};

	PackedStringArray clips;
	int64_t index = 0;
	uint64_t clip_id = 0;
	Skeleton3D *skeleton = nullptr;
	AnimationPlayer *player = nullptr;
	MeshInstance3D *skeleton_lines = nullptr;
	Label *label = nullptr;
	Camera3D *camera = nullptr;
	Node3D *body = nullptr;
	double yaw = 0.6, pitch = 0.15, distance = 3.0, speed = 1.0, shot_after = 3.0, time = 0.0;
	bool follow = true, paused = false, show_body = true, show_lines = true;
	String shot;
	int pelvis = -1;
	std::vector<Segment> segments;
	Dictionary materials, limb_materials; // colour -> StandardMaterial3D

	Ref<StandardMaterial3D> flat(const Color &p_colour);
	Ref<StandardMaterial3D> limb_material(const String &p_bone);
	void add_floor();
	void load_clip(int64_t p_index);
	void apply_speed();
	void draw_skeleton();
	void build_body();
	void pose_body();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
	void _process(double p_delta) override;
};

} // namespace godot
