// The captures of the bakers and the small viewers of tests/manual/world.
#include "check_world_native.h"

#include "flora_meshes_native.h"
#include "planet_support_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

String out_folder() {
	return lab_argument("--out", "E:/Temp");
}

// The picture's alpha (the height) as grey.
Ref<Image> height_as_grey(const Ref<Image> &p_image) {
	const Ref<Image> grey = Image::create(p_image->get_width(), p_image->get_height(), false, Image::FORMAT_L8);
	for (int y = 0; y < p_image->get_height(); y++) {
		for (int x = 0; x < p_image->get_width(); x++) {
			grey->set_pixel(x, y, Color(p_image->get_pixel(x, y).a, 0, 0));
		}
	}
	return grey;
}

void save_maps(const Array &p_maps, const String &p_name) {
	Ref<Image>(p_maps[0])->save_png(vformat("%s/%s_c.png", out_folder(), p_name));
	Ref<Image>(p_maps[1])->save_png(vformat("%s/%s_n.png", out_folder(), p_name));
}

MeshInstance3D *add_floor(Node *p_parent, const Vector2 &p_size, const Ref<Material> &p_material) {
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(p_size);
	MeshInstance3D *ground = memnew(MeshInstance3D);
	ground->set_mesh(plane);
	ground->set_material_override(p_material);
	p_parent->add_child(ground);
	return ground;
}

Ref<StandardMaterial3D> sand() {
	Ref<StandardMaterial3D> made;
	made.instantiate();
	made->set_albedo(Color(0.8, 0.72, 0.52));
	return made;
}

DirectionalLight3D *add_sun(Node *p_parent, const Vector3 &p_degrees) {
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(p_degrees);
	p_parent->add_child(sun);
	return sun;
}

Camera3D *add_camera(Node *p_parent, const Vector3 &p_from, const Vector3 &p_at, const Color &p_sky, const Color &p_ambient) {
	Ref<Environment> air;
	air.instantiate();
	air->set_background(Environment::BG_COLOR);
	air->set_bg_color(p_sky);
	air->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	air->set_ambient_light_color(p_ambient);
	Camera3D *camera = memnew(Camera3D);
	camera->set_environment(air);
	p_parent->add_child(camera);
	camera->look_at_from_position(p_from, p_at);
	return camera;
}

void add_plant(Node *p_parent, int p_kind, int p_variant, bool p_detailed, const Vector3 &p_at, double p_scale) {
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(FloraMeshes::mesh(p_kind, p_variant, p_detailed));
	instance->set_material_override(FloraMeshes::material());
	instance->set_position(p_at);
	instance->set_scale(Vector3(1, 1, 1) * (real_t)p_scale);
	p_parent->add_child(instance);
}

void save_view(const Node *p_node, const String &p_path) {
	if (!p_path.is_empty()) {
		p_node->get_viewport()->get_texture()->get_image()->save_png(p_path);
	}
}

} // namespace

LabTask WorldBarkBakeCapture::play() {
	BarkBaker *baker = memnew(BarkBaker);
	add_child(baker);
	const Array names = BarkFits::fits().keys();
	for (int i = 0; i < names.size(); i++) {
		const String name = names[i];
		const uint64_t started = Time::get_singleton()->get_ticks_msec();
		const Ref<Image> image = co_await LabSignal(baker->bake(name));
		UtilityFunctions::print(vformat("BAKED %s in %d ms", name, Time::get_singleton()->get_ticks_msec() - started));
		image->save_png(vformat("%s/baked_%s.png", out_folder(), name));
		height_as_grey(image)->save_png(vformat("%s/baked_%s_height.png", out_folder(), name));
	}
	get_tree()->quit();
}

LabTask WorldLitterBakeCapture::play() {
	GroundBaker *baker = memnew(GroundBaker);
	add_child(baker);
	const uint64_t started = Time::get_singleton()->get_ticks_msec();
	const Array litter = co_await LabSignal(baker->bake_litter());
	const Array red = co_await LabSignal(baker->bake_red());
	save_maps(red, "red");
	const Array gravel = co_await LabSignal(baker->bake_gravel());
	save_maps(gravel, "gravel");
	UtilityFunctions::print(vformat("LITTER baked in %d ms", Time::get_singleton()->get_ticks_msec() - started));
	save_maps(litter, "litter");
	get_tree()->quit();
}

LabTask WorldLumpBakeCapture::play() {
	LumpBaker *baker = memnew(LumpBaker);
	add_child(baker);
	const Ref<Image> image = co_await LabSignal(baker->bake(lab_argument("--rock", "rock_face_04")));
	image->save_png(vformat("%s/lump_colour.png", out_folder()));
	height_as_grey(image)->save_png(vformat("%s/lump_height.png", out_folder()));
	get_tree()->quit();
}

LabTask WorldRockBakeCapture::play() {
	RockBaker *baker = memnew(RockBaker);
	add_child(baker);
	const Array names = RockFits::fits().keys();
	for (int i = 0; i < names.size(); i++) {
		const String name = names[i];
		const Ref<Image> image = co_await LabSignal(baker->bake(name));
		image->save_png(vformat("%s/baked_%s.png", out_folder(), name));
		height_as_grey(image)->save_png(vformat("%s/baked_%s_height.png", out_folder(), name));
		UtilityFunctions::print("BAKED ", name);
	}
	get_tree()->quit();
}

LabTask WorldWoodBakeCapture::play() {
	WoodBaker *baker = memnew(WoodBaker);
	add_child(baker);
	const Array names = WoodFits::fits().keys();
	for (int i = 0; i < names.size(); i++) {
		const String name = names[i];
		const Ref<Image> image = co_await LabSignal(baker->bake(name));
		image->save_png(vformat("%s/baked_%s.png", out_folder(), name));
		UtilityFunctions::print("BAKED ", name);
	}
	get_tree()->quit();
}

LabTask WorldCabinViewer::play() {
	FloraMeshes::set_detailed(true);
	WorldWind::set_realism(1.0);
	if (lab_flag("--procedural")) {
		WoodBaker *baker = memnew(WoodBaker);
		add_child(baker);
		const Ref<Image> tile = co_await LabSignal(baker->bake("oak_wood_planks"));
		tile->generate_mipmaps();
		const Ref<ShaderMaterial> boards = FloraMeshes::structure_material();
		boards->set_shader_parameter("wood_tile", ImageTexture::create_from_image(tile));
		boards->set_shader_parameter("wood_tile_on", 1.0);
	}
	Node3D *chunk = memnew(Node3D);
	add_child(chunk);
	Ref<WorldStructures> structures;
	structures.instantiate();
	Dictionary plan;
	plan["position"] = Vector3();
	plan["yaw"] = 0.4;
	plan["kind"] = (int)WorldStructures::CABIN;
	structures->build(chunk, plan, 1337);
	add_floor(this, Vector2(60.0, 60.0), Ref<Material>());
	add_sun(this, Vector3(-35.0, -30.0, 0.0))->set_shadow(true);
	add_camera(this, Vector3(5.0, 2.2, 6.0), Vector3(0.0, 1.3, 0.0), Color(0.6, 0.75, 0.95), Color(0.55, 0.6, 0.7));
	const String shot = lab_argument("--shot");
	if (!shot.is_empty()) {
		co_await lab_seconds(this, 1.5);
		save_view(this, shot);
		get_tree()->quit();
	}
}

LabTask WorldLeafViewer::play() {
	const bool detailed = !OS::get_singleton()->has_environment("LAB_LOW");
	FloraMeshes::set_detailed(detailed);
	WorldWind::set_realism(detailed ? 1.0 : 0.0);
	add_floor(this, Vector2(60.0, 30.0), sand());
	for (int index = 0; index < 3; index++) {
		add_plant(this, FloraMeshes::LITTER, index + 1, detailed, Vector3(-6.0 + index * 6.0, 0.0, 0.0), 5.0);
	}
	add_sun(this, Vector3(-35.0, -40.0, 0.0));
	add_camera(this, Vector3(0.0, 5.0, 4.0), Vector3(), Color(0.5, 0.7, 0.95), Color(0.6, 0.65, 0.75))->set_fov(35.0);
	co_await lab_seconds(this, 1.0);
	save_view(this, lab_argument("--shot"));
	get_tree()->quit();
}

LabTask WorldRockViewer::play() {
	FloraMeshes::set_detailed(true);
	WorldWind::set_realism(1.0);
	const Ref<ShaderMaterial> material = FloraMeshes::material();
	if (lab_flag("--procedural")) {
		material->set_shader_parameter("rock_photo_on", 0.0);
	}
	if (lab_flag("--baked")) { // (the procedural rocks baked from RockFits in the photograph's place)
		RockBaker *baker = memnew(RockBaker);
		add_child(baker);
		const Variant rocks = co_await LabSignal(baker->make_array());
		material->set_shader_parameter("rock_photo", rocks);
	}
	add_floor(this, Vector2(60.0, 30.0), sand());
	for (int index = 0; index < 6; index++) {
		add_plant(this, FloraMeshes::SPIRE, index % 3, true, Vector3(-10.0 + index * 4.0, 0.0, 0.0), 1.0);
		add_plant(this, FloraMeshes::ROCK, index, true, Vector3(-10.0 + index * 4.0, 0.0, 4.0), 1.4);
	}
	add_sun(this, Vector3(-35.0, -40.0, 0.0));
	add_camera(this, Vector3(0.0, 2.5, lab_argument("--dist", "12").to_float()), Vector3(0.0, 1.2, 2.0), Color(0.5, 0.7, 0.95), Color(0.6, 0.65, 0.75));
	co_await lab_seconds(this, 1.0);
	save_view(this, lab_argument("--shot"));
	get_tree()->quit();
}
