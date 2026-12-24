#include "lab_cloth_native.h"

#include "cloth_setup_native.h"

#include <godot_cpp/classes/animatable_body3d.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/capsule_mesh.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/physics_server3d.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace {
constexpr int GRID_COLUMNS = 28, GRID_ROWS = 34, TUBE_SEGMENTS = 28, TUBE_ROWS = 30;
constexpr double CURTAIN_WIDTH = 0.7, CURTAIN_HEIGHT = 0.8, ROD_RADIUS = 0.05, ROD_LENGTH = CURTAIN_WIDTH * 0.9;
constexpr double TUBE_RADIUS = 0.12, TUBE_HEIGHT = 0.62, LIMB_RADIUS = 0.07, LIMB_LENGTH = 0.6;
constexpr double LIFT = 0.2; // how far the curtain's skinned shape rises over the rod when it passes
constexpr double CLIP_DEPTH = 0.002; // a particle this far inside the cylinder counts as clipping
constexpr double SHIRT_TRAVEL = 0.05; // (HumanAvatar's)
const Color CLOTH_COLOR(0.78, 0.68, 0.48);
const char *COLLIDER_NAMES[] = { "primitive capsule", "triangle mesh", "sphere cloud", "free capsule (new)", "SoftBody3D (Jolt)" };
enum Collider { CAPSULE, TRIANGLES, SPHERES, FREE, SOFT_BODY };
const char *SWATCH_NAMES[] = { "curtain (sliders)", "tube (sliders)", "tube (game shirt)" };

struct SliderRange {
	const char *name;
	double low, high, step, value;
};
const SliderRange SLIDERS[] = {
	{ "stiffness", 0.0, 1.0, 0.01, 0.9 }, { "bend_stiffness", 0.0, 1.0, 0.01, 0.6 }, { "damping", 0.9, 1.0, 0.001, 0.985 }, { "max_travel", 0.0, 0.2, 0.005, 0.05 }, { "inertia", 0.0, 3.0, 0.05, 1.0 },
	{ "iterations", 1.0, 16.0, 1.0, 4.0 }, { "substeps", 1.0, 8.0, 1.0, 2.0 }, { "pinned_rows", 1.0, 5.0, 1.0, 1.0 }, { "push_depth", 0.0, 1.0, 0.01, 1.0 }, { "swing_degrees", 0.0, 70.0, 1.0, 35.0 },
	{ "period", 0.4, 3.0, 0.05, 1.0 }, { "collider", 0.0, 4.0, 1.0, 3.0 }, { "rod_height", 0.5, 1.1, 0.01, 0.7 }, { "thickness", 0.002, 0.04, 0.002, 0.026 }
};

// --- meshes (the free weight is the vertex colour's blue: 0 pinned, 1 free) ---

// A sheet of p_columns x p_rows cells. `point(across, down)` (0 to 1) gives a vertex and its normal, `follow(row, y)` how much it rides on bone 1.
template <typename P, typename F>
Ref<ArrayMesh> sheet(int p_columns, int p_rows, int p_pinned_rows, P p_point, F p_follow, bool p_skinned) {
	PackedVector3Array vertices, normals;
	PackedVector2Array uvs;
	PackedColorArray colors;
	PackedInt32Array indices, bones;
	PackedFloat32Array weights;
	for (int row = 0; row <= p_rows; row++) {
		for (int column = 0; column <= p_columns; column++) {
			const double across = (double)column / p_columns, down = (double)row / p_rows;
			Vector3 normal;
			const Vector3 vertex = p_point(across, down, normal);
			vertices.push_back(vertex);
			normals.push_back(normal);
			uvs.push_back(Vector2(across, down));
			colors.push_back(Color(0.0, 0.0, row < p_pinned_rows ? 0.0 : 1.0, 1.0));
			const double follow = p_skinned ? p_follow(row, vertex.y) : 0.0;
			for (int i = 0; i < 4; i++) {
				bones.push_back(i == 1 ? 1 : 0);
				weights.push_back(i == 0 ? 1.0 - follow : (i == 1 ? follow : 0.0));
			}
			if (row < p_rows && column < p_columns) {
				const int a = row * (p_columns + 1) + column, below = a + p_columns + 1;
				for (const int index : { a, a + 1, below, a + 1, below + 1, below }) {
					indices.push_back(index);
				}
			}
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_COLOR] = colors;
	arrays[Mesh::ARRAY_INDEX] = indices;
	if (p_skinned) {
		arrays[Mesh::ARRAY_BONES] = bones;
		arrays[Mesh::ARRAY_WEIGHTS] = weights;
	}
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	return mesh;
}

// The curtain; with a skin, the bone that rides in front of the rod drives the skinned shape near it (at p_rod_y), so the solver's side test keeps the cloth in front of it.
Ref<ArrayMesh> curtain(int p_pinned_rows, bool p_skinned, double p_rod_y = 0.0) {
	return sheet(
			GRID_COLUMNS, GRID_ROWS, p_pinned_rows,
			[](double p_across, double p_down, Vector3 &r_normal) {
				r_normal = Vector3(0, 0, 1);
				return Vector3((p_across - 0.5) * CURTAIN_WIDTH, -p_down * CURTAIN_HEIGHT, 0.0);
			},
			[=](int p_row, double p_y) { return p_row < p_pinned_rows ? 0.0 : CLAMP(1.0 - Math::abs(p_y - p_rod_y) / 0.3, 0.0, 1.0); }, p_skinned);
}

// The tube, skinned as the game's garments: its rest shape follows the limb's bone (what the travel limit is measured from), the pinned ring stays on the root.
Ref<ArrayMesh> tube(int p_pinned_rows) {
	return sheet(
			TUBE_SEGMENTS, TUBE_ROWS, p_pinned_rows,
			[](double p_across, double p_down, Vector3 &r_normal) {
				r_normal = Vector3(Math::sin(p_across * Math_TAU), 0.0, Math::cos(p_across * Math_TAU));
				return r_normal * TUBE_RADIUS - Vector3(0.0, p_down * TUBE_HEIGHT, 0.0);
			},
			[=](int p_row, double) { return CLAMP((p_row - p_pinned_rows + 1) / 6.0, 0.0, 1.0); }, true);
}

Ref<CapsuleMesh> capsule_mesh(double p_radius, double p_height) {
	Ref<CapsuleMesh> capsule;
	capsule.instantiate();
	capsule->set_radius(p_radius);
	capsule->set_height(p_height);
	return capsule;
}

Ref<Skin> plain_skin(int p_bones) {
	Ref<Skin> skin;
	skin.instantiate();
	for (int i = 0; i < p_bones; i++) {
		skin->add_bind(i, Transform3D());
	}
	return skin;
}

// A capsule (along y, or along x) centred at p_centre and skinned wholly to one bone: the body the triangle mesh and sphere cloud colliders are made from.
MeshInstance3D *skinned_capsule(double p_radius, double p_length, const Vector3 &p_centre, bool p_horizontal, int p_bone) {
	const Ref<CapsuleMesh> capsule = capsule_mesh(p_radius, p_length);
	capsule->set_radial_segments(16);
	capsule->set_rings(6);
	Array arrays = capsule->get_mesh_arrays();
	PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
	PackedInt32Array bones;
	PackedFloat32Array weights;
	for (int64_t i = 0; i < vertices.size(); i++) {
		const Vector3 v = vertices[i];
		vertices[i] = (p_horizontal ? Vector3(v.y, -v.x, v.z) : v) + p_centre;
		for (int k = 0; k < 4; k++) {
			bones.push_back(k == 0 ? p_bone : 0);
			weights.push_back(k == 0 ? 1.0 : 0.0);
		}
	}
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_BONES] = bones;
	arrays[Mesh::ARRAY_WEIGHTS] = weights;
	arrays[Mesh::ARRAY_TANGENT] = Variant();
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(mesh);
	instance->set_skin(plain_skin(3));
	instance->set_skeleton_path(NodePath("../Skeleton"));
	return instance;
}

Array paths(const char *p_path) {
	return Array::make(NodePath(p_path));
}

void drag(const Ref<InputEventMouseMotion> &p_motion, double p_speed, double p_pitch_speed, double p_limit, double &r_yaw, double &r_pitch) {
	r_yaw -= p_motion->get_relative().x * p_speed;
	r_pitch = CLAMP(r_pitch + p_motion->get_relative().y * p_pitch_speed, -p_limit, p_limit);
}

// 1 up, -1 down, 0 for anything else
int wheel(const Ref<InputEventMouseButton> &p_button) {
	if (!p_button->is_pressed()) {
		return 0;
	}
	return p_button->get_button_index() == MOUSE_BUTTON_WHEEL_UP ? 1 : (p_button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN ? -1 : 0);
}
} // namespace

void ClothBenchLab::_ready() {
	for (const SliderRange &slider : SLIDERS) {
		values[slider.name] = slider.value;
	}
	shot = lab_argument("--shot");
	shot_after = lab_argument("--after", "8").to_float();
	side_view = lab_flag("--side"); // along the rail from the curtain's end (the rod's push shows)
	for (const String &argument : OS::get_singleton()->get_cmdline_user_args()) {
		const PackedStringArray pair = argument.trim_prefix("--set=").split("=");
		if (argument.begins_with("--set=") && pair.size() == 2 && values.count(pair[0])) {
			values[pair[0]] = pair[1].to_float();
		}
	}
	lab_sky(this, Color(0.2, 0.22, 0.26), Color(0.75, 0.78, 0.85), 0.4);
	lab_sun(this, Vector3(-35.0, 25.0, 0.0), 0.8);
	camera = memnew(Camera3D);
	add_child(camera);
	camera->look_at_from_position(Vector3(-3.4, -0.4, 0.0), Vector3(-1.0, -0.4, 0.0));
	camera->make_current();
	build_ui();
	rebuild();
}

void ClothBenchLab::build_ui() {
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	PanelContainer *panel = memnew(PanelContainer);
	panel->set_position(Vector2(12.0, 12.0));
	layer->add_child(panel);
	VBoxContainer *box = memnew(VBoxContainer);
	panel->add_child(box);
	for (const SliderRange &one : SLIDERS) {
		HBoxContainer *row = memnew(HBoxContainer);
		box->add_child(row);
		Label *label = memnew(Label);
		label->set_custom_minimum_size(Vector2(190.0, 0.0));
		row->add_child(label);
		labels[one.name] = label;
		HSlider *slider = memnew(HSlider);
		slider->set_custom_minimum_size(Vector2(190.0, 0.0));
		slider->set_min(one.low);
		slider->set_max(one.high);
		slider->set_step(one.step);
		slider->set_value(values[one.name]);
		slider->connect("value_changed", callable_mp(this, &ClothBenchLab::on_slider).bind(String(one.name)));
		slider->connect("drag_ended", callable_mp(this, &ClothBenchLab::on_drag_ended));
		row->add_child(slider);
		on_slider(values[one.name], one.name);
	}
	HBoxContainer *buttons = memnew(HBoxContainer);
	box->add_child(buttons);
	Button *again = memnew(Button);
	again->set_text("Rebuild (R)");
	again->connect("pressed", callable_mp(this, &ClothBenchLab::rebuild));
	buttons->add_child(again);
	Button *pause = memnew(Button);
	pause->set_text("Pause (Space)");
	pause->connect("pressed", callable_mp(this, &ClothBenchLab::on_pause));
	buttons->add_child(pause);
	readout = memnew(Label);
	readout->set_anchor(SIDE_TOP, 1.0);
	readout->set_anchor(SIDE_BOTTOM, 1.0);
	readout->set_offset(SIDE_TOP, -150.0);
	readout->set_offset(SIDE_LEFT, 12.0);
	layer->add_child(readout);
}

void ClothBenchLab::on_slider(double p_value, const String &p_key) {
	values[p_key] = p_value;
	labels[p_key]->set_text(p_key == "collider" ? String("collider  ") + COLLIDER_NAMES[(int)p_value] : vformat("%s  %s", p_key, String::num(Math::snapped(p_value, 0.001))));
}

void ClothBenchLab::on_drag_ended(bool) {
	rebuild();
}

void ClothBenchLab::on_pause() {
	paused = !paused;
}

void ClothBenchLab::_unhandled_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && motion->get_button_mask().has_flag(MOUSE_BUTTON_MASK_LEFT)) {
		turning = false;
		drag(motion, 0.008, 0.005, 0.8, yaw, pitch);
	}
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && wheel(button) != 0) {
		zoom = CLAMP(zoom * (wheel(button) > 0 ? 0.92 : 1.08), 0.4, 2.0);
	}
}

void ClothBenchLab::_unhandled_key_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo()) {
		return;
	}
	if (key->get_keycode() == KEY_SPACE) {
		on_pause();
	} else if (key->get_keycode() == KEY_R) {
		rebuild();
	} else if (key->get_keycode() == KEY_O) {
		turning = !turning;
	}
}

// --- swatches ---

void ClothBenchLab::rebuild() {
	for (const Swatch &swatch : swatches) {
		swatch.holder->queue_free();
	}
	swatches.clear();
	poses.clear();
	const Settings mine = { values["stiffness"], values["bend_stiffness"], values["damping"], values["max_travel"], values["inertia"], (int)values["iterations"], (int)values["substeps"], (int)values["pinned_rows"] };
	if ((int)values["collider"] == SOFT_BODY) {
		add_soft_curtain("Curtain", -1.0);
	} else {
		add_swatch("Curtain", -1.0, mine, false);
	}
	add_swatch("TubeSliders", 0.0, mine, true);
	add_swatch("TubeShirt", 1.0, game_settings("shirt"), true);
	time = 0.0;
}

// What the game gives a garment (ClothSetup::configure for its recipe; the shirt's travel is the avatar's).
ClothBenchLab::Settings ClothBenchLab::game_settings(const String &p_recipe) const {
	GPUClothSolver *solver = memnew(GPUClothSolver);
	ClothSetup::configure(solver, ClothSetup::load_recipe(p_recipe));
	const Settings settings = { solver->get_stiffness(), solver->get_bend_stiffness(), solver->get_damping(), p_recipe == "shirt" ? SHIRT_TRAVEL : solver->get_max_travel_distance(), solver->get_inertia_scale().x,
		(int)solver->get_solver_iterations(), (int)solver->get_substeps(), 1 };
	memdelete(solver);
	return settings;
}

// The rod's z when it is wholly behind the cloth.
double ClothBenchLab::rod_behind() const {
	return -ROD_RADIUS - values.at("thickness") - 0.03 - 0.5 * values.at("push_depth");
}

ClothBenchLab::Swatch ClothBenchLab::make_holder(const String &p_name, double p_x) {
	Swatch swatch;
	swatch.holder = memnew(Node3D);
	swatch.holder->set_name(p_name);
	swatch.holder->set_position(Vector3(p_x, 0.0, 0.0));
	add_child(swatch.holder);
	lab_box_mesh(swatch.holder, Vector3(0.9, 0.02, 0.05), Vector3(0.0, 0.012, 0.0)); // the rail
	return swatch;
}

void ClothBenchLab::add_swatch(const String &p_name, double p_x, const Settings &p_settings, bool p_tube) {
	const int mode = (int)values["collider"];
	const bool free = mode == FREE && !p_tube; // (free cloth: no skinned shape, no leash, the side of the rod from where the cloth was)
	const double rod_y = -CURTAIN_HEIGHT * values["rod_height"], thickness = values["thickness"];
	Swatch swatch = make_holder(p_name, p_x);
	swatch.tube = p_tube;
	MeshInstance3D *cloth = memnew(MeshInstance3D);
	cloth->set_name("Cloth");
	cloth->set_mesh(p_tube ? tube(p_settings.pinned_rows) : curtain(p_settings.pinned_rows, !free, rod_y));
	swatch.holder->add_child(cloth);
	GPUClothSolver *solver = memnew(GPUClothSolver);
	swatch.solver = solver;
	solver->set_name("Solver");
	solver->set_target_mesh(NodePath("../Cloth"));
	if (!free) { // the cloth skinned to a fixed root and the limb's bone, as in the game: its skinned shape follows the limb. (The third bone is the rod's body)
		Skeleton3D *skeleton = memnew(Skeleton3D);
		skeleton->set_name("Skeleton");
		for (const char *bone : { "Root", "Limb", "Rod" }) {
			skeleton->add_bone(bone);
		}
		skeleton->set_bone_parent(1, 0);
		skeleton->set_bone_parent(2, 0);
		swatch.holder->add_child(skeleton);
		cloth->set_skin(plain_skin(2));
		cloth->set_skeleton_path(NodePath("../Skeleton"));
		solver->set_skeleton(NodePath("../Skeleton"));
		swatch.skeleton = skeleton;
	}
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(lab_load<Shader>("res://addons/godot_gpu_cloth/shaders/cloth_surface_textured.gdshader"));
	material->set_shader_parameter("color_tint", CLOTH_COLOR);
	solver->set_cloth_material(material);
	solver->set_cloth_weight_channel(2);
	solver->set_flip_normals(true);
	solver->set_free_side_collision(free);
	solver->set_edge_collision(free);
	solver->set_interpolate_colliders(free);
	solver->set_weld_epsilon(0.0005);
	solver->set_stiffness(p_settings.stiffness);
	solver->set_bend_stiffness(p_settings.bend_stiffness);
	solver->set_damping(p_settings.damping);
	solver->set_max_travel_distance(p_tube ? p_settings.max_travel : (free ? 0.0 : 0.3)); // (the limit holds the curtain near its rest place: the rod has to be able to push it further than the game's garments move)
	const real_t inertia = p_settings.inertia;
	solver->set_inertia_scale(Vector3(inertia, inertia, inertia));
	solver->set_solver_iterations(p_settings.iterations);
	solver->set_substeps(free ? MAX(p_settings.substeps, 8) : p_settings.substeps); // (a rod crossing the cloth fast: more substeps and padding keep the particles out of it)
	solver->set_body_collider_thickness(free ? MAX(thickness, 0.034) : thickness);
	solver->set_collider_friction(0.5);
	solver->set_enable_fishing_line(false);

	swatch.pivot = memnew(Node3D);
	swatch.pivot->set_name("Pivot");
	swatch.holder->add_child(swatch.pivot);
	GPUClothCollider *collider = memnew(GPUClothCollider);
	collider->set_shape(GPUClothCollider::CAPSULE);
	swatch.collider = collider;
	MeshInstance3D *body = nullptr;
	const Ref<Material> paint = lab_paint(Color(0.85, 0.35, 0.3));
	if (p_tube) { // the limb hangs from the pivot, where the cloth is pinned, and swings at the free end
		const Vector3 middle(0.0, -LIMB_LENGTH * 0.5, 0.0);
		collider->set_name("Limb");
		collider->set_radius(LIMB_RADIUS);
		collider->set_height(LIMB_LENGTH);
		collider->set_position(middle);
		swatch.pivot->add_child(collider);
		swatch.visual = lab_mesh(swatch.pivot, capsule_mesh(LIMB_RADIUS, LIMB_LENGTH), middle, paint);
		solver->set_collider_targets(paths("../Pivot/Limb"));
		body = skinned_capsule(LIMB_RADIUS, LIMB_LENGTH, middle, false, 1);
	} else { // a rod along the cloth's width, moved through its plane
		collider->set_name("Rod");
		collider->set_radius(ROD_RADIUS);
		collider->set_height(ROD_LENGTH);
		collider->set_rotation_degrees(Vector3(0.0, 0.0, 90.0));
		swatch.holder->add_child(collider);
		swatch.visual = lab_mesh(swatch.holder, capsule_mesh(ROD_RADIUS, ROD_LENGTH), Vector3(), paint);
		swatch.visual->set_rotation_degrees(Vector3(0.0, 0.0, 90.0));
		solver->set_collider_targets(paths("../Rod"));
		swatch.rod_rest = Vector3(0.0, rod_y, rod_behind());
		body = skinned_capsule(ROD_RADIUS, ROD_LENGTH, swatch.rod_rest, true, 2);
	}
	// the collider technique: the primitive above, or a triangle mesh / sphere cloud made from a body mesh skinned to the same bone, the way the game's bodies are
	if (mode == TRIANGLES || mode == SPHERES) {
		solver->set_collider_targets(Array());
		body->set_name("Body");
		body->set_visible(false);
		swatch.holder->add_child(body);
		solver->set_body_mesh(NodePath("../Body"));
		if (mode == TRIANGLES) {
			solver->set_body_collider_voxel_resolution(100);
			solver->set_body_collider_contact_reach(0.6); // (the default 0.04 lets the mesh act only near the cloth's skinned shape, and a rod comes from afar)
		} else {
			solver->set_body_sphere_lod(3);
			solver->set_body_sphere_radius(0.02);
		}
	} else {
		memdelete(body);
	}
	swatch.holder->add_child(solver);
	swatches.push_back(swatch);
}

// The curtain as the engine's own cloth: a SoftBody3D (Jolt) pinned along its top row, the rod an AnimatableBody3D.
void ClothBenchLab::add_soft_curtain(const String &p_name, double p_x) {
	Swatch swatch = make_holder(p_name, p_x);
	SoftBody3D *soft = memnew(SoftBody3D);
	swatch.soft = soft;
	soft->set_name("Soft");
	soft->set_mesh(curtain(1, false));
	const Ref<StandardMaterial3D> material = lab_paint(CLOTH_COLOR);
	material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	soft->set_material_override(material);
	soft->set_simulation_precision(20);
	soft->set_total_mass(2);
	soft->set_linear_stiffness(0.9);
	soft->set_damping_coefficient(0.5);
	soft->set_drag_coefficient(0.01);
	swatch.holder->add_child(soft);
	for (int column = 0; column <= GRID_COLUMNS; column++) {
		soft->set_point_pinned(column, true);
	}
	Ref<CapsuleShape3D> capsule;
	capsule.instantiate();
	capsule->set_radius(ROD_RADIUS);
	capsule->set_height(ROD_LENGTH);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	shape->set_shape(capsule);
	AnimatableBody3D *rod = memnew(AnimatableBody3D);
	rod->set_name("Rod");
	rod->set_rotation_degrees(Vector3(0.0, 0.0, 90.0));
	rod->add_child(shape);
	swatch.holder->add_child(rod);
	swatch.collider = rod;
	swatch.visual = lab_mesh(swatch.holder, capsule_mesh(ROD_RADIUS, ROD_LENGTH), Vector3(), lab_paint(Color(0.85, 0.35, 0.3)));
	swatch.visual->set_rotation_degrees(Vector3(0.0, 0.0, 90.0));
	swatches.push_back(swatch);
}

// --- run ---

void ClothBenchLab::_process(double p_delta) {
	if (turning && shot.is_empty()) {
		yaw += p_delta * 0.35;
	}
	if (!side_view) {
		const Vector3 target(0.0, -0.35, 0.0);
		camera->look_at_from_position(target + Basis(Vector3(0, 1, 0), yaw).xform(Basis(Vector3(1, 0, 0), pitch).xform(Vector3(0.6, 0.2, 3.0) * zoom)), target);
	}
	move(p_delta);
	PackedStringArray lines;
	for (int i = 0; i < (int)swatches.size(); i++) {
		const String line = measure(i);
		if (!line.is_empty()) {
			lines.push_back(line);
		}
	}
	readout->set_text(String("\n").join(lines));
	if (!shot.is_empty() && time >= shot_after) {
		lab_picture(this, shot);
		UtilityFunctions::print("CLOTH_LAB saved ", shot);
		UtilityFunctions::print(readout->get_text());
		get_tree()->quit();
	}
}

void ClothBenchLab::move(double p_delta) {
	time += paused ? 0.0 : p_delta;
	const double phase = time * Math_TAU / values["period"], behind = rod_behind();
	// The rod starts wholly behind the cloth, comes forward pushing it by push_depth, and goes back. The solver decides which side of a collider a particle belongs
	// on from its REST position (cloth_collide.glsl, step 1), unless the cloth is free: the skinned shape has to be moved over the rod when its axis passes the rest plane (z 0).
	const Vector3 rod(0.0, -CURTAIN_HEIGHT * values["rod_height"], behind + (0.5 - 0.5 * Math::cos(phase)) * (-behind + values["push_depth"]));
	const double angle = Math::deg_to_rad(values["swing_degrees"]) * Math::sin(phase);
	for (const Swatch &swatch : swatches) {
		if (swatch.tube) {
			swatch.pivot->set_rotation(Vector3(0.0, 0.0, angle));
			swatch.skeleton->set_bone_pose_rotation(1, Quaternion(Vector3(0, 0, 1), angle));
		} else {
			if (swatch.skeleton != nullptr) { // the skinned shape rides in front of the rod while it pushes, then lifts over it (and rides along at its z)
				const double lift = Math::smoothstep(0.03, 0.14, (double)rod.z), ahead = MAX(0.0, rod.z + ROD_RADIUS + values["thickness"] + 0.01);
				swatch.skeleton->set_bone_pose_position(1, Vector3(0.0, LIFT * lift, Math::lerp(ahead, MAX(0.0, (double)rod.z), lift)));
				swatch.skeleton->set_bone_pose_position(2, rod - swatch.rod_rest);
			}
			swatch.collider->set_position(rod);
			swatch.visual->set_position(rod);
		}
		if (swatch.solver != nullptr) {
			swatch.solver->request_positions();
		}
	}
	const uint64_t frame = Engine::get_singleton()->get_process_frames();
	poses[frame] = { rod, angle };
	poses.erase(frame - 30);
}

double ClothBenchLab::Rod::clearance(const Vector3 &p_point) const {
	const double t = CLAMP((double)((p_point - from).dot(along) / along.length_squared()), 0.0, 1.0);
	return p_point.distance_to(from + along * t) - radius;
}

ClothBenchLab::Rod ClothBenchLab::rod_of(const Swatch &p_swatch, const Pose &p_pose) const {
	if (p_swatch.tube) {
		const Basis turn(Vector3(0, 0, 1), p_pose.angle);
		const Vector3 centre = turn.xform(Vector3(0.0, -LIMB_LENGTH * 0.5, 0.0)), half = turn.get_column(1) * (LIMB_LENGTH * 0.5 - LIMB_RADIUS);
		return { centre - half, half * 2.0, LIMB_RADIUS };
	}
	const Vector3 half(ROD_LENGTH * 0.5 - ROD_RADIUS, 0.0, 0.0);
	return { p_pose.rod - half, half * 2.0, ROD_RADIUS };
}

// A swatch's line of numbers (empty until its cloth has been read back).
String ClothBenchLab::measure(int p_index) {
	Swatch &swatch = swatches[p_index];
	PackedVector3Array positions;
	uint64_t frame = Engine::get_singleton()->get_process_frames();
	if (swatch.soft != nullptr) {
		for (int point = 0; point < (GRID_COLUMNS + 1) * (GRID_ROWS + 1); point++) {
			positions.push_back(PhysicsServer3D::get_singleton()->soft_body_get_point_global_position(swatch.soft->get_physics_rid(), point) - swatch.holder->get_position());
		}
	} else {
		positions = swatch.solver->peek_latest_positions();
		frame = swatch.solver->peek_latest_positions_frame() - 1; // (the request is made before the solver simulates in its frame: the buffer holds the frame before)
	}
	double low = INFINITY, high = -INFINITY;
	for (const Vector3 &p : positions) {
		low = MIN(low, (double)p.y);
		high = MAX(high, (double)p.y);
	}
	Vector3 free_end, pinned;
	int free_count = 0, pinned_count = 0;
	for (const Vector3 &p : positions) {
		if (p.y < low + 0.01) {
			free_end += p;
			free_count++;
		} else if (p.y > high - 0.01) {
			pinned += p;
			pinned_count++;
		}
	}
	if (free_count == 0 || pinned_count == 0) {
		return String();
	}
	const auto keep = [this](std::deque<Sample> &r_samples, double p_value, double p_seconds) {
		r_samples.push_back({ time, p_value });
		while (r_samples.front().time < time - p_seconds) {
			r_samples.pop_front();
		}
	};
	const Vector3 pushed = free_end / free_count - pinned / pinned_count; // (the curtain: along the rod's push, z; the tube: sideways, x)
	keep(swatch.swing, swatch.tube ? pushed.x : pushed.z, 4.0);
	double peak = 0.0;
	for (const Sample &sample : swatch.swing) {
		peak = MAX(peak, Math::abs(sample.value));
	}
	int inside = 0;
	String at_rod;
	const auto pose = poses.find(frame);
	if (pose != poses.end()) {
		const Rod rod = rod_of(swatch, pose->second);
		double depth = 0.0;
		for (const Vector3 &p : positions) {
			const double clearance = rod.clearance(p);
			inside += clearance < -CLIP_DEPTH ? 1 : 0;
			depth = MIN(depth, clearance);
		}
		constexpr int COLUMNS = GRID_COLUMNS + 1, ROWS = GRID_ROWS + 1;
		if (!swatch.tube && positions.size() == COLUMNS * ROWS) { // the cloth between its particles: an edge can run through the rod with both its ends outside it
			for (int row = 0; row < ROWS; row++) {
				for (int column = 0; column < COLUMNS; column++) {
					for (const Vector2i step : { Vector2i(1, 0), Vector2i(0, 1), Vector2i(1, 1) }) {
						if (column + step.x < COLUMNS && row + step.y < ROWS) {
							for (const double fraction : { 0.25, 0.5, 0.75 }) {
								depth = MIN(depth, rod.clearance(positions[row * COLUMNS + column].lerp(positions[(row + step.y) * COLUMNS + column + step.x], fraction)));
							}
						}
					}
				}
			}
		}
		keep(swatch.clipping, depth, 3.0);
		if (!swatch.tube) { // the cloth at the rod's height, along z: it must be pushed ahead of the rod, never behind it
			const Vector3 at = pose->second.rod;
			double z_low = INFINITY, z_high = -INFINITY;
			for (const Vector3 &p : positions) {
				if (Math::abs(p.y - at.y) < 0.03 && Math::abs(p.x) < 0.15) {
					z_low = MIN(z_low, (double)p.z);
					z_high = MAX(z_high, (double)p.z);
				}
			}
			if (z_low < INFINITY) {
				at_rod = vformat("   rod z %.0f cm (%.0f to %.0f), cloth there z %.0f to %.0f cm", at.z * 100.0, (at.z - ROD_RADIUS) * 100.0, (at.z + ROD_RADIUS) * 100.0, z_low * 100.0, z_high * 100.0);
			}
		}
	}
	double deepest = 0.0;
	for (const Sample &sample : swatch.clipping) {
		deepest = MIN(deepest, sample.value);
	}
	return vformat("%s: free end pushed %.1f cm   clipping: deepest %.1f mm over the last 3 s, %d particles more than 2 mm inside now   length %.1f cm%s", SWATCH_NAMES[p_index], peak * 100.0, -deepest * 1000.0, inside, (high - low) * 100.0,
			at_rod);
}
