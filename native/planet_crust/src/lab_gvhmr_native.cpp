#include "lab_gvhmr_native.h"

#include "character_editor_native.h"
#include "gvhmr_pack_native.h"
#include "lab_clip_layers_native.h"
#include "lab_stage_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_saver.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/timer.hpp>

using namespace godot;

namespace {
Dictionary json_file(const String &p_path) {
	const Variant data = JSON::parse_string(FileAccess::get_file_as_string(p_path));
	return data.get_type() == Variant::DICTIONARY ? Dictionary(data) : Dictionary();
}

Skeleton3D *skeleton_of(const Node *p_root) {
	return Object::cast_to<Skeleton3D>(p_root->find_child("Skeleton3D", true, false));
}

AnimationPlayer *player_of(const Node *p_root) {
	return Object::cast_to<AnimationPlayer>(p_root->find_child("AnimationPlayer", true, false));
}

// Plays a saved clip on a character with the character's own player.
AnimationPlayer *play_saved(const Node *p_root, const String &p_path) {
	AnimationPlayer *player = player_of(p_root);
	Ref<AnimationLibrary> library = player->has_animation_library("") ? player->get_animation_library("") : Ref<AnimationLibrary>();
	if (library.is_null()) {
		library.instantiate();
		player->add_animation_library("", library);
	}
	library->add_animation("clip", lab_load<Animation>(p_path));
	player->play("clip");
	return player;
}

Vector3 joint_at(const Skeleton3D *p_skeleton, const String &p_bone) {
	return p_skeleton->get_bone_global_pose(p_skeleton->find_bone(p_bone)).origin;
}

Vector3 flat(const Vector3 &p_vector) {
	return Vector3(p_vector.x, 0.0, p_vector.z);
}

// The turn about the vertical that brings the source's hips parallel to the character's: their rest poses face different ways.
double turn_between(const Skeleton3D *p_source, const Skeleton3D *p_target, const Dictionary &p_roles) {
	const Vector3 from = joint_at(p_source, "right_hip") - joint_at(p_source, "left_hip");
	const Vector3 to = joint_at(p_target, p_roles["RightUpLeg"]) - joint_at(p_target, p_roles["LeftUpLeg"]);
	return flat(from).signed_angle_to(flat(to), Vector3(0, 1, 0));
}
} // namespace

LabTask GvhmrDebug::play() {
	struct Pair {
		const char *name, *from, *to, *from_role, *to_role;
	};
	const Pair pairs[] = {
		{ "spine", "pelvis", "spine3", "Hips", "Spine2" },
		{ "neck", "spine3", "head", "Spine2", "Head" },
		{ "L thigh", "left_hip", "left_knee", "LeftUpLeg", "LeftLeg" },
		{ "L shin", "left_knee", "left_ankle", "LeftLeg", "LeftFoot" },
		{ "R thigh", "right_hip", "right_knee", "RightUpLeg", "RightLeg" },
		{ "R shin", "right_knee", "right_ankle", "RightLeg", "RightFoot" },
		{ "L arm", "left_shoulder", "left_elbow", "LeftArm", "LeftForeArm" },
		{ "L forearm", "left_elbow", "left_wrist", "LeftForeArm", "LeftHand" },
		{ "R arm", "right_shoulder", "right_elbow", "RightArm", "RightForeArm" },
		{ "R forearm", "right_elbow", "right_wrist", "RightForeArm", "RightHand" },
		{ "hips L-R", "left_hip", "right_hip", "LeftUpLeg", "RightUpLeg" },
		{ "shoulders L-R", "left_shoulder", "right_shoulder", "LeftArm", "RightArm" },
	};
	const LabOptions options;
	const Dictionary manifest = json_file(options.text("manifest"));
	const Dictionary roles = manifest["humanoid_map"];
	Node *source_root = lab_scene(options.text("source"));
	add_child(source_root);
	Node *target_root = lab_scene(manifest["model_path"]);
	add_child(target_root);
	AnimationPlayer *source_player = player_of(source_root);
	source_player->play(source_player->get_animation_list()[0]);
	AnimationPlayer *target_player = play_saved(target_root, options.text("clip"));
	const Skeleton3D *source = skeleton_of(source_root), *target = skeleton_of(target_root);
	const auto seek = [&](double p_time) {
		source_player->seek(p_time, true);
		target_player->seek(p_time, true);
	};
	const auto words = [](const Vector3 &v) { return String(vformat("(%5.2f %5.2f %5.2f)", v.x, v.y, v.z)); };
	const double at = options.number("at", 1.0);
	seek(at);
	co_await lab_process_frames(this, 2);
	UtilityFunctions::print("--- at ", at, "s   (source turned to the target's facing; angle = between source and target)");
	const Basis turn(Vector3(0, 1, 0), turn_between(source, target, roles));
	for (const Pair &pair : pairs) {
		const Vector3 a = turn.xform((joint_at(source, pair.to) - joint_at(source, pair.from)).normalized());
		const Vector3 b = (joint_at(target, roles[pair.to_role]) - joint_at(target, roles[pair.from_role])).normalized();
		UtilityFunctions::print(vformat("%-14s src %s  dst %s  angle %5.1f deg", pair.name, words(a), words(b), Math::rad_to_deg(a.angle_to(b))));
	}
	const double end = options.number("end", 0.0);
	if (end > 0.0) {
		seek(0.0);
		co_await lab_process_frames(this, 2);
		const auto facing = [](const Vector3 &p_left, const Vector3 &p_right) { return flat((p_right - p_left).cross(Vector3(0, 1, 0))).normalized(); };
		const Vector3 source_from = joint_at(source, "pelvis"), target_from = joint_at(target, roles["Hips"]);
		const Vector3 source_facing = facing(joint_at(source, "left_hip"), joint_at(source, "right_hip"));
		const Vector3 target_facing = facing(joint_at(target, roles["LeftUpLeg"]), joint_at(target, roles["RightUpLeg"]));
		seek(end);
		co_await lab_process_frames(this, 2);
		const Vector3 source_moved = flat(joint_at(source, "pelvis") - source_from), target_moved = flat(joint_at(target, roles["Hips"]) - target_from);
		UtilityFunctions::print(vformat("travel src %.2f m, %.2f of it along its facing | dst %.2f m, %.2f along its facing", source_moved.length(), source_moved.normalized().dot(source_facing), target_moved.length(),
				target_moved.normalized().dot(target_facing)));
		UtilityFunctions::print("facing (world, xz) src ", words(source_facing), " dst ", words(target_facing));
	}
	UtilityFunctions::print("pelvis position src ", words(joint_at(source, "pelvis")), " dst ", words(joint_at(target, roles["Hips"])));
	get_tree()->quit();
}

LabTask GvhmrViewer::play() {
	const LabOptions options;
	Node3D *source = nullptr;
	if (options.has("source")) {
		source = lab_scene<Node3D>(options.text("source"));
		source->set_position(Vector3(-1.2, 0.0, 0.0));
		add_child(source);
		AnimationPlayer *player = player_of(source);
		player->play(player->get_animation_list()[0]);
	}
	Node3D *target = lab_scene<Node3D>(options.text("target_model"));
	target->set_position(Vector3(source != nullptr ? 1.2 : 0.0, 0.0, 0.0));
	add_child(target);
	AnimationPlayer *player = play_saved(target, options.text("clip"));
	UtilityFunctions::print("player root_node ", player->get_root_node(), " animations ", player->get_animation_list());
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2(12, 12));
	lab_mesh(this, plane);
	lab_sun(this, Vector3(-45, -30, 0));
	lab_sky(this, Color(0.5, 0.65, 0.85), Color(0.7, 0.7, 0.75));
	Camera3D *camera = memnew(Camera3D);
	add_child(camera);
	camera->look_at_from_position(Vector3(0, 1.4, 5.5), Vector3(0, 0.9, 0));
	if (options.has("cam")) {
		const PackedFloat64Array v = options.text("cam").split_floats(",");
		camera->look_at_from_position(Vector3(v[0], v[1], v[2]), Vector3(v[3], v[4], v[5]));
	}
	co_await lab_process_frames(this, 2);
	if (source != nullptr) {
		const Skeleton3D *skeleton = skeleton_of(target);
		Dictionary roles = json_file(options.text("manifest")).get("humanoid_map", Dictionary());
		if (roles.is_empty()) {
			roles["LeftUpLeg"] = "mixamorig_LeftUpLeg";
			roles["RightUpLeg"] = "mixamorig_RightUpLeg";
		}
		source->set_rotation(Vector3(0.0, turn_between(skeleton_of(source), skeleton, roles), 0.0));
	}
	co_await lab_seconds(this, options.number("at", 2.0));
	if (options.has("shot")) {
		lab_picture(this, options.text("shot"));
		get_tree()->quit();
	}
}

LabTask GvhmrFeet::play() {
	const LabOptions options;
	const Dictionary manifest = json_file(options.text("manifest"));
	const Dictionary contacts = json_file(options.text("contacts"));
	Node *character = lab_scene(manifest["model_path"]);
	add_child(character);
	AnimationPlayer *player = play_saved(character, options.text("clip"));
	const Skeleton3D *skeleton = skeleton_of(character);
	const Dictionary roles = manifest["humanoid_map"];
	const bool ankles = options.text("bone") == "ankle"; // (what the foot lock pins)
	struct Foot {
		int bone = -1;
		Array drifts; // cm, one per planted stretch
		double height_sum = 0.0;
		int planted = 0;
		Vector3 start, last;
		bool on = false;
	} feet[2];
	for (int side = 0; side < 2; side++) {
		const String name = side == 0 ? "Left" : "Right";
		const String ankle = roles[name + String("Foot")];
		feet[side].bone = skeleton->find_bone(ankles ? ankle : String(roles.get(name + String("ToeBase"), ankle)));
	}
	const Array planted = contacts["planted"];
	const double fps = contacts["fps"];
	double lowest = 1e9;
	const auto end_stretch = [](Foot &r_foot) {
		r_foot.drifts.push_back(Math::snapped(flat(r_foot.last - r_foot.start).length() * 100.0, 0.1));
		r_foot.on = false;
	};
	for (int frame = 0; frame < planted.size(); frame++) {
		player->seek(MIN(frame / fps, player->get_current_animation_length() - 0.001), true); // (at the end itself a looping clip would wrap)
		co_await lab_process_frame(this);
		for (int side = 0; side < 2; side++) {
			Foot &foot = feet[side];
			const Vector3 at = skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(foot.bone).origin);
			lowest = MIN(lowest, (double)at.y);
			if ((int)Array(planted[frame])[side] == 1) {
				foot.start = foot.on ? foot.start : at;
				foot.last = at;
				foot.on = true;
				foot.height_sum += at.y;
				foot.planted++;
			} else if (foot.on) {
				end_stretch(foot);
			}
		}
	}
	for (int side = 0; side < 2; side++) {
		Foot &foot = feet[side];
		if (foot.on) {
			end_stretch(foot);
		}
		double sum = 0.0;
		for (int i = 0; i < foot.drifts.size(); i++) {
			sum += double(foot.drifts[i]);
		}
		UtilityFunctions::print(vformat("%s toe: %d stretches, drift per stretch %s cm (mean %.1f), planted height mean %.1f cm above the lowest point of the clip", side == 0 ? "left" : "right", foot.drifts.size(), foot.drifts,
				sum / MAX((int)foot.drifts.size(), 1), (foot.height_sum / MAX(foot.planted, 1) - lowest) * 100.0));
	}
	get_tree()->quit();
}

LabTask GvhmrEditorCheck::play() {
	verdict = "GVHMR_EDITOR_CHECK";
	CharacterEditor *editor = lab_scene<CharacterEditor>("res://tools/character_editor/character_editor.tscn");
	add_child(editor);
	co_await lab_process_frames(this, 10);
	editor->call("load_character", "player"); // (the editor opens empty)
	co_await lab_process_frames(this, 10);
	OptionButton *groups = editor->get_animation_group_picker();
	for (int i = 0; i < groups->get_item_count(); i++) {
		if (String(groups->get_item_metadata(i)) == "GVHMR pack (generated)") {
			groups->select(i);
			editor->call("on_animation_group_selected", i);
		}
	}
	OptionButton *clips = editor->get_animation_picker();
	UtilityFunctions::print("clips in picker: ", clips->get_item_count());
	check(clips->get_item_count() > 2, "the editor lists no GVHMR clips");
	if (!failures.is_empty()) {
		finish();
		co_return;
	}
	clips->select(2);
	editor->call("on_animation_selected", 2);
	const AnimationPlayer *player = editor->get_body()->get_anim_player();
	const Skeleton3D *skeleton = editor->get_body()->get_skeleton();
	UtilityFunctions::print("current: ", editor->get_current_animation_name(), " playing=", player->is_playing(), " anim=", player->get_current_animation());
	const int arm = MAX(skeleton->find_bone("mixamorig_LeftArm"), 0);
	const Quaternion before = skeleton->get_bone_pose_rotation(arm);
	double moved = 0.0;
	for (int i = 0; i < 30; i++) {
		co_await lab_process_frame(this);
		moved = MAX(moved, lab_degrees_between(before, skeleton->get_bone_pose_rotation(arm)));
	}
	UtilityFunctions::print(vformat("the left arm turned up to %.2f deg in 30 frames", moved));
	check(moved > 0.05, "the clip does not move the skeleton");
	finish();
}

LabTask GvhmrLibraryCheck::play() {
	verdict = "GVHMR_LIBRARY_CHECK";
	for (const char *path : { "res://assets/models/mixamo_characters/Y Bot.character.json", "res://assets/models/pistol_starter/MotusMan/MotusMan_v55.character.json" }) {
		const Dictionary manifest = json_file(path);
		const String name = manifest.get("display_name", path);
		Node *root = lab_scene(manifest["model_path"]);
		add_child(root);
		Skeleton3D *skeleton = skeleton_of(root);
		check(neutral_torso(skeleton, manifest["humanoid_map"]), name + String(": a source that does not move bends the character"));
		const uint64_t started = Time::get_singleton()->get_ticks_msec();
		Ref<AnimationLibrary> library;
		library.instantiate();
		const int added = GvhmrPack::add_to(library, skeleton, manifest["humanoid_map"]);
		const double seconds = (Time::get_singleton()->get_ticks_msec() - started) / 1000.0;
		int wanted = 0, bad = 0;
		const Array catalog = GvhmrPack::catalog();
		for (int i = 0; i < catalog.size(); i++) {
			const String rating = Dictionary(catalog[i])["rating"];
			wanted += rating == "ok" || rating == "usable" ? 1 : 0;
		}
		const TypedArray<StringName> clips = library->get_animation_list();
		for (int i = 0; i < clips.size(); i++) {
			const String clip = clips[i];
			const Ref<Animation> animation = library->get_animation(clip);
			double hips = -1.0;
			for (int track = 0; track < animation->get_track_count() && hips < 0.0; track++) {
				if (animation->track_get_type(track) == Animation::TYPE_POSITION_3D) {
					hips = Vector3(animation->track_get_key_value(track, animation->track_get_key_count(track) / 2)).y;
				}
			}
			const bool low = clip.contains("Slide") || clip.contains("Roll") || clip.contains("Cover"); // (lying on the ground, or crouched behind cover)
			const bool high = clip.contains("Monkey"); // (hanging from overhead bars)
			if (animation->get_length() < 1.0 || animation->get_track_count() < 20 || (hips < 0.3 && !low) || (hips > 2.5 && !high)) {
				bad++;
				UtilityFunctions::print("  BAD ", clip, " length ", animation->get_length(), " tracks ", animation->get_track_count(), " hips y ", hips);
			}
		}
		UtilityFunctions::print(vformat("%s: %d/%d clips in %.1f s, %d bad", name, added, wanted, seconds, bad));
		check(added == wanted && bad == 0, name + String(": clips are missing or bad"));
		root->queue_free();
	}
	finish();
	co_return;
}

// Whatever the source's own spine curve and collar slope are, no motion at all must leave the character in its rest pose.
bool GvhmrLibraryCheck::neutral_torso(Skeleton3D *p_skeleton, const Dictionary &p_roles) {
	Dictionary data = json_file(GvhmrPack::dir() + String("json/HY_HangIdleA_s0.json"));
	Array zero;
	zero.resize(22 * 3);
	zero.fill(0.0);
	data["frames"] = 2;
	data["rotations"] = Array::make(zero, zero);
	data["transl"] = Array::make(Array::make(0, 0, 0), Array::make(0, 0, 0));
	const String path = vformat("user://neutral_torso_%d.json", OS::get_singleton()->get_process_id());
	{
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		if (file.is_null()) {
			return false;
		}
		file->store_string(JSON::stringify(data));
	}
	const Ref<Animation> clip = GvhmrPack::retarget(path, p_skeleton, p_roles, Dictionary());
	DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(path));
	for (const char *role : { "Hips", "Spine", "Spine1", "Spine2", "Neck", "Head", "LeftShoulder", "RightShoulder" }) {
		const int bone = clip_bone(p_skeleton, p_roles, role);
		const int track = clip->find_track(NodePath(vformat("%s:%s", p_skeleton->get_name(), p_roles[role])), Animation::TYPE_ROTATION_3D);
		if (bone < 0 || track < 0) {
			UtilityFunctions::print("  Missing neutral pose track for ", role);
			return false;
		}
		if (lab_degrees_between(p_skeleton->get_bone_rest(bone).basis.get_rotation_quaternion(), clip->rotation_track_interpolate(track, 0.0)) > 0.1) {
			UtilityFunctions::print("  Neutral pose distorted at ", role);
			return false;
		}
	}
	return true;
}

LabTask GvhmrRetarget::play() {
	const LabOptions options;
	const Dictionary manifest = json_file(options.text("target_manifest"));
	Node *target = lab_scene(manifest["model_path"]);
	Dictionary how;
	how["speed"] = options.number("speed", 0.0);
	how["inplace"] = options.text("inplace") == "true";
	how["hands"] = options.text("hands");
	how["contacts"] = options.text("contacts");
	how["force_loop"] = options.text("force_loop") == "true";
	const Ref<Animation> clip = GvhmrPack::retarget(options.text("source_json"), skeleton_of(target), manifest["humanoid_map"], how);
	memdelete(target);
	const String output = options.text("output");
	DirAccess::make_dir_recursive_absolute(output.get_base_dir());
	const Error saved = ResourceSaver::get_singleton()->save(clip, output);
	UtilityFunctions::print(vformat("RETARGET_OK %s length=%.2f tracks=%d save=%d", output, clip->get_length(), clip->get_track_count(), (int)saved));
	get_tree()->quit(saved == OK ? 0 : 1);
	co_return;
}

// ---- the older clips

namespace {
const struct {
	const char *name, *own, *retargeted;
} ALS_CLIPS[] = {
	{ "walk", "res://assets/models/als_mannequin_standalone/ALS_N_Walk_F.fbx", "res://assets/models/als_retarget_test/ALS_N_Walk_F_on_ybot.res" },
	{ "sword_a", "res://assets/models/als_mannequin_standalone/AS_Sword_A.fbx", "res://assets/models/als_retarget_test/AS_Sword_A_on_ybot.res" },
	{ "sword_b", "res://assets/models/als_mannequin_standalone/AS_Sword_B.fbx", "res://assets/models/als_retarget_test/AS_Sword_B_on_ybot.res" },
	{ "sword_c", "res://assets/models/als_mannequin_standalone/AS_Sword_C.fbx", "res://assets/models/als_retarget_test/AS_Sword_C_on_ybot.res" },
};

Ref<Animation> looping_copy(const Ref<Animation> &p_clip) {
	const Ref<Animation> copy = p_clip->duplicate();
	copy->set_loop_mode(Animation::LOOP_LINEAR);
	return copy;
}
} // namespace

void AlsRetargetViewer::_ready() {
	players[0] = player_of(get_node_or_null("AlsStandalone"));
	players[1] = player_of(get_node_or_null("MotusManRetargeted"));
	Ref<AnimationLibrary> own, retargeted;
	own.instantiate();
	retargeted.instantiate();
	// Every FBX of the mannequin has its own node layout (the one with the mesh has the skeleton a level deeper), and an animation's tracks are paths from its player's root:
	// each track is pointed at this skeleton.
	const String skeleton = String(players[0]->get_node_or_null(players[0]->get_root_node())->get_path_to(skeleton_of(get_node_or_null("AlsStandalone"))));
	for (const auto &one : ALS_CLIPS) {
		Node *exported = lab_scene(one.own);
		const Ref<Animation> clip = looping_copy(player_of(exported)->get_animation("Unreal Take"));
		for (int track = 0; track < clip->get_track_count(); track++) {
			const NodePath path = clip->track_get_path(track);
			if (path.get_subname_count() > 0) {
				clip->track_set_path(track, NodePath(skeleton + String(":") + String(path.get_subname(0))));
			}
		}
		own->add_animation(one.name, clip);
		memdelete(exported);
		retargeted->add_animation(one.name, looping_copy(lab_load<Animation>(one.retargeted)));
	}
	players[0]->add_animation_library("clips", own);
	players[1]->add_animation_library("clips", retargeted);
	play_clip();
	Timer *timer = memnew(Timer);
	timer->set_wait_time(2.5);
	timer->set_autostart(true);
	timer->connect("timeout", callable_mp(this, &AlsRetargetViewer::next_clip));
	add_child(timer);
}

void AlsRetargetViewer::next_clip() {
	clip = (clip + 1) % (int)std::size(ALS_CLIPS);
	play_clip();
}

void AlsRetargetViewer::play_clip() {
	const String name = ALS_CLIPS[clip].name;
	for (AnimationPlayer *player : players) {
		player->play(String("clips/") + name);
	}
	Object::cast_to<Label>(get_node_or_null("UI/CurrentClipLabel"))->set_text(vformat(String::utf8("Clip: %s  (left: ALS standalone · right: retargeted onto Y Bot)"), name));
}

void AnimationViewer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_boss_clip"), &AnimationViewer::get_boss_clip);
	ClassDB::bind_method(D_METHOD("set_boss_clip", "clip"), &AnimationViewer::set_boss_clip);
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "boss_clip"), "set_boss_clip", "get_boss_clip");
}

void AnimationViewer::_ready() {
	Object::cast_to<Camera3D>(get_node_or_null("TestRoom/PlaceholderCamera"))->set_current(false);
	Object::cast_to<Camera3D>(get_node_or_null("PreviewCamera"))->make_current();
	// Mixamo's clips come without a mesh but have the skeleton of The Boss: his player takes them.
	Ref<AnimationLibrary> pack;
	pack.instantiate();
	const std::pair<const char *, const char *> clips[] = { { "walking", "walking.fbx" }, { "idle", "idle.fbx" }, { "sneak", "crouched sneaking left.fbx" } };
	for (const auto &one : clips) {
		Node *exported = lab_scene(String("res://assets/models/action_adventure_pack/") + one.second);
		pack->add_animation(one.first, looping_copy(player_of(exported)->get_animation("mixamo_com")));
		memdelete(exported);
	}
	AnimationPlayer *boss = Object::cast_to<AnimationPlayer>(get_node_or_null("TheBoss/AnimationPlayer"));
	boss->add_animation_library("pack", pack);
	boss->play(String("pack/") + String(boss_clip));
	// MotusMan's FBX names textures of its author's machine: the diffuse map that ships with the pack goes on again.
	const Ref<StandardMaterial3D> skin = lab_paint(Color(1, 1, 1));
	skin->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, lab_load<Texture2D>("res://assets/models/pistol_starter/MotusMan/sourceimages/MCG_diff.jpg"));
	skin->set_roughness(0.8);
	const TypedArray<Node> meshes = get_node_or_null("MotusMan")->find_children("*", "MeshInstance3D", true, false);
	for (int i = 0; i < meshes.size(); i++) {
		Object::cast_to<MeshInstance3D>(meshes[i])->set_material_override(skin);
	}
	AnimationPlayer *motus = Object::cast_to<AnimationPlayer>(get_node_or_null("MotusMan/AnimationPlayer"));
	motus->get_animation("W1_Stand_Aim_Idle_IPC")->set_loop_mode(Animation::LOOP_LINEAR);
	motus->play("W1_Stand_Aim_Idle_IPC");
}
