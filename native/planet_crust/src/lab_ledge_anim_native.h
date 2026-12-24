#pragma once

// Viewers of the ledge / traversal clips of the reverse-engineered game (BVH files, lab_bvh_native.h), next to a ledge block (tests/manual/ledge_anim).
//   Left / Right clip   Space pause   [ ] speed   Home restart   mouse: left orbit, wheel zoom, right pan
//   --clip=text the first clip whose name contains it   --dir=PATH the folder   --yaw=DEG the view
//   --at=SECONDS and --shot=PATH save a picture of that moment and quit

#include "lab_bvh_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>

namespace godot {

// The clip as a stick figure, with the ledge where its hands end up.
class LedgeAnimLab : public Node3D {
	GDCLASS(LedgeAnimLab, Node3D)

	double pitch = -4.0;
	int drag = 0;

protected:
	String dir = GALS_DIR, shot;
	PackedStringArray files;
	int index = 0;
	BvhClip clip;
	bool loaded = false;
	double time = 0.0, speed = 1.0, shot_at = -1.0;
	bool paused = false;
	Ref<ImmediateMesh> lines;
	Ref<StandardMaterial3D> ledge_material;
	MeshInstance3D *ledge = nullptr, *ground = nullptr;
	Camera3D *camera = nullptr;
	Label *label = nullptr;
	double yaw = 70.0, distance = 5.5;
	Vector3 target = Vector3(0.0, 1.3, 0.0);

	static void _bind_methods() {}

	MeshInstance3D *block(const Ref<Mesh> &p_mesh, const Ref<Material> &p_material);
	void line(const Vector3 &p_from, const Vector3 &p_to);
	static bool drawn(const String &p_joint); // (not the twist, finger and prop joints)
	double moment() const { return shot_at < 0.0 ? time : shot_at; }
	String caption(const String &p_more = String()) const;
	void load_clip();

	virtual void build() {}
	virtual void clip_loaded(); // places the ledge
	virtual void draw();
	virtual void report() {} // printed with a picture
	virtual void key(int64_t p_key) {}

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _unhandled_input(const Ref<InputEvent> &p_event) override;
};

// The same clips on the player's own model. Three figures, left to right: the raw BVH (stick figure), the plain retarget, and the clip baked the way the
// climb plays it (wrists on a 1.7 m ledge, facing roll carried; the climb's own three clips get their tilt and anchor, any other is anchored on its first
// frame). More keys: S the stick figure over the retarget. More arguments: --distance=M --height=M --row=z (lined up along Z: a side view) --stick
class LedgePlayerLab : public LedgeAnimLab {
	GDCLASS(LedgePlayerLab, LedgeAnimLab)

	Player *plain = nullptr, *baked_player = nullptr;
	BvhRetarget retarget, baked_retarget;
	Ref<Animation> baked;
	bool stick = false;
	Vector3 row = Vector3(1, 0, 0); // the way the three figures are lined up

	Player *figure(const String &p_title, const Vector3 &p_at);
	void tag(const String &p_title, const Vector3 &p_at);
	Vector3 world(const Vector3 &p_source) const { return retarget.yaw.xform(p_source) * retarget.scale; }
	void bake();

protected:
	static void _bind_methods() {}

	void build() override;
	void clip_loaded() override;
	void draw() override;
	void report() override; // how far the posed model's joints are from where the clip puts them: a faithful retarget keeps them within a few centimetres
	void key(int64_t p_key) override;

public:
	LedgePlayerLab();
};

} // namespace godot
