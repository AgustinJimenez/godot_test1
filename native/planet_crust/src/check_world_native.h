#pragma once

// The small checks, captures and viewers of tests/manual/world (were GDScripts of the same names), each run by its scene:
//   godot [--headless] --path . res://tests/manual/world/<name>.tscn -- <arguments>

#include "bakers_native.h"
#include "flat_world_native.h"
#include "lab_script.h"
#include "player_native.h"
#include "species_registry_native.h"
#include "tool_nodes_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/triangle_mesh.hpp>

#include <vector>

namespace godot {

// A node whose whole life is one task: play() starts when the scene is up.
#define WORLD_TASK_CLASS(NAME, BASE, ...) \
	class NAME : public BASE { \
		GDCLASS(NAME, BASE) \
		LabTask task; \
		LabTask play(); \
		__VA_ARGS__ \
	protected: \
		static void _bind_methods() {} \
\
	public: \
		void _ready() override { task = play(); } \
	};

// Bakes the fitted procedural barks and saves each as a picture (colour, then the height as grey): --out=E:/folder. Compare with the photographs of
// tools/bark and with `bark_viewer`.
WORLD_TASK_CLASS(WorldBarkBakeCapture, Node)
// The procedural leaf litter, red soil and gravel as the ground shader's scan maps: --out=E:/folder (litter_c.png, litter_n.png...).
WORLD_TASK_CLASS(WorldLitterBakeCapture, Node)
// A fitted procedural rock face (LumpFits): --out=E:/folder --rock=rock_face_04 (lump_colour.png, lump_height.png).
WORLD_TASK_CLASS(WorldLumpBakeCapture, Node)
// The fitted procedural rocks: --out=E:/folder.
WORLD_TASK_CLASS(WorldRockBakeCapture, Node)
// The fitted procedural wood: --out=E:/folder.
WORLD_TASK_CLASS(WorldWoodBakeCapture, Node)

// Looks at one cabin (the plant shader's board wood): --shot=PATH, --procedural bakes the fitted boards (WoodFits) in place of the plain ones.
WORLD_TASK_CLASS(WorldCabinViewer, Node3D)
// Looks at fallen leaves (FloraMeshes LITTER) in the plant shader, close up: --shot=PATH. LAB_LOW in the environment: the low-poly look.
WORLD_TASK_CLASS(WorldLeafViewer, Node3D)
// The rocks in the plant shader: standing rocks (SPIRE) at the back, boulders in front. --shot=PATH, --dist=M (12), --procedural leaves the photographed
// rock out, --baked puts the baked procedural rocks in its place.
WORLD_TASK_CLASS(WorldRockViewer, Node3D)

// Foot IK v2 must survive a character swap in the procedural world. Prints WORLD_SWAP_CHECK PASS / FAIL.
WORLD_TASK_CLASS(WorldSwapCheck, Node, static int v2_count(const Player *p_player);)

// Is the ground you see the ground you stand on? Compares the VISIBLE terrain mesh with the physics heightmap (what the capsule and Foot IK meet) at the
// centre of thousands of cells. Prints WORLD_SURFACE_CHECK PASS / FAIL. Background: the heightmap splits every cell along one diagonal; a mesh that picks
// its own diagonal per cell (it once did) is 10-40 cm off in half the cells, so feet look like they float or sink even when IK is perfect.
WORLD_TASK_CLASS(WorldSurfaceCheck, Node3D, Dictionary triangle_meshes; double visible_height(ProceduralWorld *p_world, double p_x, double p_z);)

// Walking straight uphill into slopes of growing steepness on the procedural terrain: --seed=N (1337). Per slope: how far the player got uphill, the height
// gained, the share of frames on the floor, the height gained OFF the floor (air climb: the bug, a body that is "falling" on a too steep slope must not
// move up) and the animation at the end. Ends with WORLD_STEEP_CHECK PASS / FAIL (air climb over the limit on any slope).
WORLD_TASK_CLASS(WorldSteepCheck, Node3D, ProceduralWorld *world = nullptr; Player *player = nullptr; int failures = 0;
		Vector2 gradient(const Vector2 &p_at) const; double angle_deg(const Vector2 &p_at) const; std::vector<Vector2> find_spots(double p_from, double p_to) const;
		LabTask walk_uphill(Vector2 p_at);)

// Render cost of the procedural world as the GPU sees it (needs a window): stands in a forest, turns slowly all the way round, and prints the average and
// the worst of the triangles, the draw calls, the frame time and the fps. --seed=N --realistic --frames=N
WORLD_TASK_CLASS(WorldRenderStats, Node3D, ProceduralWorld *world = nullptr; Vector2 find_forest() const;)

// Walks from the shore into the sea in the real level: --seed=N (4242). Progress every second, then WORLD_WATER_WALK_CHECK PASS / FAIL: the player must keep
// moving through wading and swimming, stop when the keys are let go, and be able to start swimming from a standstill in deep water.
class WorldWaterWalkCheck : public Node {
	GDCLASS(WorldWaterWalkCheck, Node)
	LabTask task;
	LabTask play();
	void begin() { task = play(); }
	static bool find_shore(ProceduralWorld *p_world, Vector2 &r_at, Vector2 &r_down);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
};

// Foot IK on the procedural terrain, graded the same way for any IK: --seed=N (1337), --v2 (Foot IK v2 on), --off (no IK), --walk (also walk uphill,
// downhill and across at every spot). Stands the player on spots of growing steepness and prints how far each ankle is from where a planted foot would be:
// how much it floats (+) or sinks (-), along the ground's own normal in the final pose. Ends with WORLD_IK_CHECK PASS / FAIL.
class WorldIKCheck : public Node3D {
	GDCLASS(WorldIKCheck, Node3D)
	LabTask task;
	ProceduralWorld *world = nullptr;
	Player *player = nullptr;
	double nominal = 0.0;
	std::vector<double> foot_samples; // each ankle's height over the ground, every skeleton update
	double worst_over_all = 0.0;
	int failures = 0;

	LabTask play();
	void begin() { task = play(); }
	std::vector<Vector2> find_spots(const Vector2 &p_band, size_t p_count) const;
	double downhill_yaw(const Vector2 &p_at) const;
	LabTask stand_at(Vector2 p_at, double p_yaw, bool p_walking);
	void sample_feet();
	void report(const String &p_title);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
};

// The bark of one tree species close up, in the plant shader: --species=N (the Nth tree of seed 1337), --shot=PATH, --height=M where on the trunk, --dist=M,
// --rise=M (camera above the target), --kind=N, --stoch (photographs blended from three shifted copies: AGENT_TASKS/086), --debug=N, --compare: the same
// tree twice, photographs left, baked procedural bark right. With no options it shows that comparison at 3.4 m. Left / Right: the other barks.
class WorldBarkViewer : public Node3D {
	GDCLASS(WorldBarkViewer, Node3D)
	LabTask task;
	int kind = -1;
	std::vector<Ref<ShaderMaterial>> materials;
	Label *label = nullptr;

	LabTask play();
	void show_kind(int p_kind);

protected:
	static void _bind_methods() {}

public:
	void _ready() override { task = play(); }
	void _unhandled_key_input(const Ref<InputEvent> &p_event) override;
};

// Every plant species of a seed side by side (a column per species, variants behind it). Keys: 1 trees, 2 shrubs and cacti, 3 grasses and reeds, 4 flowers,
// ferns and mushrooms, R a new random seed, D low-poly / realistic meshes, A autumn, C close-up of the trunks (then Left / Right pick the species).
// --seed=N --page=N --detailed --autumn --form=NAME --broadleaf --only=N (one species, framed whole) --soften=X (canopy_soften of the shader) --shot=PATH
class WorldSpeciesViewer : public Node3D {
	GDCLASS(WorldSpeciesViewer, Node3D)
	LabTask task;
	int64_t seed_value = 1337;
	int page = 0;
	bool detailed = false;
	bool autumn = false;
	bool closeup = false;
	bool broadleaf_only = false;
	int focus = 0;
	int only = -1;
	double soften = 0.0;
	String only_form;
	Ref<SpeciesRegistry> registry;
	Node3D *plants = nullptr;
	Camera3D *camera = nullptr;
	Label *label = nullptr;
	int shown_count = 0;

	void build_stage();
	void show_page();
	LabTask shoot(String p_path);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _unhandled_key_input(const Ref<InputEvent> &p_event) override;
};

// A row of the scenery meshes in the realistic look, lit by one sun, saved as a picture: -- PATH [rock|pebbles|litter|twigs|spire|log|stump|form:PALM|arch:oak]
// [x,y,z of the camera, for a close look at plants]. LAB_LOW in the environment: the cheaper meshes of the default ground detail.
WORLD_TASK_CLASS(WorldRockLab, Node3D)

#undef WORLD_TASK_CLASS

// Every vertex of a grown tree knows its branch, and sits on or near it. Prints BRANCH_CHECK PASS / FAIL.
class WorldBranchCheck : public CommandTool {
	GDCLASS(WorldBranchCheck, CommandTool)

protected:
	static void _bind_methods() {}

public:
	int run() override;
};

// Times the native plant grower.
class WorldPlantBench : public CommandTool {
	GDCLASS(WorldPlantBench, CommandTool)

protected:
	static void _bind_methods() {}

public:
	int run() override;
};

// Acceptance check of the plant species system (AGENT_TASKS/041): the list, determinism, coverage, meshes and mushroom clumps. SPECIES_CHECK PASS / FAIL.
class WorldSpeciesCheck : public CommandTool {
	GDCLASS(WorldSpeciesCheck, CommandTool)
	PackedStringArray failures;
	void check_list();
	void check_determinism();
	void check_coverage();
	void check_meshes();
	void check_mushrooms();

protected:
	static void _bind_methods() {}

public:
	int run() override;
};

} // namespace godot
