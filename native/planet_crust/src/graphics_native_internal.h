#pragma once

// What the parts of graphics_native.cpp share.

#include "graphics_native.h"

#include <godot_cpp/classes/camera_attributes_practical.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/compositor.hpp>
#include <godot_cpp/classes/config_file.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/rd_sampler_state.hpp>
#include <godot_cpp/classes/rd_shader_file.hpp>
#include <godot_cpp/classes/rd_shader_spirv.hpp>
#include <godot_cpp/classes/rd_uniform.hpp>
#include <godot_cpp/classes/reg_ex.hpp>
#include <godot_cpp/classes/reg_ex_match.hpp>
#include <godot_cpp/classes/render_scene_buffers_rd.hpp>
#include <godot_cpp/classes/rendering_device.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/uniform_set_cache_rd.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;
enum AntiAliasing { AA_OFF, AA_FXAA, AA_SMAA, AA_TAA, AA_MSAA_2X, AA_MSAA_4X, AA_MSAA_8X };
enum ShadowQuality { SHADOW_OFF, SHADOW_LOW, SHADOW_MEDIUM, SHADOW_HIGH };

namespace graphics_shared {

inline const char *const SETTINGS_PATH = "user://settings.cfg";

inline const Dictionary &default_values() {
	static Dictionary *table = nullptr;
	if (table == nullptr) {
		table = memnew(Dictionary);
		Dictionary &d = *table;
		d[StringName("render_scale")] = 1.0;
		d[StringName("anti_aliasing")] = (int)AA_TAA;
		d[StringName("shadow_quality")] = (int)SHADOW_MEDIUM;
		d[StringName("ssao")] = true;
		d[StringName("ssil")] = false;
		d[StringName("glow")] = false;
		d[StringName("cloud_quality")] = 2;
		d[StringName("upscaler")] = 0; // 0 off, 1 FSR 1, 2 FSR 2 (only below 100% render scale)
		d[StringName("debanding")] = false;
		d[StringName("colour_grade")] = 0;
		d[StringName("auto_exposure")] = false;
		d[StringName("reflections")] = 0; // 0 off, 1 low, 2 high (screen space)
		d[StringName("volumetric_fog")] = false; // light shafts near the ground
		d[StringName("particles")] = false; // dust and pollen in the air
		d[StringName("occlusion_culling")] = false;
		d[StringName("decals")] = false; // footprints in snow, sand and mud
		d[StringName("sdfgi")] = false; // experimental: it reset the GPU in a coast view, so no preset turns it on
		d[StringName("cloud_shadows")] = false;
		d[StringName("ground_detail")] = 1;
		d[StringName("plant_range")] = 1;
		d[StringName("tree_range")] = 1;
		d[StringName("plant_bend")] = 1;
		d[StringName("voxel_ground")] = true; // caves and digging, a GAME feature: on in every preset, a toggle for the player (task 101)
		d[StringName("plant_shadows")] = 2;
		d[StringName("mesh_detail")] = 1;
		d[StringName("grass_density")] = 1;
		d[StringName("grass_range")] = 2;
		d[StringName("vegetation_fade")] = true;
		d[StringName("far_tree_density")] = 0;
		d[StringName("terrain_range")] = 1;
		// not part of a preset (a taste or the machine, not a quality level):
		d[StringName("fov")] = 75.0;
		d[StringName("brightness")] = 1.0;
		d[StringName("agx_tuned")] = false;
		d[StringName("film_grain")] = 0;
		d[StringName("depth_of_field")] = 0;
		d[StringName("motion_blur")] = 0;
		d[StringName("fsr_sharpness")] = 0.2;
		d[StringName("window_mode")] = -1; // -1 as launched, 0 windowed, 1 borderless fullscreen, 2 exclusive fullscreen
		d[StringName("window_width")] = 0;
		d[StringName("window_height")] = 0;
		d[StringName("monitor")] = -1;
		d[StringName("vsync")] = true;
		d[StringName("max_fps")] = 120;
		d[StringName("tone_mapper")] = (int)Environment::TONE_MAPPER_FILMIC;
		d[StringName("hdr")] = false;
	}
	return *table;
}

// The presets' values: LOW, MEDIUM, HIGH, ULTRA.
inline Dictionary preset_values(int p_preset) {
	Dictionary d;
	auto set = [&d](const char *key, const Variant &value) { d[StringName(key)] = value; };
	switch (p_preset) {
		case 0: // LOW
			set("render_scale", 0.65);
			set("anti_aliasing", (int)AA_OFF);
			set("shadow_quality", (int)SHADOW_OFF);
			set("ssao", false);
			set("ssil", false);
			set("glow", false);
			set("cloud_quality", 0);
			set("upscaler", 0);
			set("debanding", false);
			set("colour_grade", 0);
			set("auto_exposure", false);
			set("reflections", 0);
			set("volumetric_fog", false);
			set("ground_detail", 1);
			set("cloud_shadows", false);
			set("tree_range", 0);
			set("plant_range", 0);
			set("plant_bend", 0);
			set("plant_shadows", 0);
			set("grass_density", 0);
			set("grass_range", 0);
			set("vegetation_fade", false);
			set("far_tree_density", 0);
			set("terrain_range", 0);
			set("mesh_detail", 0);
			break;
		case 1: // MEDIUM
			set("render_scale", 0.8);
			set("anti_aliasing", (int)AA_SMAA);
			set("shadow_quality", (int)SHADOW_LOW);
			set("ssao", false);
			set("ssil", false);
			set("glow", false);
			set("cloud_quality", 1);
			set("upscaler", 0);
			set("debanding", true);
			set("colour_grade", 1);
			set("auto_exposure", true);
			set("reflections", 0);
			set("volumetric_fog", false);
			set("ground_detail", 1);
			set("cloud_shadows", false);
			set("tree_range", 0);
			set("plant_range", 1);
			set("plant_bend", 1);
			set("plant_shadows", 1);
			set("grass_density", 1);
			set("grass_range", 1);
			set("vegetation_fade", true);
			set("far_tree_density", 0);
			set("terrain_range", 1);
			set("mesh_detail", 0);
			break;
		case 2: // HIGH
			set("render_scale", 1.0);
			set("anti_aliasing", (int)AA_TAA);
			set("shadow_quality", (int)SHADOW_MEDIUM);
			set("ssao", true);
			set("ssil", false);
			set("glow", true);
			set("cloud_quality", 2);
			set("upscaler", 2);
			set("debanding", true);
			set("colour_grade", 1);
			set("auto_exposure", true);
			set("reflections", 0);
			set("volumetric_fog", true);
			set("ground_detail", 2);
			set("cloud_shadows", true);
			set("decals", true);
			set("occlusion_culling", true);
			set("particles", true);
			set("tree_range", 1);
			set("plant_range", 1);
			set("plant_bend", 1);
			set("plant_shadows", 2);
			set("grass_density", 1);
			set("grass_range", 2);
			set("vegetation_fade", true);
			set("far_tree_density", 0);
			set("terrain_range", 1);
			set("mesh_detail", 1);
			break;
		case 3: // ULTRA
			set("render_scale", 1.15);
			set("anti_aliasing", (int)AA_TAA);
			set("shadow_quality", (int)SHADOW_HIGH);
			set("ssao", true);
			set("ssil", true);
			set("glow", true);
			set("cloud_quality", 2);
			set("upscaler", 2);
			set("debanding", true);
			set("colour_grade", 1);
			set("auto_exposure", true);
			set("reflections", 2);
			set("volumetric_fog", true);
			set("ground_detail", 3);
			set("cloud_shadows", true);
			set("sdfgi", false);
			set("decals", true);
			set("occlusion_culling", true);
			set("particles", true);
			set("tree_range", 2);
			set("plant_range", 2);
			set("plant_bend", 2);
			set("plant_shadows", 2);
			set("grass_density", 1);
			set("grass_range", 2);
			set("vegetation_fade", true);
			set("far_tree_density", 0);
			set("terrain_range", 1);
			set("mesh_detail", 1);
			break;
		default:
			break;
	}
	return d;
}

inline const char *const PRESET_NAMES[] = { "Low", "Medium", "High", "Ultra", "Custom" };

} // namespace graphics_shared

using namespace graphics_shared;
