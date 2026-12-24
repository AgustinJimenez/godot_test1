#include "lab_human_rig_native.h"

#include "cloth_setup_native.h"
#include "human_brows_native.h"
#include "human_eyes_native.h"
#include "human_hair_native.h"
#include "humanoid_retargeter_native.h"
#include "lab_human_tools_native.h"
#include "player_body_native.h"
#include "rig_map_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace {

const char *const HEAD = "mixamorig_Head";
const char *const PREFIX = "mixamorig_";

Ref<ShaderMaterial> material_of(const String &p_shader) {
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(lab_load<Shader>(p_shader));
	return material;
}

Vector3 mirrored(const Array &p_point, double p_side) { return Vector3(p_side * (double)p_point[0], (double)p_point[1], (double)p_point[2]); }

} // namespace

void HumanRigLab::_ready() {
	const double capture_default = lab_flag("--cloth") ? 150 : 12;
	capture_path = lab_argument("--capture", capture_path);
	gender = lab_argument("--gender", gender);
	height = lab_argument("--height", "0").to_float();
	weight = lab_argument("--weight", "0").to_float();
	muscle = lab_argument("--muscle", "0").to_float();
	pose = lab_argument("--pose", pose);
	ual = lab_argument("--ual");
	walk_time = lab_argument("--time", "0.4").to_float();
	yaw = Math::deg_to_rad(lab_argument("--yaw", "0").to_float());
	distance = lab_argument("--distance", String::num(distance)).to_float();
	bones_shown = lab_flag("--bones");
	face = lab_flag("--face");
	cloth = cloth || lab_flag("--cloth");
	capture_frame = lab_argument("--capture-frame", String::num(capture_default)).to_int();
	clothes = lab_argument("--clothes", clothes).to_lower();
	sweep = Math::deg_to_rad(lab_argument("--sweep", "0").to_float());
	overlap = lab_flag("--cloth-overlap");
	dump = lab_flag("--cloth-dump");
	gpu_time = lab_flag("--gpu-time");
	Ref<Environment> air;
	air.instantiate();
	air->set_background(Environment::BG_COLOR);
	air->set_bg_color(Color(0.62, 0.65, 0.74));
	air->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	air->set_ambient_light_color(Color(0.7, 0.72, 0.8));
	air->set_ambient_light_energy(0.6);
	WorldEnvironment *environment = memnew(WorldEnvironment);
	environment->set_environment(air);
	add_child(environment);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-40, -35, 0));
	add_child(sun);
	sun_dir = sun->get_transform().basis.get_column(2).normalized(); // (toward the sun: the clothes' close-up weave shadows)
	camera = memnew(Camera3D);
	add_child(camera);
	lines = memnew(MeshInstance3D);
	add_child(lines);
	CanvasLayer *canvas = memnew(CanvasLayer);
	label = memnew(Label);
	label->set_position(Vector2(12, 8));
	canvas->add_child(label);
	add_child(canvas);
	build();
}

void HumanRigLab::build() {
	if (human != nullptr) {
		human->queue_free();
		player = nullptr; // (it lives in the old scene)
	}
	const String base = vformat("res://assets/models/humans/%s_", gender.to_lower());
	human = lab_scene<Node3D>(base + String("rigged.glb"));
	add_child(human);
	skeleton = lab_first<Skeleton3D>(human);
	mesh = lab_first<MeshInstance3D>(human);
	Ref<StandardMaterial3D> skin;
	skin.instantiate();
	skin->set_albedo(Color(0.86, 0.62, 0.5));
	skin->set_roughness(0.6);
	mesh->set_material_override(skin);
	// underwear, clothes, eyes, brows, lashes and hair: skinned to the same skeleton (the clothes with the body's weights, the rest rigidly on the head)
	accessories.clear();
	dress();
	add_face();
	Dictionary style = HumanHair::default_params_for(gender);
	style["side_trim"] = 0.55;
	style["length"] = 0.07;
	style["fringe"] = 0.35;
	style["gravity"] = 0.7;
	style["parting"] = 0.2;
	MeshInstance3D *hair = memnew(MeshInstance3D);
	hair->set_mesh(HumanHair::build(mesh->get_mesh(), style));
	hair->set_material_override(material_of("res://shaders/human_hair.gdshader"));
	skeleton->add_child(hair);
	accessories.push_back(hair);
	HumanRig::attach_rigid(hair, skeleton, HEAD);
	Array skinned = Array::make(mesh);
	for (MeshInstance3D *piece : accessories) {
		skinned.append(piece);
	}
	rig.instantiate();
	if (!rig->setup(skeleton, skinned, HumanRig::load_data(base + String("rig.json")))) {
		UtilityFunctions::push_error("HumanRig.setup failed");
	}
	apply();
	if (cloth && !garment_pieces.is_empty()) {
		add_cloth();
	}
}

// The underwear, and the outfit's garments over it, skinned with the body's weights (task 103 simulates them as cloth).
void HumanRigLab::dress() {
	const String base = vformat("res://assets/models/humans/%s_", gender.to_lower());
	MeshInstance3D *underwear = lab_take_mesh(base + String("underwear.glb"));
	underwear->set_material_override(material_of("res://shaders/human_underwear_fabric.gdshader"));
	accessories.push_back(underwear);
	HumanRig::attach_skinned(underwear, mesh, skeleton);
	garments = Array();
	garment_pieces = Array();
	const Dictionary outfit = clothes == "underwear" ? Dictionary() : ClothSetup::load_outfit(clothes);
	const Array wanted = outfit.get("garments", Array());
	const auto path_of = [&](const Dictionary &p_garment) { return base + vformat("%s_%s.glb", outfit["name"], p_garment["name"]); };
	for (int64_t i = 0; i < wanted.size(); i++) {
		if (!ResourceLoader::get_singleton()->exists(path_of(wanted[i]))) {
			UtilityFunctions::push_warning(vformat("Clothes: %s is not built (tools/blender/build_outfit.py): the underwear instead", path_of(wanted[i])));
			return;
		}
	}
	if (wanted.is_empty()) {
		return;
	}
	underwear->set_visible(false);
	const Dictionary looks = ClothSetup::materials(), colours = outfit.get("colours", Dictionary());
	Array materials;
	for (int64_t i = 0; i < wanted.size(); i++) {
		const Dictionary garment = wanted[i];
		const Ref<ShaderMaterial> material = material_of(ClothSetup::shader_path(garment));
		const Dictionary look = Dictionary(looks.get(garment.get("material", "linen"), Dictionary())).get("look", Dictionary());
		const Array keys = look.keys();
		for (int64_t k = 0; k < keys.size(); k++) {
			material->set_shader_parameter(keys[k], (double)look[keys[k]]);
		}
		const Array colour = Dictionary(colours.get(garment["name"], Dictionary())).get(gender.to_lower(), Array::make(0.6, 0.55, 0.45));
		material->set_shader_parameter("cloth_color", Color((double)colour[0], (double)colour[1], (double)colour[2]));
		material->set_shader_parameter("imperfection", 0.3);
		material->set_shader_parameter("sun_dir_world", sun_dir);
		MeshInstance3D *piece = lab_take_mesh(path_of(garment));
		piece->set_material_override(material);
		accessories.push_back(piece);
		HumanRig::attach_skinned(piece, mesh, skeleton);
		garments.append(garment);
		garment_pieces.append(piece);
		materials.append(material);
	}
	human->set_position(Vector3(0.0, ClothSetup::footwear_lift(garments), 0.0)); // (in shoes, standing on their soles)
	ClothSetup::apply_covered(garments, garment_pieces, materials);
}

// The eyes, and the brows and lashes grown by HumanBrows on this body (task 105): rigid on the head bone. The hairs carry the body's blend shapes.
void HumanRigLab::add_face() {
	const auto attach = [this](const Ref<Mesh> &p_mesh, const Ref<Material> &p_material) {
		MeshInstance3D *piece = memnew(MeshInstance3D);
		piece->set_mesh(p_mesh);
		piece->set_material_override(p_material);
		accessories.push_back(piece);
		HumanRig::attach_rigid(piece, skeleton, HEAD);
		return piece;
	};
	const MeshInstance3D *eyeballs = attach(HumanEyes::build_for(gender), material_of("res://shaders/human_eye.gdshader"));
	const PackedVector3Array eyes = lab_eye_centres(eyeballs->get_mesh());
	const Ref<HumanHairBody> body = HumanHair::prepare(mesh->get_mesh());
	Dictionary brows = HumanBrows::default_params_for(gender);
	brows["eyes"] = eyes;
	brows["style"] = "thick_arched";
	Dictionary lashes;
	lashes["eyes"] = eyes;
	lashes["seed"] = 1;
	const String rows_path = vformat("res://assets/models/humans/%s_lash_rows.json", gender.to_lower());
	if (FileAccess::file_exists(rows_path)) {
		const Array rows = Dictionary(JSON::parse_string(FileAccess::get_file_as_string(rows_path)))["rows"];
		for (double side : { 1.0, -1.0 }) {
			Array bound;
			for (int64_t i = 0; i < rows.size(); i++) {
				const Array row = rows[i];
				PackedVector3Array points;
				for (int64_t k = 0; k < row.size(); k++) {
					points.push_back(mirrored(row[k], side));
				}
				bound.append(HumanBrows::bind_points(body, points));
			}
			lashes[side > 0.0 ? "rows_plus" : "rows_minus"] = bound;
		}
	}
	for (bool lash : { false, true }) {
		const Dictionary built = lash ? HumanBrows::build_lashes(body, lashes) : HumanBrows::build_arrays(body, brows);
		if (!built.has("arrays")) {
			continue;
		}
		const Ref<ShaderMaterial> material = material_of("res://shaders/human_face_hair.gdshader");
		if (lash) {
			material->set_shader_parameter("is_lash", true);
		}
		attach(HumanHair::make_mesh(built), material);
	}
}

// The outfit's garments as cloth (task 103): one GPU solver per garment, the cloth weight from the vertex colour's blue (build_outfit.py: 0 held to the
// skinned body, 1 free), the body as a collider, the garments colliding with each other. The solver draws the garment with our clothes material
// (human_clothes.gdshader reads its simulated positions). The shoes follow the skeleton.
void HumanRigLab::add_cloth() {
	if (cloth_root != nullptr) {
		cloth_root->queue_free();
	}
	cloth_root = memnew(Node3D);
	cloth_root->set_name("Cloth");
	add_child(cloth_root);
	Array solvers;
	for (int64_t i = 0; i < garments.size(); i++) {
		const Dictionary garment = garments[i];
		if (!ClothSetup::is_simulated(garment)) {
			continue;
		}
		MeshInstance3D *piece = Object::cast_to<MeshInstance3D>((Object *)garment_pieces[i]);
		GPUClothSolver *solver = memnew(GPUClothSolver);
		solver->set_name(String(garment["name"]) + "Cloth");
		solver->set_target_mesh(piece->get_path());
		solver->set_skeleton(skeleton->get_path());
		solver->set_body_mesh(mesh->get_path());
		ClothSetup::configure(solver, garment);
		solver->set_cloth_material(piece->get_material_override());
		piece->set_material_override(Ref<Material>()); // (the solver puts its copy of the material on the mesh's surface: an override would draw over it)
		if (!lab_argument("--cloth-iterations").is_empty()) {
			solver->set_solver_iterations(lab_argument("--cloth-iterations").to_int());
		}
		if (!lab_argument("--cloth-substeps").is_empty()) {
			solver->set_substeps(lab_argument("--cloth-substeps").to_int());
		}
		if (!lab_argument("--cloth-travel").is_empty()) {
			solver->set_max_travel_distance(lab_argument("--cloth-travel").to_float());
		}
		if (lab_argument("--cloth-collider") == "none") {
			solver->set_auto_collider_lod(0);
			solver->set_body_collider_voxel_resolution(0);
		}
		solver->set_peer_collider_voxel_resolution(lab_argument("--cloth-peer-res", "8").to_int());
		solvers.append(solver);
	}
	if (lab_argument("--cloth-peers") != "off") {
		ClothSetup::connect_peers(solvers);
	}
	for (int64_t i = 0; i < solvers.size(); i++) {
		cloth_root->add_child(Object::cast_to<Node>((Object *)solvers[i]));
	}
}

// (--cloth-dump, on the render thread) the simulated particles that sit furthest from their rest place
void HumanRigLab::dump_cloth() {
	struct Moved {
		double far;
		Vector3 rest, move;
	};
	const auto further = [](const Moved &a, const Moved &b) { return a.far > b.far; };
	for (int i = 0; i < cloth_root->get_child_count(); i++) {
		const GPUClothSolver *solver = Object::cast_to<GPUClothSolver>(cloth_root->get_child(i));
		const PackedFloat32Array now = lab_cloth_buffer(solver, solver->peek_positions_buffer());
		const PackedVector3Array rest = solver->peek_welded_positions();
		std::vector<Moved> rows;
		double mean = 0.0;
		for (int64_t k = 0; k < rest.size(); k++) {
			const Vector3 move = lab_vec4(now, k) - rest[k];
			rows.push_back({ move.length(), rest[k], move });
			mean += rows.back().far / rest.size();
		}
		std::stable_sort(rows.begin(), rows.end(), further);
		UtilityFunctions::print("CLOTH_DUMP ", solver->get_name(), " particles ", rest.size(), " mean move ", mean);
		for (size_t k = 0; k < MIN((size_t)12, rows.size()); k++) {
			UtilityFunctions::print("CLOTH_DUMP   ", vformat("%.4f", rows[k].far), " rest ", rows[k].rest, " move ", rows[k].move);
		}
		for (const Vector3 &centre : { Vector3(0.063, 1.273, 0.168), Vector3(-0.063, 1.273, 0.168), Vector3(0.0, 1.05, 0.13) }) {
			Array largest;
			int count = 0;
			for (const Moved &row : rows) { // (furthest first)
				if (row.rest.distance_to(centre) < 0.03 && count++ < 4) {
					largest.append(Array::make(row.rest, row.move));
				}
			}
			UtilityFunctions::print("CLOTH_DUMP near ", centre, " count ", count, " largest ", largest);
		}
	}
}

// The clothes' joints (the wear at the elbows and the knees, the bend wrinkles): where each joint is and the limb's direction in the rest shape (the cloth's
// pattern lies on it), and how bent it is now, every frame.
void HumanRigLab::update_cloth_joints() {
	static const char *const LIMBS[][5] = { { "elbow", "l", "LeftArm", "LeftForeArm", "LeftHand" }, { "elbow", "r", "RightArm", "RightForeArm", "RightHand" },
		{ "knee", "l", "LeftUpLeg", "LeftLeg", "LeftFoot" }, { "knee", "r", "RightUpLeg", "RightLeg", "RightFoot" } };
	if (garment_pieces.is_empty() || skeleton == nullptr) {
		return;
	}
	std::vector<Ref<ShaderMaterial>> materials;
	for (int i = 0; cloth_root != nullptr && i < cloth_root->get_child_count(); i++) {
		const GPUClothSolver *solver = Object::cast_to<GPUClothSolver>(cloth_root->get_child(i));
		if (solver != nullptr && solver->peek_surf_mat().is_valid()) {
			materials.push_back(solver->peek_surf_mat());
		}
	}
	for (int64_t i = 0; i < garment_pieces.size(); i++) {
		const Ref<ShaderMaterial> material = Object::cast_to<MeshInstance3D>((Object *)garment_pieces[i])->get_material_override();
		if (material.is_valid()) {
			materials.push_back(material);
		}
	}
	const auto set = [&materials](const String &p_name, const Variant &p_value) {
		for (const Ref<ShaderMaterial> &material : materials) {
			material->set_shader_parameter(p_name, p_value);
		}
	};
	set("has_joints", true);
	for (const auto &limb : LIMBS) {
		Vector3 rest[3], now[3];
		bool whole = true;
		for (int k = 0; k < 3 && whole; k++) {
			const int bone = skeleton->find_bone(String(PREFIX) + limb[2 + k]);
			whole = bone >= 0;
			if (whole) {
				rest[k] = skeleton->get_bone_global_rest(bone).origin;
				now[k] = skeleton->get_bone_global_pose(bone).origin;
			}
		}
		if (whole) {
			set(vformat("%s_%s", limb[0], limb[1]), rest[1]);
			set(vformat("%s_axis_%s", limb[0], limb[1]), ClothSetup::limb_bend(rest[0], rest[1], rest[2])[0]);
			set(vformat("%s_bend_%s", limb[0], limb[1]), ClothSetup::limb_bend(now[0], now[1], now[2])[1]);
		}
	}
}

void HumanRigLab::apply() {
	const Dictionary weights = HumanRig::shape_weights(height, weight, muscle);
	const Array shapes = weights.keys();
	for (int64_t i = 0; i < shapes.size(); i++) {
		const String property = "blend_shapes/" + String(shapes[i]);
		mesh->set(property, (double)weights[shapes[i]]);
		for (MeshInstance3D *piece : accessories) {
			piece->set(property, (double)weights[shapes[i]]);
		}
	}
	rig->apply(weights);
	pose_body();
	const double top = rig->bone_origin(HEAD).y;
	label->set_text(vformat("%s  height %+.1f weight %+.1f muscle %+.1f  head bone at %.2f m  pose %s   (1 rest, 2 arms up, 3 squat, 4 walk, B bones, G gender, Up/Down height)", gender, height, weight, muscle, top, pose));
	Vector3 centre(0.0, top * 0.5, 0.0);
	if (face) { // the head and the top of the shoulders (the head bone is at the base of the head)
		centre.y = top + 0.11;
		camera->set_fov(32.0);
	}
	camera->set_position(centre + Vector3(Math::sin(yaw) * distance, face ? 0.0 : 0.2, Math::cos(yaw) * distance));
	camera->look_at(centre);
}

void HumanRigLab::play_clip(const Ref<Animation> &p_clip) {
	p_clip->set_loop_mode(Animation::LOOP_LINEAR);
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("walk", p_clip);
	player = memnew(AnimationPlayer);
	player->add_animation_library("", library);
	skeleton->get_parent()->add_child(player); // (its paths are "<skeleton name>:<bone>", read from the skeleton's parent)
	player->set_root_node(NodePath(".."));
	player->play("walk");
}

// Retargeted onto the skeleton as it is NOW (the proportions follow the height), so it is made again whenever a slider moves.
void HumanRigLab::play_walk() {
	Node *source = lab_scene("res://assets/models/action_adventure_pack/walking.fbx"); // (a Mixamo clip: the same bone names as this skeleton)
	Skeleton3D *from = lab_first<Skeleton3D>(source);
	const Ref<HumanoidBoneMapConfig> config = HumanoidRetargeter::build_bone_map_config(HumanoidRetargeter::prefix_role_map(from, PREFIX), HumanoidRigMap::full_map_from_prefix(skeleton, PREFIX));
	const Ref<Animation> clip = HumanoidRetargeter::retarget_clip(from, source->get_node<AnimationPlayer>("AnimationPlayer")->get_animation("mixamo_com"), skeleton, config, false);
	HumanoidRetargeter::make_clip_in_place(clip);
	memdelete(source);
	play_clip(clip);
	if (!capture_path.is_empty() && !cloth) {
		player->pause();
		player->seek(walk_time, true);
	}
}

void HumanRigLab::play_ual() {
	Node *source = lab_scene(PlayerBody::ual_path());
	const AnimationPlayer *clips = lab_first<AnimationPlayer>(source);
	Ref<Animation> found;
	const TypedArray<StringName> libraries = clips->get_animation_library_list();
	for (int64_t i = 0; i < libraries.size(); i++) {
		const Ref<AnimationLibrary> library = clips->get_animation_library(libraries[i]);
		if (library->has_animation(ual)) {
			found = library->get_animation(ual);
		}
	}
	const Ref<HumanoidBoneMapConfig> config = HumanoidRetargeter::build_bone_map_config(PlayerBody::bone_map(), HumanoidRigMap::full_map_from_prefix(skeleton, PREFIX));
	const Ref<Animation> clip = HumanoidRetargeter::retarget_clip(lab_first<Skeleton3D>(source), found, skeleton, config, false);
	memdelete(source);
	play_clip(clip);
}

void HumanRigLab::pose_body() {
	if (player != nullptr) {
		player->queue_free();
		player = nullptr;
	}
	if (!ual.is_empty()) {
		play_ual();
		return;
	}
	if (pose == "walk") {
		play_walk();
		return;
	}
	skeleton->reset_bone_poses();
	const auto turn = [this](const char *p_bone, const Vector3 &p_axis, double p_angle) {
		const int bone = skeleton->find_bone(String(PREFIX) + p_bone);
		if (bone >= 0) {
			skeleton->set_bone_pose_rotation(bone, skeleton->get_bone_rest(bone).basis.get_rotation_quaternion() * Quaternion(p_axis, p_angle));
		}
	};
	if (pose == "armsup") {
		turn("LeftArm", Vector3(0, 0, 1), 1.35);
		turn("RightArm", Vector3(0, 0, 1), -1.35);
	} else if (pose == "squat") {
		turn("LeftUpLeg", Vector3(1, 0, 0), -1.4);
		turn("RightUpLeg", Vector3(1, 0, 0), -1.4);
		turn("LeftLeg", Vector3(1, 0, 0), 2.2);
		turn("RightLeg", Vector3(1, 0, 0), 2.2);
	}
}

void HumanRigLab::draw_bones() {
	if (!bones_shown) {
		lines->set_mesh(Ref<Mesh>());
		return;
	}
	Ref<ImmediateMesh> drawn;
	drawn.instantiate();
	drawn->surface_begin(Mesh::PRIMITIVE_LINES);
	for (int bone = 0; bone < skeleton->get_bone_count(); bone++) {
		const int parent = skeleton->get_bone_parent(bone);
		if (parent >= 0) {
			drawn->surface_add_vertex(skeleton->get_bone_global_pose(parent).origin);
			drawn->surface_add_vertex(skeleton->get_bone_global_pose(bone).origin);
		}
	}
	drawn->surface_end();
	if (lines->get_material_override().is_null()) {
		Ref<StandardMaterial3D> red;
		red.instantiate();
		red->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
		red->set_albedo(Color(1.0, 0.1, 0.1));
		red->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
		lines->set_material_override(red);
	}
	lines->set_mesh(drawn);
}

void HumanRigLab::_process(double p_delta) {
	draw_bones();
	update_cloth_joints();
	const uint64_t frame = Engine::get_singleton()->get_process_frames();
	if (overlap && frame % 10 == 0 && frame >= 60 && cloth_root != nullptr) {
		Array solvers = cloth_root->get_children();
		RenderingServer::get_singleton()->call_on_render_thread(callable_mp_static(&lab_cloth_overlap::measure_layers).bind(solvers));
	}
	if (dump && frame == 80 && cloth_root != nullptr) {
		RenderingServer::get_singleton()->call_on_render_thread(callable_mp(this, &HumanRigLab::dump_cloth));
	}
	if (gpu_time) {
		// what the cloth costs (task 103): the viewport's measured GPU time leaves the solver's compute passes out, so the whole frame, uncapped, is the honest number
		Engine *engine = Engine::get_singleton();
		if (frame == 1) {
			DisplayServer::get_singleton()->window_set_vsync_mode(DisplayServer::VSYNC_DISABLED);
			engine->set_max_fps(0);
		}
		if (frame % 120 == 0) {
			const double fps = engine->get_frames_per_second();
			UtilityFunctions::print(vformat("RIG_LAB_FPS %.0f (%.2f ms a frame, process %.2f ms)", fps, 1000.0 / MAX(fps, 1.0), Performance::get_singleton()->get_monitor(Performance::TIME_PROCESS) * 1000.0));
		}
	}
	if (sweep > 0.0) { // (the body turns back and forth, not the camera: the cloth swings with it)
		clock += p_delta;
		body_turn = sweep * Math::sin(clock * 2.2);
		human->set_rotation(Vector3(0.0, body_turn, 0.0));
	}
	if (!capture_path.is_empty() && ++frames == capture_frame) {
		get_viewport()->get_texture()->get_image()->save_png(capture_path);
		UtilityFunctions::print("HUMAN_RIG_LAB ", label->get_text());
		get_tree()->quit();
	}
}

void HumanRigLab::_unhandled_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseMotion> motion = p_event;
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventKey> key = p_event;
	if (motion.is_valid() && motion->get_button_mask().has_flag(MOUSE_BUTTON_MASK_LEFT)) {
		// the drag turns the BODY (the camera stays): the simulated cloth swings with a real turn (turning the camera moved nothing it could feel)
		body_turn += motion->get_relative().x * 0.01;
		human->set_rotation(Vector3(0.0, body_turn, 0.0));
	} else if (button.is_valid() && button->is_pressed()) {
		if (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP) {
			distance = MAX(1.0, distance * 0.9);
			apply();
		} else if (button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
			distance = MIN(10.0, distance / 0.9);
			apply();
		}
	} else if (key.is_valid() && key->is_pressed() && !key->is_echo()) {
		switch (key->get_keycode()) {
			case KEY_1:
				pose = "rest";
				break;
			case KEY_2:
				pose = "armsup";
				break;
			case KEY_3:
				pose = "squat";
				break;
			case KEY_4:
				pose = "walk";
				break;
			case KEY_B:
				bones_shown = !bones_shown;
				break;
			case KEY_G:
				gender = gender == "Male" ? "Female" : "Male";
				build();
				return;
			case KEY_UP:
				height = MIN(height + 0.25, 1.0);
				break;
			case KEY_DOWN:
				height = MAX(height - 0.25, -1.0);
				break;
			default:
				break;
		}
		apply();
	}
}
