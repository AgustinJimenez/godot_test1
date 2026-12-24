#pragma once

// The small planet checks and probes of tests/manual/planet (were GDScripts of the same names): each is a node whose scene runs it once,
//   godot --headless --path . res://tests/manual/planet/<name>.tscn -- <arguments>
// prints its line and quits. PlanetSwayLab is the one that plays for a while (it needs a window).

#include "planet_nodes_native.h"
#include "tool_nodes_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>

#include <vector>

namespace godot {

#define PLANET_CHECK_CLASS(NAME) \
	class NAME : public CommandTool { \
		GDCLASS(NAME, CommandTool) \
	protected: \
		static void _bind_methods() {} \
\
	public: \
		int run() override; \
	};

// Times every map layer of the Earth (seed 8); PLANET_CHART_PROFILE=1 prints each picture's parts.
PLANET_CHECK_CLASS(CheckPlanetChartTimes)
// The cloud cover of the whole Earth on the GPU against the CPU's cloud mask (needs a window). --out=DIR saves both pictures.
PLANET_CHECK_CLASS(CheckPlanetCloudGpu)
// How many plants of each layer a hectare gets at several wetnesses (seed 8).
PLANET_CHECK_CLASS(CheckPlanetForestDensity)
// The native sea level, tile arrays, seasons and map regions against reference sums worked out here.
PLANET_CHECK_CLASS(CheckPlanetGeneration)
// Cliffs the height function should not have: random land points along a 100 m line at 0.5 m, any step over 8 m. --seed=8
PLANET_CHECK_CLASS(CheckPlanetHeightJumps)
// Golden numbers of PlanetNoise and what it owns: a hash of the values at a fixed spread of points. --out=PATH writes them, one a line, to be diffed.
PLANET_CHECK_CLASS(CheckPlanetNoiseGolden)
// Walls and knife edges: land lines of 120 m at 1 m, a climb of more than 2.2 m in 1 m or a slope change over 1.6 within 2 m. --seed=8 --scale=0.1
PLANET_CHECK_CLASS(CheckPlanetSteepWalls)
// The share of land points by stoniness, and a place of middling and of high stoniness to look at.
PLANET_CHECK_CLASS(CheckPlanetStoniness)
// The drag of the undergrowth: a shrub holds the walker back (above 0.2), open ground does not (under 0.05), never above 1.
PLANET_CHECK_CLASS(CheckPlanetUndergrowth)
// The geometry contract of the native tile-water builder.
PLANET_CHECK_CLASS(CheckPlanetWaterMesh)

#undef PLANET_CHECK_CLASS

// A tree whose branches bend as a body walks through it, saved as pictures (before, during, after):
//   godot --path . res://tests/manual/planet/sway_lab.tscn -- E:/path/prefix arch:oak|form:SHRUB|turf [lift]
// `lift`: metres the body is raised (a tall oak's branches start high); the pictures are prefix_0.png, _1.png, _2.png.
class PlanetSwayLab : public Node3D {
	GDCLASS(PlanetSwayLab, Node3D)

	PlanetSwayTree *tree = nullptr;
	std::vector<PlanetSwayTree *> more; // (the turf: a row of tufts)
	int frames = 0;
	String prefix = "sway";
	double lift = 0.0;
	double reach = 0.0;

	double body_x(int p_frame) const;
	void build_scene(double p_height, bool p_turf);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _process(double p_delta) override;
};

} // namespace godot
