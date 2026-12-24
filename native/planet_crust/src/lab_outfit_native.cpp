// The outfit cloth harness, the outfit coverage viewer and the props viewer (lab_cloth_native.h).

#include "character_creator_native.h"
#include "lab_cloth_native.h"

#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
String value_of(String p_key) { // of a `key=value` argument
	p_key += "=";
	for (const String &argument : OS::get_singleton()->get_cmdline_user_args()) {
		if (argument.begins_with(p_key)) {
			return argument.trim_prefix(p_key);
		}
	}
	return String();
}

template <typename T>
T *below(Node *p_root, const String &p_name, const String &p_class) {
	const TypedArray<Node> found = p_root->find_children(p_name, p_class, true, false);
	return found.is_empty() ? nullptr : Object::cast_to<T>(found[0]);
}

bool compatible(const Skeleton3D *p_first, const Skeleton3D *p_second) {
	if (p_first->get_bone_count() != p_second->get_bone_count()) {
		return false;
	}
	double worst = 0.0;
	for (int bone = 0; bone < p_first->get_bone_count(); bone++) {
		if (p_first->get_bone_name(bone) != p_second->get_bone_name(bone)) {
			return false;
		}
		worst = MAX(worst, (double)p_first->get_bone_global_rest(bone).origin.distance_to(p_second->get_bone_global_rest(bone).origin));
	}
	UtilityFunctions::print("GPU_CLOTH_SKELETON_REST_ERROR:", worst);
	return true;
}

MeshInstance3D *body_collider(const MeshInstance3D *p_source, Skeleton3D *p_skeleton, Node *p_parent) {
	Ref<Skin> skin;
	skin.instantiate();
	for (int bone = 0; bone < p_skeleton->get_bone_count(); bone++) {
		skin->add_bind(bone, p_skeleton->get_bone_global_rest(bone).affine_inverse());
		skin->set_bind_name(bone, p_skeleton->get_bone_name(bone));
	}
	MeshInstance3D *collider = memnew(MeshInstance3D);
	collider->set_name("BodyClothCollider");
	collider->set_mesh(p_source->get_mesh());
	collider->set_visible(false);
	collider->set_skin(skin);
	p_parent->add_child(collider);
	collider->set_global_transform(p_source->get_global_transform());
	collider->set_skeleton_path(collider->get_path_to(p_skeleton));
	return collider;
}

// The mesh again with the cloth's free weight in the vertex colour's red: 0 above p_anchor_y, p_most below p_free_y.
void weight_cloth(MeshInstance3D *p_instance, double p_free_y, double p_anchor_y, double p_most) {
	const Ref<ArrayMesh> source = p_instance->get_mesh();
	Ref<ArrayMesh> rebuilt;
	rebuilt.instantiate();
	for (int i = 0; i < source->get_blend_shape_count(); i++) {
		rebuilt->add_blend_shape(source->get_blend_shape_name(i));
	}
	rebuilt->set_blend_shape_mode(source->get_blend_shape_mode());
	for (int surface = 0; surface < source->get_surface_count(); surface++) {
		Array arrays = source->surface_get_arrays(surface);
		const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
		PackedColorArray colors;
		for (const Vector3 &vertex : vertices) {
			colors.push_back(Color((1.0 - CLAMP(Math::inverse_lerp(p_free_y, p_anchor_y, (double)vertex.y), 0.0, 1.0)) * p_most, 0.0, 0.0, 1.0));
		}
		arrays[Mesh::ARRAY_COLOR] = colors;
		const uint64_t format = (uint64_t)source->surface_get_format(surface) | Mesh::ARRAY_FORMAT_COLOR;
		rebuilt->add_surface_from_arrays(source->surface_get_primitive_type(surface), arrays, source->surface_get_blend_shape_arrays(surface), Dictionary(), BitField<Mesh::ArrayFormat>(format));
		rebuilt->surface_set_material(surface, source->surface_get_material(surface));
		rebuilt->surface_set_name(surface, source->surface_get_name(surface));
	}
	p_instance->set_mesh(rebuilt);
}
} // namespace

// --- the outfit's cloth ---

void OutfitClothLab::_ready() {
	task = play();
}

LabTask OutfitClothLab::play() {
	const String capture = value_of("capture"), settle = value_of("settle_frames");
	creator = lab_scene<Node>("res://ui/character_creator.tscn");
	add_child(creator);
	co_await lab_process_frame(this);
	creator->call("_on_body_selected", 1);
	creator->call("_on_outfit_selected", 1);
	co_await lab_process_frames(this, 2);
	ready = setup();
	if (capture.is_empty() || !ready) {
		co_return;
	}
	co_await lab_process_frames(this, settle.is_valid_int() ? MAX((int)settle.to_int(), 1) : 120);
	const Error error = get_viewport()->get_texture()->get_image()->save_png(capture);
	if (error == OK) {
		UtilityFunctions::print("GPU_CLOTH_CAPTURE:", capture);
	} else {
		UtilityFunctions::push_error("Could not save GPU cloth capture: ", UtilityFunctions::error_string(error));
	}
	if (Node *solvers = creator->get_node_or_null("GPUClothSolvers")) {
		solvers->queue_free();
	}
	co_await lab_process_frames(this, 3);
	get_tree()->quit(error);
}

void OutfitClothLab::_process(double p_delta) {
	if (!ready) {
		return;
	}
	time += p_delta;
	for (Skeleton3D *skeleton : { body_skeleton, outfit_skeleton }) {
		skeleton->set_bone_pose_rotation(skeleton->find_bone("spine_01"), Quaternion(Vector3(0, 1, 0), Math::sin(time * 1.4) * 0.12));
		skeleton->advance(0.0);
	}
}

bool OutfitClothLab::setup() {
	CharacterCreator *maker = Object::cast_to<CharacterCreator>(creator);
	Node3D *body_root = maker->get_preview_body(), *outfit_root = maker->get_preview_outfit();
	MeshInstance3D *body = below<MeshInstance3D>(body_root, "SuperHero_Male", ""), *shirt = below<MeshInstance3D>(outfit_root, "Male_Peasant_Body", ""), *pants = below<MeshInstance3D>(outfit_root, "Male_Peasant_Legs", "");
	body_skeleton = below<Skeleton3D>(body_root, "*", "Skeleton3D");
	outfit_skeleton = below<Skeleton3D>(outfit_root, "*", "Skeleton3D");
	if (body == nullptr || shirt == nullptr || pants == nullptr || body_skeleton == nullptr || outfit_skeleton == nullptr) {
		UtilityFunctions::push_error("GPU cloth harness could not resolve the male body/outfit nodes");
		return false;
	}
	if (!compatible(body_skeleton, outfit_skeleton)) {
		UtilityFunctions::push_error("GPU cloth harness requires matching body and outfit skeletons");
		return false;
	}
	const uint64_t started = Time::get_singleton()->get_ticks_msec();
	const int64_t adjusted = maker->get_fit_editor()->auto_adjust(0.005);
	UtilityFunctions::print(vformat("OUTFIT_FIT_RESULT:%d:%dms", adjusted, Time::get_singleton()->get_ticks_msec() - started));
	if (value_of("debug") != "true") {
		creator->call("_on_outfit_debug_colors_toggled", false);
		maker->get_outfit_debug_colors()->set_pressed_no_signal(false);
	}
	if (value_of("cloth") != "false") {
		MeshInstance3D *collider = body_collider(body, outfit_skeleton, outfit_root);
		weight_cloth(shirt, 0.98, 1.20, 1.0);
		weight_cloth(pants, 0.86, 1.00, 0.08);
		add_solvers(shirt, pants, collider);
	}
	maker->set_face_focused(false);
	creator->set("_orbit_target", CharacterCreator::default_orbit_target());
	creator->set("_orbit_distance", CharacterCreator::default_orbit_distance());
	const String yaw = value_of("yaw_degrees");
	if (yaw.is_valid_float()) {
		creator->set("_orbit_yaw", Math::deg_to_rad(yaw.to_float()));
	}
	creator->call("_update_orbit_camera");
	UtilityFunctions::print("GPU_CLOTH_OUTFIT_READY");
	return true;
}

void OutfitClothLab::add_solvers(MeshInstance3D *p_shirt, MeshInstance3D *p_pants, MeshInstance3D *p_body) {
	Node3D *root = memnew(Node3D);
	root->set_name("GPUClothSolvers");
	const auto add = [&](const char *p_name, const MeshInstance3D *p_target, const char *p_peer) {
		GPUClothSolver *solver = memnew(GPUClothSolver);
		solver->set_name(p_name);
		solver->set_target_mesh(p_target->get_path());
		solver->set_skeleton(outfit_skeleton->get_path());
		solver->set_body_mesh(p_body->get_path());
		solver->set_peer_cloth_solvers(Array::make(NodePath(p_peer)));
		solver->set_solver_iterations(4);
		solver->set_substeps(2);
		solver->set_stiffness(0.9);
		solver->set_bend_stiffness(0.65);
		solver->set_damping(0.96);
		solver->set_max_travel_distance(0.035);
		solver->set_cloth_skin_offset(0.003);
		solver->set_body_collider_voxel_resolution(12);
		solver->set_body_collider_thickness(0.006);
		solver->set_peer_collider_voxel_resolution(8);
		solver->set_collider_friction(0.5);
		root->add_child(solver);
		return solver;
	};
	add("ShirtCloth", p_shirt, "../PantsCloth");
	GPUClothSolver *pants = add("PantsCloth", p_pants, "../ShirtCloth");
	pants->set_max_travel_distance(0.008);
	pants->set_stiffness(0.98);
	pants->set_bend_stiffness(0.9);
	creator->add_child(root);
}

// --- the outfit's coverage ---

void OutfitCoverageViewer::_ready() {
	camera = get_node<Camera3D>("Camera");
	build_column(-2.2, "FULL BODY", true, false);
	build_column(0.0, "CLOTHES ONLY", false, true);
	build_column(2.2, "FULL BODY + CLOTHES", true, true);
	update_camera();
}

void OutfitCoverageViewer::build_column(double p_x, const String &p_label, bool p_body, bool p_outfit) {
	const auto matte = [](const Color &p_color) {
		const Ref<StandardMaterial3D> material = lab_paint(p_color);
		material->set_roughness(0.9);
		return material;
	};
	Node3D *column = memnew(Node3D);
	column->set_position(Vector3(p_x, 0.0, 0.0));
	get_node<Node3D>("Models")->add_child(column);
	if (p_body) {
		Node3D *body = lab_scene<Node3D>("res://assets/models/imported_characters/8bcc06df-6c6e-42f0-b2c1-5f37ccf2b28b/Superhero_Male_FullBody.gltf");
		column->add_child(body);
		below<MeshInstance3D>(body, "SuperHero_Male", "")->set_material_override(matte(Color(0.9, 0.04, 0.04)));
	}
	if (p_outfit) {
		Node3D *outfit = lab_scene<Node3D>("res://assets/models/modular_outfits_fantasy/Male_Peasant.gltf");
		column->add_child(outfit);
		Ref<ShaderMaterial> hidden;
		hidden.instantiate();
		hidden->set_shader(lab_load<Shader>("res://shaders/discard_surface.gdshader"));
		const Ref<Material> clothes = matte(Color(0.03, 0.18, 0.95));
		const TypedArray<Node> meshes = outfit->find_children("*", "MeshInstance3D", true, false);
		for (int64_t i = 0; i < meshes.size(); i++) {
			MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(meshes[i]);
			for (int surface = 0; surface < instance->get_mesh()->get_surface_count(); surface++) {
				const Ref<Material> source = instance->get_mesh()->surface_get_material(surface);
				const String name = source.is_valid() ? source->get_name().to_lower() : String();
				const bool skin = name.contains("regular_male") || name.contains("regular_female");
				instance->set_surface_override_material(surface, skin ? Ref<Material>(hidden) : clothes);
			}
		}
	}
	Label3D *label = memnew(Label3D);
	label->set_text(p_label);
	label->set_position(Vector3(0.0, 2.25, 0.0));
	label->set_font_size(34);
	label->set_outline_size(8);
	label->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
	column->add_child(label);
}

void OutfitCoverageViewer::_unhandled_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	if (button.is_valid()) {
		const MouseButton index = button->get_button_index();
		if (index == MOUSE_BUTTON_LEFT) {
			turning = button->is_pressed();
		} else if (button->is_pressed() && (index == MOUSE_BUTTON_WHEEL_UP || index == MOUSE_BUTTON_WHEEL_DOWN)) {
			distance = CLAMP(distance + (index == MOUSE_BUTTON_WHEEL_UP ? -0.6 : 0.6), 4.0, 14.0);
			update_camera();
		}
	} else if (motion.is_valid() && turning) {
		yaw -= motion->get_relative().x * 0.008;
		pitch = CLAMP(pitch + motion->get_relative().y * 0.008, -Math::deg_to_rad(55.0), Math::deg_to_rad(55.0));
		update_camera();
	}
}

void OutfitCoverageViewer::update_camera() {
	const Vector3 middle(0.0, 1.1, 0.0);
	camera->look_at_from_position(middle + Vector3(Math::sin(yaw) * Math::cos(pitch), Math::sin(pitch), Math::cos(yaw) * Math::cos(pitch)) * distance, middle);
}

// --- the props ---

void ItemPropsViewer::_ready() {
	task = play();
}

LabTask ItemPropsViewer::play() {
	lab_sky(this, Color(0.55, 0.57, 0.6), Color(0.7, 0.7, 0.72));
	lab_sun(this, Vector3(-50.0, 35.0, 0.0));
	double x = -0.45;
	for (const char *name : { "apple", "medikit", "stone", "metal_bar" }) {
		Node3D *model = lab_scene<Node3D>(vformat("res://assets/models/items/%s.glb", name));
		add_child(model);
		model->set_position(Vector3(x, 0.0, 0.0));
		model->set_rotation_degrees(String(name) == "metal_bar" ? Vector3(0.0, 0.0, 60.0) : Vector3(25.0, 20.0, 0.0));
		x += 0.3;
	}
	Camera3D *camera = memnew(Camera3D);
	add_child(camera);
	camera->look_at_from_position(Vector3(0.1, 0.2, 0.8), Vector3(0.05, 0.0, 0.0));
	camera->set_fov(55.0);
	camera->make_current();
	co_await lab_process_frames(this, 6);
	lab_picture(this, lab_argument("--out", "E:/Temp/claude/items_preview.png"));
	get_tree()->quit();
}
