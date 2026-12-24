#pragma once

// The checks of the parametric humans (tests/manual/humans, run by scripts/humans_check.sh and scripts/cloth_check.sh). Each prints its verdict word with PASS,
// or the failed lines and FAIL, and exits 0 or 1.

#include "lab_check_native.h"

#include "gpu_cloth_native.h"
#include "human_hair_native.h"

#include <godot_cpp/classes/array_mesh.hpp>

#include <map>
#include <vector>

namespace godot {

// A check that waits for nothing, or only for frames, with its verdict word given at the top of its play().
#define HUMAN_CHECK(NAME)              \
	class NAME : public LabCheck {       \
		GDCLASS(NAME, LabCheck)            \
                                       \
	protected:                           \
		static void _bind_methods() {}     \
		LabTask play() override;           \
	};

// CharacterStore (saved characters: the lab's whole editor state) and HairStyleStore (saved hairstyles), in scratch folders of their own.
HUMAN_CHECK(CharacterStoreCheck)
HUMAN_CHECK(HairStyleStoreCheck)
// HumanAvatar (task 106): a saved character state becomes a game character. Both genders, defaults and shaped ones, and the whole way through the store.
HUMAN_CHECK(HumanAvatarCheck)
// HumanEyes (generated eyeballs) against the stored glbs they replace, while those exist: same shape names, centres and radii, every triangle facing out.
HUMAN_CHECK(HumanEyesCheck)
// HumanBodyHair on the male body: none at amount 0, every area at 1, one area alone at 0, repeatable, roots on the skin and off the head, hands and feet, and
// the hair moves with the body's shapes.
HUMAN_CHECK(HumanBodyHairCheck)
// The arms' exact contact (HumanRig::skin_cloth_arms): shared elbow weights, body shapes, outward winding, a worker thread, invalid data.
class HumanClothNativeCheck : public LabCheck {
	GDCLASS(HumanClothNativeCheck, LabCheck)

	Dictionary worker_data;
	Array worker_poses;
	PackedByteArray work();

protected:
	static void _bind_methods() {}
	LabTask play() override;
};
// HairSway, the spring that swings the hair (run with --fixed-fps 60, so a rendered frame and a physics frame are the same length): an acceleration swings the
// hair against it, a turn that STARTS kicks it, a steady one does not hold it, it comes to rest, a huge kick stops at max_swing and does not stick there.
HUMAN_CHECK(HumanSwayCheck)
// HumanRig and the rigged glbs: the skeleton matches the rig data; after apply() the binds are the inverse of the bones' new rests and every joint sits near the
// shaped body; a turned bone moves the vertices skinned to it; two rigs do not share a skin; the underwear, the eyes and an adopted hair follow.
class HumanRigCheck : public LabCheck {
	GDCLASS(HumanRigCheck, LabCheck)

	LabTask check_body(String p_gender);

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// HumanBrows (task 105: brows and lashes) on both bodies, every style and the face extremes: the roots on the skin, the limits (hairs, length, width, place), 8
// vertices a hair, repeatable, the fullness changes the count only, the hairs carry the body's hair shapes.
class HumanBrowsCheck : public LabCheck {
	GDCLASS(HumanBrowsCheck, LabCheck)

	double worst_off = 0.0;
	void check_brows(const String &p_gender, const Ref<ArrayMesh> &p_body, const Ref<ArrayMesh> &p_eyes, const Dictionary &p_face);
	void check_lashes(const String &p_gender, const Ref<ArrayMesh> &p_body, const Ref<ArrayMesh> &p_eyes);
	void check_settings(const String &p_gender, const Ref<ArrayMesh> &p_body, const Ref<ArrayMesh> &p_eyes);

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// HumanHair, the head hair, on both base bodies: its place, its blend shapes, a worker thread, seeds, curls, waves, the vertex budget, beards, zones, how long
// it takes (HAIR_TIMES=1 in the environment: the builder prints its own laps).
class HumanHairCheck : public LabCheck {
	GDCLASS(HumanHairCheck, LabCheck)

	Ref<HumanHairBody> worker_body;
	Dictionary worker_params;
	Dictionary work() { return HumanHair::build_arrays(worker_body, worker_params); }

	void check_body(const String &p_gender);
	void check_shapes(const String &p_gender, const Ref<ArrayMesh> &p_body, const Ref<ArrayMesh> &p_hair, double p_top);
	void check_variants(const String &p_gender, const Ref<ArrayMesh> &p_body, const Dictionary &p_params);
	void time_builds(const String &p_gender, const Ref<HumanHairBody> &p_data, const Dictionary &p_params);
	void check_zones(const String &p_gender, const Ref<ArrayMesh> &p_body, const Dictionary &p_params);

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// --- the simulated clothes (these need a window: the headless engine has no RenderingDevice) ---

// The normals pass: the direction must survive small triangles, and a degenerate one falls back to up (task 103).
HUMAN_CHECK(ClothNormalsCheck)

// A check that reads a garment's buffers back from the render thread.
class ClothBufferCheck : public LabCheck {
	GDCLASS(ClothBufferCheck, LabCheck)

	void read(Object *p_solver);

protected:
	PackedFloat32Array cloth, body, targets; // positions, the collider's triangles, the skinned targets: four floats a point
	static void _bind_methods();
	LabSignal sample(GPUClothSolver *p_solver);
};

// The cloth and the body together during the walking elbow bend: -- --pose=walk --sweep=40 [--gender=Female] [--sample-frame=90], with --fixed-fps 60.
class ClothSleeveMotionCheck : public ClothBufferCheck {
	GDCLASS(ClothSleeveMotionCheck, ClothBufferCheck)

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// How far the simulated sleeve sits above the arm at rest: [-- --gender=Female --capture=PNG], with --fixed-fps 60.
class ClothSleeveProbe : public ClothBufferCheck {
	GDCLASS(ClothSleeveProbe, ClothBufferCheck)

	void measure(const GPUClothSolver *p_solver, const MeshInstance3D *p_body, const Skeleton3D *p_skeleton);

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

// The body lab's garments through everything that restarts them: the simulation off and on, every outfit, the underwear, an outfit not built, both genders, the
// body's extremes (no point of a garment inside the one under it), the lab freed.
class HumanClothCheck : public LabCheck {
	GDCLASS(HumanClothCheck, LabCheck)

	Node3D *lab = nullptr;
	LabTask settle();
	LabTask check_layers(String p_label);
	void check_running(const String &p_label);
	void check_settings(const String &p_label);

protected:
	static void _bind_methods() {}
	LabTask play() override;
};

#undef HUMAN_CHECK

} // namespace godot
