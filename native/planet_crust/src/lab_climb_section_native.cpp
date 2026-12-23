// LabClimbSection: the climb area of the general playground (task 109). The lab's floor is the FOOT IK AREA; south of it, on the same ground, the CLIMB AREA: the
// climb course (every traversal with a sign, and a pool), the ledge course, a row of teleport pads at its start (one per station, and back), a pad in the main
// area that leads there, and climbing, the foot IK and the generated idle on the lab's player. Built in a window, and headless only for its own checks:
// `-- --smoke`, `--pool-check`, `--idle-check`, `--perf`. Flags: `--old-idle` (the imported idle instead of the generated one), `--climb-start`.

#include "lab_climb_section_native.h"

#include "climb_faces_native.h"
#include "lab_station_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace {
const Vector3 ORIGIN(0.0, 0.0, 150.0); // the climb area's origin: its floor starts at the edge of the lab's floor and goes on south, one walkable ground
const Vector3 ENTRY_PAD(-3.0, 0.0, 9.0); // in the main area, beside the ragdoll pad
const char *OWN_FLAGS[] = { "--smoke", "--pool-check", "--idle-check", "--perf", "--climb-start" };

void press(const char *p_action, bool p_on) {
	if (p_on) {
		Input::get_singleton()->action_press(p_action);
	} else {
		Input::get_singleton()->action_release(p_action);
	}
}
} // namespace

bool LabClimbSection::arg(const char *p_flag) const {
	return OS::get_singleton()->get_cmdline_user_args().has(p_flag);
}

bool LabClimbSection::own_check() const {
	return arg("--smoke") || arg("--pool-check") || arg("--idle-check") || arg("--perf");
}

void LabClimbSection::_ready() {
	bool wanted = DisplayServer::get_singleton()->get_name() != "headless";
	for (const char *flag : OWN_FLAGS) {
		wanted = wanted || arg(flag);
	}
	if (!wanted) {
		return;
	}
	Node *lab = get_parent();
	player = Object::cast_to<Node3D>(lab->get_node_or_null(NodePath("Player")));
	const Ref<Script> script = ResourceLoader::get_singleton()->load("res://tests/manual/climb/climb_course.gd");
	course = script->call("new");
	Node3D *course_node = Object::cast_to<Node3D>(course);
	course_node->set_position(ORIGIN);
	lab->call_deferred("add_child", course_node);
	get_tree()->connect("process_frame", callable_mp(this, &LabClimbSection::after_frames), CONNECT_ONE_SHOT);
}

// Two frames later: the course is in the tree.
void LabClimbSection::after_frames() {
	if (--waits > 0) {
		get_tree()->connect("process_frame", callable_mp(this, &LabClimbSection::after_frames), CONNECT_ONE_SHOT);
		return;
	}
	if (player == nullptr) {
		return;
	}
	Node *lab = get_parent();
	if ((Object *)player->get("climb") == nullptr) {
		PlayerClimbInstall::install(player);
	}
	Object *body = player->get("body");
	body->set("generated_idle_enabled", !arg("--old-idle")); // (the generated idle with its breaths, head turns, sways and weight shifts)
	course->call("attach_player", player);
	area_signs(lab);
	pads(lab);
	hud(lab);
	if (arg("--climb-start") || own_check()) {
		teleport(ORIGIN + Vector3(0.0, 0.05, 6.0), 0.0);
	}
	ready_done = true;
}

void LabClimbSection::teleport(const Vector3 &p_at, double p_yaw) {
	player->set_global_position(p_at);
	player->set("velocity", Vector3());
	player->set_rotation(Vector3(0.0, p_yaw, 0.0));
}

// A pad in the main area to the course, a row of pads at the course's start (one to each station, and back), each arriving 6 m south of its station.
void LabClimbSection::pads(Node *p_lab) {
	Node3D *back = pad(p_lab, "<<  BACK TO THE MAIN AREA", Color(0.2, 0.85, 1.0), ORIGIN + Vector3(-40.0, 0.0, 16.0));
	Node3D *entry = pad(p_lab, "CLIMB COURSE  >>", Color(0.4, 1.0, 0.45), ENTRY_PAD);
	entry->set("target", back);
	back->set("target", entry);
	double x = -30.0;
	const Array stations = course->get("stations");
	for (int i = 0; i < stations.size(); ++i) {
		const Array station = stations[i];
		Node3D *to = pad(p_lab, station[0], Color(1.0, 0.85, 0.3), ORIGIN + Vector3(x, 0.0, 16.0));
		to->set("target", to);
		to->set("arrival_position", ORIGIN + (Vector3)station[1]);
		to->set("arrival_yaw", 0.0); // (looking north, at the station)
		x += 6.0;
	}
}

Node3D *LabClimbSection::pad(Node *p_lab, const String &p_text, const Color &p_color, const Vector3 &p_at) {
	LabTeleportPad *made = memnew(LabTeleportPad);
	made->set_label_text(p_text);
	made->set_color(p_color);
	made->set_position(p_at);
	p_lab->add_child(made);
	return made;
}

// Big signs that name the areas: one over the lab's start, one at the seam between the two floors, one over the climb area's start.
void LabClimbSection::area_signs(Node *p_lab) {
	big_sign(p_lab, Vector3(0.0, 9.0, -14.0), "FOOT IK AREA\nramps 15 / 30 / 45 deg and stairs to the east, the ragdoll area by the orange pad (x 3, z 9)\nthe climb area is south: walk on, or the green pad (x -3, z 9)", Color(0.4, 0.85, 1.0));
	big_sign(p_lab, Vector3(0.0, 9.0, 118.0), "^  FOOT IK AREA   |   CLIMB AREA  v", Color(1.0, 1.0, 1.0));
	big_sign(p_lab, ORIGIN + Vector3(-20.0, 9.0, 12.0), "CLIMB AREA\nthe row of pads goes to each station; the stations run west to east along the line of signs", Color(1.0, 0.85, 0.3));
}

void LabClimbSection::big_sign(Node *p_lab, const Vector3 &p_at, const String &p_text, const Color &p_color) {
	Label3D *label = memnew(Label3D);
	label->set_text(p_text);
	label->set_font_size(64);
	label->set_pixel_size(0.02);
	label->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
	label->set_draw_flag(Label3D::FLAG_DISABLE_DEPTH_TEST, true);
	label->set_modulate(p_color);
	label->set_outline_size(16);
	label->set_position(p_at);
	p_lab->add_child(label);
}

void LabClimbSection::hud(Node *p_lab) {
	CanvasLayer *layer = memnew(CanvasLayer);
	p_lab->add_child(layer);
	Label *label = memnew(Label);
	label->set_text("Foot IK area north, climb area south (z > 120): walk on, or the green pad in the main area; in the climb area a row of pads goes to each station.  Esc frees the mouse.");
	label->set_position(Vector2(12.0, 8.0));
	layer->add_child(label);
	stats = memnew(Label);
	stats->set_position(Vector2(12.0, 40.0));
	layer->add_child(stats);
}

void LabClimbSection::_process(double p_delta) {
	fps_time += p_delta;
	++fps_frames;
	if (fps_time >= 1.0 && stats != nullptr) {
		Performance *performance = Performance::get_singleton();
		stats->set_text(vformat("%d fps (avg of the last second), %.1f ms a frame, %d draw calls, %.2f M primitives", (int64_t)Math::round(fps_frames / fps_time),
				1000.0 * fps_time / fps_frames, (int64_t)performance->get_monitor(Performance::RENDER_TOTAL_DRAW_CALLS_IN_FRAME),
				performance->get_monitor(Performance::RENDER_TOTAL_PRIMITIVES_IN_FRAME) / 1.0e6));
		fps_time = 0.0;
		fps_frames = 0;
	}
}

void LabClimbSection::_physics_process(double p_delta) {
	if (player == nullptr || course == nullptr || (Object *)player->get("climb") == nullptr) {
		return;
	}
	++frames;
	if (arg("--idle-check")) {
		idle_check();
	} else if (arg("--pool-check")) {
		pool_step();
	} else if (arg("--perf") && (frames == 240 || frames == 540)) {
		Performance *performance = Performance::get_singleton();
		UtilityFunctions::print(vformat("PERF frame %d: process %.2f ms physics %.2f ms fps %d draws %d prims %d", frames,
				performance->get_monitor(Performance::TIME_PROCESS) * 1000.0, performance->get_monitor(Performance::TIME_PHYSICS_PROCESS) * 1000.0,
				(int64_t)Engine::get_singleton()->get_frames_per_second(), (int64_t)performance->get_monitor(Performance::RENDER_TOTAL_DRAW_CALLS_IN_FRAME),
				(int64_t)performance->get_monitor(Performance::RENDER_TOTAL_PRIMITIVES_IN_FRAME)));
		if (frames == 540) {
			get_tree()->quit();
		}
	} else if (arg("--smoke") && frames == 90) {
		CharacterBody3D *character = Object::cast_to<CharacterBody3D>(player);
		const Vector3 at = player->get_global_position();
		const bool ok = character->is_on_floor() && Math::abs(at.y - ORIGIN.y) < 0.3 && at.distance_to(ORIGIN + Vector3(0.0, 0.0, 6.0)) < 3.0;
		Object *climb = player->get("climb");
		UtilityFunctions::print(vformat("PLAYGROUND_%s state=%d y=%.2f floor=%s at %s", ok ? "OK" : "FAIL", (int64_t)climb->get("state"), (double)at.y, character->is_on_floor(), at));
		get_tree()->quit(ok ? 0 : 1);
	}
}

// `-- --pool-check`: walks into the pool (it floats), dives (crouch), surfaces (jump), drops in from the tower (it must end up swimming, with no hard landing),
// leaves by the steps. Prints POOL_CHECK.
void LabClimbSection::pool_step() {
	const int64_t f = frames;
	Object *pool = course->get("pool");
	const double y = player->get_global_position().y - ORIGIN.y;
	const bool swimming = pool->get("swimming");
	const auto walk = [this](double p_x) { player->set("movement_input_override", Vector2(p_x, 0.0)); };
	if (f == 1) {
		teleport(ORIGIN + Vector3(60.5, 0.05, 6.0), 0.0);
	}
	if (f < 150) {
		walk(1.0); // (east, into the pool)
	} else if (f < 230) {
		walk(0.0);
		if (f == 160 && !swimming) {
			pool_failures.append(vformat("not swimming 1.6 s after walking into the pool (y %.2f)", y));
		}
		if (f == 225) {
			pool_float_y = y;
			if (pool_float_y < -2.0 || pool_float_y > -0.9) {
				pool_failures.append(vformat("floats at y %.2f (the surface is -0.3: the feet should hang about 1.2 m under it)", pool_float_y));
			}
		}
	} else if (f < 330) {
		press("crouch", true); // (dive)
		pool_min_y = std::min(pool_min_y, y);
	} else if (f == 330) {
		press("crouch", false);
		if (pool_min_y > -2.2) {
			pool_failures.append(vformat("dived only to y %.2f (the pool is 3 m deep)", pool_min_y));
		}
	} else if (f < 420) {
		press("jump", true); // (rise)
	} else if (f == 420) {
		press("jump", false);
		if (y < pool_min_y + 0.8) {
			pool_failures.append(vformat("did not rise (y %.2f from %.2f)", y, pool_min_y));
		}
	} else if (f == 421) {
		teleport(ORIGIN + Vector3(60.0, 2.6, 0.0), 0.0); // (on top of the tower, the pool 2 m to the east)
		pool_hard = (int64_t)player->get("hard_landings") + (int64_t)player->get("landing_rolls");
	} else if (f < 580) {
		walk(1.0);
	} else if (f == 580) {
		walk(0.0);
	} else if (f == 640) {
		if (!swimming) {
			pool_failures.append(vformat("not swimming after dropping in from the tower (y %.2f)", y));
		}
		walk(-1.0); // (west, toward the steps by the deck)
	} else if (f > 640 && f < 900) {
		walk(-1.0);
		press("jump", swimming); // (rise onto the steps while floating: held, as a player does)
	} else if (f == 900) {
		press("jump", false);
		walk(0.0);
		const double x = player->get_global_position().x - ORIGIN.x;
		if (x > 62.5 || y < -0.6) {
			pool_failures.append(vformat("could not leave the pool by the steps (x %.2f, y %.2f)", x, y));
		}
	} else if (f == 960) {
		if ((int64_t)player->get("hard_landings") + (int64_t)player->get("landing_rolls") != pool_hard) {
			pool_failures.append("a hard landing / roll in the water");
		}
		UtilityFunctions::print(vformat("POOL_CHECK %s float_y=%.2f dived_to=%.2f swimming=%s %s", pool_failures.is_empty() ? "PASS" : "FAIL", pool_float_y, pool_min_y,
				swimming, String("; ").join(pool_failures)));
		get_tree()->quit(pool_failures.is_empty() ? 0 : 1);
	}
}

// `-- --idle-check`: stands 90 s and logs the clips the generated idle plays; the largest bone turn between two frames at a switch of clip must stay close to the
// ordinary frame-to-frame motion.
void LabClimbSection::idle_check() {
	if (frames < 60) {
		return;
	}
	Object *body = player->get("body");
	AnimationPlayer *anim = Object::cast_to<AnimationPlayer>((Object *)body->get("anim_player"));
	const String name = anim->get_current_animation();
	const bool switched = idle_names.is_empty() || idle_names[idle_names.size() - 1] != name;
	if (switched) {
		idle_names.append(name);
	}
	double worst = 0.0;
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>((Object *)player->get("skeleton"));
	for (int bone = 0; bone < skeleton->get_bone_count(); ++bone) {
		const Quaternion q = skeleton->get_bone_pose_rotation(bone);
		if (idle_pose.count(bone) != 0) {
			worst = std::max(worst, (double)idle_pose[bone].angle_to(q));
		}
		idle_pose[bone] = q;
	}
	if (frames > 90) {
		(switched ? idle_switch_steps : idle_steps).push_back(worst);
	}
	if (frames != 60 + 90 * 60) {
		return;
	}
	Dictionary variants;
	for (const String &played : idle_names) {
		const String key = played.trim_prefix("moves/gvhmr_HY_Idle_Default_v2").trim_prefix("_2");
		variants[key] = (int64_t)variants.get(key, 0) + 1;
	}
	std::sort(idle_steps.begin(), idle_steps.end());
	const double typical = idle_steps[idle_steps.size() / 2];
	const double p99 = idle_steps[(size_t)(idle_steps.size() * 0.99)];
	double worst_switch = 0.0;
	for (double v : idle_switch_steps) {
		worst_switch = std::max(worst_switch, v);
	}
	const bool ok = idle_names.size() >= 8 && variants.size() >= 3 && worst_switch < std::max(p99 * 3.0, 0.02);
	UtilityFunctions::print(vformat("IDLE_GAME_CHECK %s clips=%d variants=%s step median=%.4f p99=%.4f worst_switch=%.4f", ok ? "PASS" : "FAIL", (int64_t)idle_names.size(),
			variants, typical, p99, worst_switch));
	get_tree()->quit(ok ? 0 : 1);
}
