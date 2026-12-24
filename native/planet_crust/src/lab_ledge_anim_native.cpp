#include "lab_ledge_anim_native.h"

#include "lab_check_native.h"

#include <godot_cpp/classes/animation_tree.hpp>
#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
const Vector3 UP(0, 1, 0);
constexpr double SPREAD = 2.5; // m between the figures

Ref<BoxMesh> box(const Vector3 &p_size) {
	Ref<BoxMesh> mesh;
	mesh.instantiate();
	mesh->set_size(p_size);
	return mesh;
}
} // namespace

// --- the stick figure ---

void LedgeAnimLab::_ready() {
	const String wanted = lab_argument("--clip");
	dir = lab_argument("--dir", dir).trim_suffix("/") + "/";
	shot = lab_argument("--shot");
	shot_at = lab_argument("--at", "-1").to_float();
	yaw = lab_argument("--yaw", String::num(yaw)).to_float();
	for (const String &file : DirAccess::get_files_at(dir)) {
		if (file.ends_with(".bvh")) {
			files.append(file);
		}
	}
	files.sort();

	Ref<Environment> environment;
	environment.instantiate();
	environment->set_background(Environment::BG_COLOR);
	environment->set_bg_color(Color(0.2, 0.24, 0.3));
	environment->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	environment->set_ambient_light_color(Color(0.5, 0.5, 0.55));
	WorldEnvironment *world_environment = memnew(WorldEnvironment);
	world_environment->set_environment(environment);
	add_child(world_environment);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-50.0, -30.0, 0.0));
	sun->set_shadow(true);
	add_child(sun);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2(30.0, 30.0));
	Ref<StandardMaterial3D> ground_material, line_material;
	ground_material.instantiate();
	ground_material->set_albedo(Color(0.16, 0.17, 0.18));
	ground = block(plane, ground_material);
	ledge_material.instantiate();
	ledge_material->set_albedo(Color(0.28, 0.25, 0.22));
	ledge = block(Ref<Mesh>(), ledge_material);
	lines.instantiate();
	line_material.instantiate();
	line_material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	line_material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	line_material->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	block(lines, line_material);
	camera = memnew(Camera3D);
	camera->set_near(0.05);
	add_child(camera);
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	label = memnew(Label);
	label->set_position(Vector2(16, 12));
	label->add_theme_color_override("font_shadow_color", Color(0, 0, 0));
	label->add_theme_constant_override("shadow_offset_x", 1);
	label->add_theme_constant_override("shadow_offset_y", 1);
	layer->add_child(label);

	build();
	camera->make_current();
	index = MAX((int)files.find(wanted + String(".bvh")), 0);
	for (int i = 0; index == 0 && !wanted.is_empty() && i < files.size(); i++) {
		index = files[i].contains(wanted) ? i : 0;
	}
	load_clip();
}

MeshInstance3D *LedgeAnimLab::block(const Ref<Mesh> &p_mesh, const Ref<Material> &p_material) {
	MeshInstance3D *made = memnew(MeshInstance3D);
	made->set_mesh(p_mesh);
	made->set_material_override(p_material);
	add_child(made);
	return made;
}

void LedgeAnimLab::line(const Vector3 &p_from, const Vector3 &p_to) {
	lines->surface_add_vertex(p_from);
	lines->surface_add_vertex(p_to);
}

bool LedgeAnimLab::drawn(const String &p_joint) {
	for (const char *part : { "twist", "offset", "wrinkle", "holster", "attachment", "pinky", "ring", "middle", "index", "thumb" }) {
		if (p_joint.contains(part)) {
			return false;
		}
	}
	return true;
}

String LedgeAnimLab::caption(const String &p_more) const {
	return vformat("%s\n%d / %d   t=%.2f / %.2f s   %.0f fps   speed %.2f%s\n[Left/Right] clip  [Space] pause  [ [ ] ] speed  [Home] restart%s", clip.title, index + 1, (int)files.size(),
			Math::fposmod(moment(), clip.duration()), clip.duration(), 1.0 / clip.frame_time, speed, paused ? "  PAUSED" : "", p_more);
}

void LedgeAnimLab::load_clip() {
	if (files.is_empty()) {
		label->set_text(String("no BVH in ") + dir);
		return;
	}
	clip = BvhClip();
	loaded = clip.load(dir + files[index]);
	time = 0.0;
	ledge->set_visible(false);
	if (loaded) {
		clip_loaded();
	}
}

// The ledge's top is at the wrist height and its face at the wrist depth, taken from the frame where the hands are highest above the feet. Clips where the
// hands never go overhead get no ledge.
void LedgeAnimLab::clip_loaded() {
	const int right = clip.joint("r_wrist"), left = clip.joint("l_wrist"), ankle = clip.joint("l_ankle");
	double best = -1.0;
	Vector3 grab;
	for (int step = 0; step < MAX((int)clip.frames.size(), 2); step++) {
		const std::vector<Transform3D> pose = clip.pose(step * clip.frame_time, false);
		const Vector3 hands = (pose[right].origin + pose[left].origin) * 0.5;
		if (hands.y - pose[ankle].origin.y > best) {
			best = hands.y - pose[ankle].origin.y;
			grab = hands;
		}
	}
	if (best >= 1.2) {
		ledge->set_visible(true);
		ledge->set_mesh(box(Vector3(6.0, grab.y, 2.0)));
		ledge->set_position(Vector3(0.0, grab.y * 0.5, grab.z + 1.0));
	}
}

void LedgeAnimLab::draw() {
	const std::vector<Transform3D> pose = clip.pose(moment(), true);
	for (int joint = 0; joint < clip.names.size(); joint++) {
		const String name = clip.names[joint];
		if (clip.parents[joint] >= 0 && drawn(name)) {
			lines->surface_set_color(name.begins_with("l_") ? Color(0.4, 0.8, 1.0) : (name.begins_with("r_") ? Color(1.0, 0.5, 0.45) : Color(1.0, 0.85, 0.3)));
			line(pose[clip.parents[joint]].origin, pose[joint].origin);
		}
	}
	const Vector3 mover = pose[0].origin; // the clip's anchor on the ground, as a cross
	lines->surface_set_color(Color(0.5, 1.0, 0.5));
	line(mover - Vector3(0.3, 0, 0), mover + Vector3(0.3, 0, 0));
	line(mover - Vector3(0, 0, 0.3), mover + Vector3(0, 0, 0.3));
	label->set_text(caption());
}

void LedgeAnimLab::_process(double p_delta) {
	if (!loaded) {
		return;
	}
	time += paused ? 0.0 : p_delta * speed;
	lines->clear_surfaces();
	lines->surface_begin(Mesh::PRIMITIVE_LINES);
	draw();
	lines->surface_end();
	const double turn = Math::deg_to_rad(yaw), tip = Math::deg_to_rad(pitch);
	camera->look_at_from_position(target + Vector3(Math::sin(turn) * Math::cos(tip), -Math::sin(tip), Math::cos(turn) * Math::cos(tip)) * distance, target);
	if (!camera->is_current()) {
		camera->make_current(); // (the player scene's own camera keeps asking for the view)
	}
	if (!shot.is_empty() && Engine::get_singleton()->get_frames_drawn() > 40) {
		get_viewport()->get_texture()->get_image()->save_png(shot);
		report();
		UtilityFunctions::print("LEDGE_ANIM_LAB picture ", shot);
		shot = "";
		get_tree()->quit();
	}
}

void LedgeAnimLab::_unhandled_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	const Ref<InputEventKey> pressed = p_event;
	if (button.is_valid()) {
		if (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP) {
			distance = MAX(distance * 0.9, 0.5);
		} else if (button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
			distance = MIN(distance * 1.1, 30.0);
		} else {
			drag = button->is_pressed() ? (int)button->get_button_index() : 0;
		}
	} else if (motion.is_valid() && drag != 0) {
		const Vector2 moved = motion->get_relative();
		if (drag == MOUSE_BUTTON_LEFT) {
			yaw -= moved.x * 0.4;
			pitch = CLAMP(pitch - moved.y * 0.4, -89.0, 89.0);
		} else {
			const Basis basis = camera->get_global_basis();
			target += (-basis.get_column(0) * moved.x + basis.get_column(1) * moved.y) * distance * 0.0016;
		}
	} else if (pressed.is_valid() && pressed->is_pressed() && !pressed->is_echo()) {
		switch (pressed->get_keycode()) {
			case KEY_RIGHT:
			case KEY_LEFT:
				index = Math::posmod(index + (pressed->get_keycode() == KEY_RIGHT ? 1 : -1), MAX((int)files.size(), 1));
				load_clip();
				break;
			case KEY_SPACE:
				paused = !paused;
				break;
			case KEY_BRACKETRIGHT:
				speed = MIN(speed * 1.25, 4.0);
				break;
			case KEY_BRACKETLEFT:
				speed = MAX(speed * 0.8, 0.05);
				break;
			case KEY_HOME:
				time = 0.0;
				break;
			default:
				key(pressed->get_keycode());
		}
	}
}

// --- the player's model ---

LedgePlayerLab::LedgePlayerLab() {
	yaw = 60.0;
	distance = 9.0;
	target.y = 1.2;
}

void LedgePlayerLab::tag(const String &p_title, const Vector3 &p_at) {
	Label3D *made = memnew(Label3D);
	made->set_text(p_title);
	made->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
	made->set_draw_flag(Label3D::FLAG_DISABLE_DEPTH_TEST, true);
	made->set_pixel_size(0.004);
	add_child(made);
	made->set_position(p_at + Vector3(0.0, 2.5, 0.0));
}

// The player scene, switched off: only its model and skeleton are used, posed by hand every frame.
Player *LedgePlayerLab::figure(const String &p_title, const Vector3 &p_at) {
	Player *player = lab_scene<Player>("res://actors/player/player.tscn");
	add_child(player);
	player->set_global_position(p_at);
	const TypedArray<Node> cameras = player->find_children("*", "Camera3D", true, false), layers = player->find_children("*", "CanvasLayer", true, false);
	for (int64_t i = 0; i < cameras.size(); i++) {
		Object::cast_to<Camera3D>(cameras[i])->clear_current(false); // the lab has its own camera
	}
	for (int64_t i = 0; i < layers.size(); i++) {
		Object::cast_to<CanvasLayer>(layers[i])->set_visible(false); // and no game HUD
	}
	player->set_physics_process(false);
	player->set_process(false);
	player->set_process_unhandled_input(false);
	player->body->set_process(false);
	player->body->set_physics_process(false);
	player->body->anim_player->stop();
	player->body->anim_player->set_active(false);
	for (int i = 0; i < player->skeleton->get_child_count(); i++) {
		if (SkeletonModifier3D *modifier = Object::cast_to<SkeletonModifier3D>(player->skeleton->get_child(i))) {
			modifier->set_active(false);
		}
	}
	const TypedArray<Node> trees = player->body->find_children("*", "AnimationTree", true, false);
	for (int64_t i = 0; i < trees.size(); i++) {
		Object::cast_to<AnimationTree>(trees[i])->set_active(false);
	}
	tag(p_title, p_at);
	return player;
}

void LedgePlayerLab::build() {
	distance = lab_argument("--distance", String::num(distance)).to_float();
	target.y = lab_argument("--height", String::num(target.y)).to_float();
	row = lab_argument("--row") == "z" ? Vector3(0, 0, 1) : row;
	stick = lab_flag("--stick");
	ledge_material->set_albedo(Color(0.28, 0.25, 0.22, 0.45));
	ledge_material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	plain = figure("plain retarget", Vector3());
	tag("raw BVH", -row * SPREAD);
	baked_player = figure("baked (climb pipeline)", row * SPREAD);
	baked_retarget = BvhRetarget(baked_player->skeleton, baked_player->body->_target_humanoid_map);
	// the baked player's wall: its face where the player stands, its top at the wrists' height, in front of the body
	const Vector3 forward = baked_retarget.target_forward();
	block(box(Vector3(2.2, 6.0, 2.0)), ledge_material)->set_global_transform(Transform3D(Basis::looking_at(forward, UP), row * SPREAD + forward + UP * (GALS_WRIST - 3.0)));
	retarget = BvhRetarget(plain->skeleton, plain->body->_target_humanoid_map);
	if (!retarget.has_roles()) {
		UtilityFunctions::push_error("LedgePlayerLab: the player's humanoid map misses the hips / spine / legs");
	}
	BvhClip reference;
	if (reference.load(dir + "ledge-facing-idle.bvh")) {
		const std::vector<Transform3D> pose = reference.pose(0.0, false);
		Vector3 feet = pose[reference.joint("l_ball")].origin - pose[reference.joint("l_ankle")].origin + pose[reference.joint("r_ball")].origin - pose[reference.joint("r_ankle")].origin;
		feet.y = 0.0;
		const Vector3 source_forward = feet.normalized(), target_forward = retarget.target_forward();
		retarget.yaw = Basis(UP, source_forward.signed_angle_to(target_forward, UP));
		retarget.scale = retarget.fit_scale(reference);
		UtilityFunctions::print("LEDGE_LAB source forward ", source_forward, " player forward ", target_forward, " scale ", retarget.scale);
		UtilityFunctions::print("LEDGE_LAB hips-based turn puts the feet at ", retarget.facing_yaw(reference, 0.0).xform(source_forward));
	}
}

// The ledge from the frame where the hands are highest above the hips (the hang). The block extends the way the body faces then, and goes far below, because
// the ground under a hang is somewhere else. Clips without a hang get a floor and no block.
void LedgePlayerLab::clip_loaded() {
	const int right = clip.joint("r_wrist"), left = clip.joint("l_wrist"), hips = clip.joint("pelvis");
	double best = 0.45;
	Vector3 hands, facing;
	for (int step = 0; step < MAX((int)clip.frames.size(), 2); step++) {
		const std::vector<Transform3D> pose = clip.pose(step * clip.frame_time, false);
		const Vector3 middle = (pose[right].origin + pose[left].origin) * 0.5;
		if (middle.y - pose[hips].origin.y > best) {
			best = middle.y - pose[hips].origin.y;
			hands = middle;
			facing = pose[clip.joint("l_ball")].origin - pose[clip.joint("l_ankle")].origin + pose[clip.joint("r_ball")].origin - pose[clip.joint("r_ankle")].origin;
		}
	}
	ground->set_position(Vector3());
	if (hands != Vector3()) {
		constexpr double DEPTH = 6.0;
		facing.y = 0.0;
		const Vector3 grab = world(hands), ahead = retarget.yaw.xform(facing).normalized();
		ledge->set_visible(true);
		ledge->set_mesh(box(Vector3(2.2, DEPTH, 2.0)));
		ledge->set_global_transform(Transform3D(Basis::looking_at(ahead, UP), grab + ahead - UP * (DEPTH * 0.5)));
		ground->set_position(Vector3(0.0, grab.y - DEPTH, 0.0));
	}
	bake();
}

// The clip as the climb plays it: its hang / grab / pull-up use their own settings, any other clip is anchored on its first frame with no tilt and no wall.
void LedgePlayerLab::bake() {
	baked.unref();
	if (!baked_retarget.has_roles() || !DirAccess::dir_exists_absolute(GALS_DIR)) {
		return;
	}
	const String file = files[index].trim_suffix(".bvh");
	const GalsClip *own = gals_clip(file);
	const GalsClip spec = own != nullptr ? *own : GalsClip{ "", 0, 0.0, 0.0, 1.0 };
	BvhBake settings;
	settings.track_prefix = "Skeleton3D";
	settings.wrist_height = GALS_WRIST;
	settings.wall_height = own != nullptr ? GALS_WRIST : 0.0;
	settings.anchor = spec.anchor;
	settings.looping = file.contains("idle") && !file.contains("_to_");
	settings.hands_in = gals_hands_in();
	settings.tilt_from = spec.tilt_from;
	settings.tilt_to = spec.tilt_to;
	settings.tilt_span = spec.tilt_span;
	baked = settings.bake(file, baked_retarget);
	UtilityFunctions::print("LEDGE_LAB baked ", file, " wall ", settings.wall_height, " tilt ", spec.tilt_from, " -> ", spec.tilt_to);
}

void LedgePlayerLab::draw() {
	const double at = moment();
	retarget.apply(clip, at);
	if (baked.is_valid()) { // (a rotation track per bone, and the hips' position)
		Skeleton3D *skeleton = baked_player->skeleton;
		const double when = baked->get_loop_mode() != Animation::LOOP_NONE ? Math::fposmod(at, (double)baked->get_length()) : MIN(at, (double)baked->get_length());
		for (int track = 0; track < baked->get_track_count(); track++) {
			const int bone = skeleton->find_bone(String(baked->track_get_path(track)).get_slice(":", 1));
			if (bone >= 0 && baked->track_get_type(track) == Animation::TYPE_ROTATION_3D) {
				skeleton->set_bone_pose_rotation(bone, baked->rotation_track_interpolate(track, when));
			} else if (bone >= 0 && baked->track_get_type(track) == Animation::TYPE_POSITION_3D) {
				skeleton->set_bone_pose_position(bone, baked->position_track_interpolate(track, when));
			}
		}
	}
	const std::vector<Transform3D> pose = clip.pose(at, true);
	const Vector3 raw_at = -row * SPREAD;
	lines->surface_set_color(Color(1.0, 0.85, 0.3));
	for (int joint = 0; joint < clip.names.size(); joint++) {
		if (clip.parents[joint] < 0 || !drawn(clip.names[joint])) {
			continue;
		}
		const Vector3 from = world(pose[clip.parents[joint]].origin), to = world(pose[joint].origin);
		line(from + raw_at, to + raw_at);
		if (stick) { // over the plain retarget too
			line(from, to);
		}
	}
	label->set_text(caption("  [S] stick over the retarget"));
}

void LedgePlayerLab::key(int64_t p_key) {
	stick = p_key == KEY_S ? !stick : stick;
}

void LedgePlayerLab::report() {
	Skeleton3D *skeleton = plain->skeleton;
	const Dictionary map = plain->body->_target_humanoid_map;
	const std::vector<Transform3D> source = clip.pose(moment(), true);
	const auto bone_of = [&](const char *p_role) { return skeleton->find_bone(String(map.get(p_role, ""))); };
	const auto model = [&](const char *p_role) { return skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(bone_of(p_role)).origin); };
	const auto wanted = [&](const char *p_joint) { return world(source[clip.joint(p_joint)].origin); };
	String text = vformat("LEDGE_LAB error t=%.2f", moment());
	const char *pairs[][2] = { { "Hips", "pelvis" }, { "Head", "heada" }, { "LeftHand", "l_wrist" }, { "RightHand", "r_wrist" }, { "LeftFoot", "l_ankle" }, { "RightFoot", "r_ankle" }, { "LeftLeg", "l_knee" }, { "LeftForeArm", "l_elbow" } };
	for (const auto &pair : pairs) {
		if (bone_of(pair[0]) < 0 || clip.joint(pair[1]) < 0) {
			continue;
		}
		text += vformat("  %s %.3f", pair[0], model(pair[0]).distance_to(wanted(pair[1])));
		if (String(pair[0]) == "Hips") {
			text += vformat(" (model %s clip %s)", model("Hips").snapped(Vector3(0.01, 0.01, 0.01)), wanted("pelvis").snapped(Vector3(0.01, 0.01, 0.01)));
		}
	}
	UtilityFunctions::print(text);
	const Vector3 thigh = model("LeftLeg") - model("LeftUpLeg"), clip_thigh = wanted("l_knee") - wanted("l_upper_leg");
	UtilityFunctions::print(vformat("LEDGE_LAB thigh: model %.3f m, clip %.3f m, %.2f deg apart; skeleton scale %s", thigh.length(), clip_thigh.length(), Math::rad_to_deg(thigh.angle_to(clip_thigh)), skeleton->get_global_basis().get_scale()));
}
