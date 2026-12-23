// LabIkTunePanel: recording the ticks, showing a recorded one (pose, markers, lines and overlay), and the panel's test hooks (--ik-tune-replaytest, -dump).

#include "lab_ik_tune_state.h"

#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;
using namespace godot::ik_tune;

namespace {
Node *node_of(const Variant &p_id) {
	return Object::cast_to<Node>(ObjectDB::get_instance((uint64_t)(int64_t)p_id));
}

Skeleton3D *skeleton_of(Node3D *p_player) {
	return Object::cast_to<Skeleton3D>((Object *)p_player->get("skeleton"));
}
} // namespace

Node3D *LabIkTunePanel::lab_player() const {
	return Object::cast_to<Node3D>((Object *)get_parent()->get("player"));
}

// (the session runner's shared text: a static variable of a script)
Object *LabIkTunePanel::lab_session() const {
	const Ref<Script> script = ResourceLoader::get_singleton()->load("res://tests/manual/foot_ik_v2/foot_ik_v2_session.gd");
	return script.ptr();
}

String LabIkTunePanel::session_detail() const {
	return lab_session()->get("detail");
}

void LabIkTunePanel::session_set_detail(const String &p_text) const {
	lab_session()->set("detail", p_text);
}

void LabIkTunePanel::navigate(int64_t p_tick) { // show a tick: a recorded one at once, any other by re-running the walk (the scene reloads, see go_to)
	p_tick = std::max<int64_t>(p_tick, MIN_TICK);
	if (p_tick == view()) {
		return;
	}
	if (p_tick <= tick && (p_tick == tick || state().rec.has(p_tick))) {
		show_view(p_tick);
	} else {
		go_to(p_tick);
	}
}

void LabIkTunePanel::show_view(int64_t p_tick) {
	if (p_tick >= tick) {
		if (view_tick >= 0) {
			exit_replay();
		}
		return;
	}
	if (view_tick < 0) {
		enter_replay();
	}
	view_tick = p_tick;
	apply(state().rec[p_tick]);
}

void LabIkTunePanel::enter_replay() {
	live_frame = snapshot();
	hidden_nodes.clear();
	const TypedArray<Node> solvers = get_tree()->get_root()->find_children("*", "GPUClothSolver", true, false);
	for (int i = 0; i < solvers.size(); ++i) { // (the clothes cannot be rewound: hidden while a recording is shown)
		Node *solver = Object::cast_to<Node>((Object *)solvers[i]);
		Node3D *garment = Object::cast_to<Node3D>(solver->get_node_or_null((NodePath)solver->get("target_mesh")));
		if (garment != nullptr) {
			hidden_nodes.append(Array::make((int64_t)garment->get_instance_id(), garment->is_visible()));
			garment->set_visible(false);
		}
	}
	modifiers_off.clear();
	Skeleton3D *skeleton = skeleton_of(lab_player());
	for (int i = 0; i < skeleton->get_child_count(); ++i) { // (a skeleton modifier would put the live IK on top of the recorded pose)
		SkeletonModifier3D *modifier = Object::cast_to<SkeletonModifier3D>(skeleton->get_child(i));
		if (modifier != nullptr) {
			modifiers_off.append(Array::make((int64_t)modifier->get_instance_id(), modifier->is_active()));
			modifier->set_active(false);
		}
	}
	view_tick = tick;
	state().replaying = true;
}

void LabIkTunePanel::exit_replay() {
	apply(live_frame);
	for (int i = 0; i < hidden_nodes.size(); ++i) {
		const Array entry = hidden_nodes[i];
		Node3D *garment = Object::cast_to<Node3D>(node_of(entry[0]));
		if (garment != nullptr) {
			garment->set_visible(entry[1]);
		}
	}
	hidden_nodes.clear();
	for (int i = 0; i < modifiers_off.size(); ++i) {
		const Array entry = modifiers_off[i];
		SkeletonModifier3D *modifier = Object::cast_to<SkeletonModifier3D>(node_of(entry[0]));
		if (modifier != nullptr) {
			modifier->set_active(entry[1]);
		}
	}
	modifiers_off.clear();
	view_tick = -1;
	state().replaying = false;
}

// The lab's debug markers (spheres, bars, tags): top-level meshes, in tree order.
void LabIkTunePanel::top_meshes(Node *p_node, std::vector<MeshInstance3D *> &r_out) {
	for (int i = 0; i < p_node->get_child_count(); ++i) {
		Node *child = p_node->get_child(i);
		if (child == this) {
			continue;
		}
		MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(child);
		if (mesh != nullptr && mesh->is_set_as_top_level()) {
			r_out.push_back(mesh);
		}
		top_meshes(child, r_out);
	}
}

// Everything that moves or changes in the picture: the skeleton's pose, the body, the markers, the heel-to-tip lines and the overlay text.
Dictionary LabIkTunePanel::snapshot() {
	Node *lab = get_parent();
	Skeleton3D *skeleton = skeleton_of(lab_player());
	Array bones;
	for (int i = 0; i < skeleton->get_bone_count(); ++i) {
		bones.append(lab->call("_pub", i)); // (the published pose, world space: the IK's final result, which the skeleton itself only takes on in its idle pass)
	}
	std::vector<MeshInstance3D *> meshes;
	top_meshes(lab, meshes);
	Array tops;
	for (MeshInstance3D *mesh : meshes) {
		const Ref<BaseMaterial3D> material = mesh->get_material_override();
		tops.append(Array::make(mesh->get_global_transform(), mesh->is_visible(), material.is_valid() ? material->get_albedo() : Color(1, 1, 1)));
	}
	Array lines;
	const Ref<ImmediateMesh> immediate = lab->get("_sole_lines");
	if (immediate.is_valid()) {
		for (int k = 0; k < immediate->get_surface_count(); ++k) {
			const Ref<BaseMaterial3D> material = immediate->surface_get_material(k);
			lines.append(Array::make(immediate->surface_get_arrays(k)[Mesh::ARRAY_VERTEX], material.is_valid() ? material->get_albedo() : Color(1, 1, 1)));
		}
	}
	Object *ik = lab->get("_v2");
	const auto of = [ik](const char *p_property, const StringName &p_side, const Variant &p_default) {
		return ((Dictionary)ik->get(p_property)).get(p_side, p_default);
	};
	Dictionary debug;
	for (const StringName &side : { StringName("left"), StringName("right") }) {
		Dictionary entry;
		entry["look"] = (double)of("debug_look_lift", side, 0.0);
		entry["target"] = of("debug_target", side, Vector3());
		entry["plant"] = (double)of("debug_plant_weight", side, 0.0);
		entry["toe"] = (double)of("debug_toe_lift", side, 0.0);
		entry["state"] = of("debug_state", side, "").stringify();
		entry["ankle"] = of("debug_animated_ankle", side, Vector3());
		entry["ground"] = of("debug_ground", side, Vector3());
		entry["surface"] = of("debug_surface", side, "").stringify();
		entry["shift"] = of("debug_support_shift", side, "").stringify();
		entry["stshift"] = of("debug_stance_shift", side, "").stringify();
		entry["solve"] = of("debug_solve", side, "").stringify();
		entry["align"] = of("debug_align", side, "").stringify();
		debug[side] = entry;
	}
	Dictionary frame;
	frame["bones"] = bones;
	frame["player"] = lab_player()->get_global_transform();
	frame["tops"] = tops;
	frame["lines"] = lines;
	frame["detail"] = session_detail();
	frame["debug"] = debug;
	return frame;
}

Ref<Material> LabIkTunePanel::material_like(const Color &p_color, const Ref<Material> &p_fallback) {
	Node *lab = get_parent();
	Array known = Array::make(lab->get("_tip_material_touch"), lab->get("_tip_material_air"), lab->get("_sole_line_material"));
	known.append_array(((Dictionary)lab->get("_side_material")).values());
	for (int i = 0; i < known.size(); ++i) {
		const Ref<BaseMaterial3D> material = known[i];
		if (material.is_valid() && material->get_albedo().is_equal_approx(p_color)) {
			return material;
		}
	}
	return p_fallback;
}

void LabIkTunePanel::apply(const Dictionary &p_frame) {
	Node *lab = get_parent();
	Node3D *player = lab_player();
	Skeleton3D *skeleton = skeleton_of(player);
	player->set_global_transform(p_frame["player"]);
	const Array bones = p_frame["bones"];
	const Transform3D to_skeleton = skeleton->get_global_transform().affine_inverse();
	std::vector<Transform3D> in_skeleton(skeleton->get_bone_count());
	for (int i = 0; i < std::min((int)bones.size(), (int)skeleton->get_bone_count()); ++i) { // (parents come before their children)
		const Transform3D global_pose = to_skeleton * (Transform3D)bones[i];
		in_skeleton[i] = global_pose;
		const int parent = skeleton->get_bone_parent(i);
		const Transform3D local_pose = parent >= 0 ? in_skeleton[parent].affine_inverse() * global_pose : global_pose;
		skeleton->set_bone_pose_position(i, local_pose.origin);
		skeleton->set_bone_pose_rotation(i, local_pose.basis.get_rotation_quaternion());
		skeleton->set_bone_pose_scale(i, local_pose.basis.get_scale());
	}
	std::vector<MeshInstance3D *> meshes;
	top_meshes(lab, meshes);
	const Array tops = p_frame["tops"];
	if ((int)meshes.size() == tops.size()) {
		for (int k = 0; k < tops.size(); ++k) {
			const Array entry = tops[k];
			meshes[k]->set_global_transform(entry[0]);
			meshes[k]->set_visible(entry[1]);
			meshes[k]->set_material_override(material_like(entry[2], meshes[k]->get_material_override()));
		}
	}
	const Ref<ImmediateMesh> immediate = lab->get("_sole_lines");
	if (immediate.is_valid()) {
		immediate->clear_surfaces();
		const Array lines = p_frame["lines"];
		for (int i = 0; i < lines.size(); ++i) {
			const Array line = lines[i];
			immediate->surface_begin(Mesh::PRIMITIVE_LINES, material_like(line[1], Ref<Material>()));
			const PackedVector3Array vertices = line[0];
			for (const Vector3 &vertex : vertices) {
				immediate->surface_add_vertex(vertex);
			}
			immediate->surface_end();
		}
	}
	session_set_detail(p_frame["detail"]);
}

// The session runner is paused with the tree between the ticks: write the overlay's text into its label ourselves.
void LabIkTunePanel::show_detail(const String &p_text) {
	Node *runner = get_tree()->get_root()->get_node_or_null(NodePath("Session"));
	if (runner != nullptr && !runner->get("_title").stringify().is_empty()) {
		Label *label = Object::cast_to<Label>((Object *)runner->get("_label"));
		label->set_text(runner->get("_title").stringify() + (p_text.is_empty() ? String() : String("\n") + p_text));
	}
}

String LabIkTunePanel::dump_side() const {
	return arg("--ik-tune-dump-right") ? "right" : "left";
}

// Per recorded tick: the foot bone and the tip marker (world), and the overlay's line for that foot.
void LabIkTunePanel::dump_ticks() {
	const State &shared = state();
	const StringName side = dump_side();
	const bool left = dump_side() == "left";
	Object *ik = get_parent()->get("_v2");
	const int foot_bone = (int)((Dictionary)((Dictionary)ik->get("_legs"))[side])["foot"];
	for (int64_t t = rt_arg("--ik-tune-dump-from=", 70); t <= tick; ++t) {
		if (!shared.rec.has(t)) {
			continue;
		}
		const Dictionary f = shared.rec[t];
		const Vector3 foot = ((Transform3D)((Array)f["bones"])[foot_bone]).origin;
		const Array tops = f["tops"];
		const PackedStringArray detail_lines = f["detail"].stringify().split("\n");
		String left_line, mesh_text;
		for (const String &line : detail_lines) {
			if (line.begins_with(left ? "L(blue)" : "R(orange)")) {
				left_line = line.substr(0, 150);
				mesh_text = line.contains("| mesh ") ? line.substr(line.find("| mesh ")) : String();
			}
		}
		const Dictionary d = ((Dictionary)f["debug"])[side];
		const Vector3 target = d["target"];
		const Vector3 ankle = d["ankle"];
		const Vector3 tip = ((Transform3D)((Array)tops[0])[0]).origin;
		UtilityFunctions::print(vformat("IK_DUMP t%d foot(%.3f,%.3f,%.3f) target(%.3f,%.3f,%.3f) clipankle(%.3f,%.3f,%.3f) ground %s look %.3f plant %.2f toe %.3f %s shift %s stshift %s surf %s", t,
				(double)foot.x, (double)foot.y, (double)foot.z, (double)target.x, (double)target.y, (double)target.z, (double)ankle.x, (double)ankle.y, (double)ankle.z,
				d["ground"], d["look"], d["plant"], d["toe"], d["state"], d["shift"], d["stshift"], d["surface"]));
		UtilityFunctions::print("      ", left_line.substr(0, 110), " ", mesh_text);
	}
}

// Over the recorded walk: per foot, the CLIP / FLOAT ticks and the one-tick jumps of the foot bone (> 4 cm up, > 6 cm in all).
void LabIkTunePanel::dump_summary() {
	const State &shared = state();
	Object *ik = get_parent()->get("_v2");
	for (const StringName &side : { StringName("left"), StringName("right") }) {
		const int foot_bone = (int)((Dictionary)((Dictionary)ik->get("_legs"))[side])["foot"];
		Array clips, floats, jumps;
		Vector3 previous;
		bool has_previous = false;
		for (int64_t t = MIN_TICK; t <= tick; ++t) {
			if (!shared.rec.has(t)) {
				continue;
			}
			const Dictionary f = shared.rec[t];
			const Vector3 foot = ((Transform3D)((Array)f["bones"])[foot_bone]).origin;
			const PackedStringArray detail_lines = f["detail"].stringify().split("\n");
			for (const String &line : detail_lines) {
				if (line.begins_with(side == StringName("left") ? "L(blue)" : "R(orange)")) {
					if (line.contains(" CLIP ")) {
						clips.append(t);
					} else if (line.contains(" FLOAT ")) {
						floats.append(t);
					}
				}
			}
			if (has_previous && (foot.y - previous.y > 0.04 || foot.distance_to(previous) > 0.06)) {
				jumps.append(vformat("%d(dy %+.3f, d %.3f)", t, (double)(foot.y - previous.y), (double)foot.distance_to(previous)));
			}
			previous = foot;
			has_previous = true;
		}
		UtilityFunctions::print("IK_SUM ", side, " ticks ", shared.rec.size(), " CLIP ", clips, " FLOAT ", floats, " JUMPS ", jumps);
	}
}

// --ik-tune-replaytest=DIR: run to tick 90 recording, shoot it, show recorded 75, shoot, come back to 90, shoot.
void LabIkTunePanel::replay_test() {
	State &shared = state();
	const String dir = arg_value("--ik-tune-replaytest=");
	if (dir.is_empty() || fast || settle > 0 || !shared.is_paused) {
		return;
	}
	if (rt_stage == 0 && rt_arg("--ik-tune-zoom=", 0) > 0) {
		shared.orbit_zoom = (double)rt_arg("--ik-tune-zoom=", 0) / 100.0;
	}
	if (rt_wait > 0) {
		--rt_wait;
		return;
	}
	const int64_t goal = rt_arg("--ik-tune-goto=", 90);
	const auto shoot = [this, &dir](const char *p_name) {
		get_viewport()->get_texture()->get_image()->save_png(dir + String(p_name));
	};
	switch (rt_stage) {
		case 0:
			if (tick >= 60 && arg("--ik-tune-recordall")) {
				rt_stage = 10;
				on_record();
			} else if (tick >= 60) {
				rt_stage = 1;
				go_to(goal);
			}
			break;
		case 10:
			if (!record_run && !fast) {
				dump_summary();
				get_tree()->quit();
			}
			break;
		case 1:
			if (tick == goal) {
				if (arg("--ik-tune-dump")) {
					dump_ticks();
					get_tree()->quit();
				}
				for (int64_t k : { 60, 75, 89, 90 }) {
					UtilityFunctions::print("IK_RT detail ", k, " ", shared.rec.has(k) ? ((Dictionary)shared.rec[k])["detail"].stringify().substr(0, 40) : String("missing"));
				}
				UtilityFunctions::print("IK_RT recorded ticks ", shared.rec.size(), " has75 ", shared.rec.has(75), " has89 ", shared.rec.has(89), " has50 ", shared.rec.has(50));
				rt_stage = 2;
				rt_wait = 30;
			}
			break;
		case 2: {
			shoot("/live90.png");
			const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
			navigate(rt_arg("--ik-tune-viewtick=", 75));
			UtilityFunctions::print("IK_RT navigate(75) took us ", (int64_t)(Time::get_singleton()->get_ticks_usec() - t0), " view ", view_tick);
			rt_stage = 3;
			rt_wait = 30;
		} break;
		case 3: {
			String runner_label;
			const TypedArray<Node> labels = get_tree()->get_root()->find_children("*", "Label", true, false);
			for (int i = 0; i < labels.size(); ++i) {
				Label *l = Object::cast_to<Label>((Object *)labels[i]);
				if (String(l->get_path()).begins_with("/root/Session")) {
					runner_label = l->get_text().substr(0, 60).replace("\n", " / ");
				}
			}
			UtilityFunctions::print("IK_RT stage3 detail ", session_detail().substr(0, 14), " | runner label ", runner_label, " | view ", view_tick, " paused ", shared.is_paused);
			shoot("/rec75.png");
			navigate(76);
			rt_stage = 4;
			rt_wait = 30;
		} break;
		case 4:
			shoot("/rec76.png");
			navigate(90);
			UtilityFunctions::print("IK_RT back at live, view ", view_tick);
			rt_stage = 5;
			rt_wait = 30;
			break;
		case 5:
			shoot("/back90.png");
			on_back();
			on_back();
			on_back();
			UtilityFunctions::print("IK_RT after 3x back: view ", view_tick, " (87 expected)");
			on_forward();
			UtilityFunctions::print("IK_RT after forward: view ", view_tick, " (88 expected)");
			rt_stage = 6;
			rt_wait = 10;
			break;
		case 6:
			shared.slow = 2.0;
			on_toggle();
			rt_stage = 7;
			rt_wait = 120;
			break;
		case 7:
			UtilityFunctions::print("IK_RT after playing: view ", view_tick, " tick ", tick, " recorded ", shared.rec.size(), " playing ", playing);
			set_knob("TOE_TIP_FWD", 0.07);
			UtilityFunctions::print("IK_RT after knob: recorded ", shared.rec.size());
			get_tree()->quit();
			break;
	}
}
