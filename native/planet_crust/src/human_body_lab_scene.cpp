// HumanBodyLab: background, materials, the body and its face, shapes, camera, skin and eye handlers.
#include "human_body_lab_native.h"

#include "human_body_hair_native.h"
#include "human_eyes_native.h"
#include "human_hair_native.h"
#include "human_lab_face_native.h"
#include "human_lab_hair_native.h"
#include "human_lab_skin_native.h"
#include "human_lab_tools_native.h"

#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/procedural_sky_material.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace godot;

namespace {

Ref<Resource> load_resource(const String &p_path) {
	return ResourceLoader::get_singleton()->load(p_path);
}

int64_t ticks_ms() {
	return (int64_t)Time::get_singleton()->get_ticks_msec();
}

MeshInstance3D *first_mesh(Node *p_root) {
	MeshInstance3D *found = Object::cast_to<MeshInstance3D>(p_root);
	for (int i = 0; found == nullptr && i < p_root->get_child_count(); i++) {
		found = first_mesh(p_root->get_child(i));
	}
	return found;
}

Node3D *instantiate(const String &p_path) {
	const Ref<PackedScene> scene = load_resource(p_path);
	return Object::cast_to<Node3D>(scene->instantiate());
}

Ref<ShaderMaterial> shader_material(const String &p_path) {
	Ref<ShaderMaterial> made;
	made.instantiate();
	const Ref<Shader> shader = load_resource(p_path);
	made->set_shader(shader);
	return made;
}

String two_decimals(double p_value) {
	char buffer[48];
	snprintf(buffer, sizeof(buffer), "%.2f", p_value);
	return String(buffer);
}

// maxf(value, 0.0): std::max would hand back -0.0.
double positive(double p_value) {
	return p_value > 0.0 ? p_value : 0.0;
}

} // namespace

void HumanBodyLab::build_environment() {
	real_env = background != "Studio";
	if (Node3D *old = env_root) {
		memdelete(old);
	}
	Node3D *root = memnew(Node3D);
	env_root = root;
	root->set_name("Background");
	add_child(root);
	// The plants' shader under 4x MSAA gives stray NaN pixels at leaf edges and a white veil over the frame, and TAA flashes whole frames of a wrong view while the
	// body turns: the Forest background smooths the edges and the thin hairs with FXAA.
	const bool forest = background == "Forest";
	get_viewport()->set_msaa_3d(forest ? Viewport::MSAA_DISABLED : Viewport::MSAA_4X);
	get_viewport()->set_screen_space_aa(forest ? Viewport::SCREEN_SPACE_AA_FXAA : Viewport::SCREEN_SPACE_AA_DISABLED);
	Ref<Environment> env;
	env.instantiate();
	if (real_env) {
		Ref<ProceduralSkyMaterial> sky_material;
		sky_material.instantiate();
		sky_material->set_sky_top_color(Color(0.32f, 0.5f, 0.85f));
		sky_material->set_sky_horizon_color(Color(0.72f, 0.8f, 0.9f));
		sky_material->set_ground_horizon_color(Color(0.62f, 0.62f, 0.6f));
		sky_material->set_ground_bottom_color(Color(0.3f, 0.3f, 0.3f));
		Ref<Sky> sky;
		sky.instantiate();
		sky->set_material(sky_material);
		env->set_sky(sky);
		env->set("tonemap_mode", (int)Environment::TONE_MAPPER_FILMIC);
		env->set("tonemap_exposure", 1.6); // (filmic darkens: the skin read as dark copper at exposure 1)
		env->set("tonemap_white", 6.0);
		env->set("ssao_enabled", true);
		env->set("ssao_radius", 0.12);
		env->set("ssao_intensity", 3.0);
		env->set("ssao_detail", 1.0);
		if (ssao_arg == "off") {
			env->set("ssao_enabled", false);
		} else if (!ssao_arg.is_empty()) {
			env->set("ssao_intensity", ssao_arg.to_float());
		}
	}
	env->set("background_mode", (int)(real_env ? Environment::BG_SKY : Environment::BG_COLOR));
	env->set("background_color", Color(0.22f, 0.23f, 0.26f));
	env->set("ambient_light_source", (int)Environment::AMBIENT_SOURCE_COLOR);
	env->set("ambient_light_color", Color(0.55f, 0.55f, 0.6f));
	env->set("ambient_light_energy", 0.35);
	if (forest) {
		env->set("tonemap_exposure", 0.9); // (a whole sunlit scene: 1.6 washes the sky, the grass and the leaves out)
	}
	WorldEnvironment *world = memnew(WorldEnvironment);
	world->set_environment(env);
	root->add_child(world);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-35.0f, 35.0f, 0.0f));
	sun->set("light_energy", 0.8);
	if (real_env) {
		sun->set("light_energy", 2.4);
		sun->set_rotation_degrees(Vector3(-42.0f, 38.0f, 0.0f));
		sun->set("shadow_enabled", true);
		sun->set("directional_shadow_max_distance", shadow_dist);
		sun->set("shadow_bias", shadow_bias);
		sun->set("shadow_normal_bias", shadow_normal_bias);
		sun->set("shadow_blur", 1.2);
	}
	sun_dir = sun->get_transform().basis.get_column(2).normalized(); // (a light shines along its -Z: toward it is +Z)
	for (int64_t i = 0; i < garment_materials.size(); i++) {
		const Ref<ShaderMaterial> garment = garment_materials[i];
		garment->set_shader_parameter("sun_dir_world", sun_dir);
	}
	if (shadows_arg == "on") {
		sun->set("shadow_enabled", true);
	} else if (shadows_arg == "off") {
		sun->set("shadow_enabled", false);
	}
	root->add_child(sun);
	RenderingServer::get_singleton()->global_shader_parameter_set("cloud_sun_world", sun->get_global_transform().basis.get_column(2)); // the plants' shader lights its leaves from the sun
	DirectionalLight3D *fill = memnew(DirectionalLight3D);
	fill->set_rotation_degrees(Vector3(-10.0f, -140.0f, 0.0f));
	fill->set("light_energy", real_env ? 0.0 : 0.25);
	root->add_child(fill);
	MeshInstance3D *floor_mesh = memnew(MeshInstance3D);
	Ref<CylinderMesh> disc;
	disc.instantiate();
	disc->set_top_radius(1.1);
	disc->set_bottom_radius(1.1);
	disc->set_height(0.02);
	floor_mesh->set_mesh(disc);
	floor_mesh->set_position(Vector3(0.0f, -0.011f, 0.0f));
	Ref<StandardMaterial3D> floor_material;
	floor_material.instantiate();
	floor_material->set_albedo(Color(0.3f, 0.3f, 0.33f));
	floor_mesh->set_material_override(floor_material);
	const bool no_floor = OS::get_singleton()->get_cmdline_user_args().has("--nofloor"); // (captures from below, the soles)
	floor_mesh->set_visible(!no_floor && !forest);
	root->add_child(floor_mesh);
	if (forest && !no_floor) {
		HumanLabTools::build_forest(this, root, !bark_baked);
		bark_baked = true;
	}
	if (camera == nullptr) {
		Camera3D *made = memnew(Camera3D);
		made->set_fov(38.0);
		camera = made;
		add_child(made);
	}
	update_camera();
}

void HumanBodyLab::on_background_selected(int64_t p_index) {
	background = ((Array)table("BACKGROUNDS"))[p_index];
	build_environment();
	if (head_hair_material.is_valid()) {
		apply_light_parameters();
	}
}

// The hair's light terms that differ between the grey room and the sunny backgrounds.
void HumanBodyLab::apply_light_parameters() {
	head_hair_material->set_shader_parameter("wrap_k", wrap_arg >= 0.0 ? wrap_arg : (real_env ? 0.7 : 0.25));
	head_hair_material->set_shader_parameter("sun_gain", sun_gain_arg >= 0.0 ? sun_gain_arg : (real_env ? 0.45 : 0.15));
}

void HumanBodyLab::build_material() {
	material = shader_material("res://shaders/human_skin.gdshader");
	const Array keys = skin_values.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		material->set_shader_parameter(keys[i], skin_values[keys[i]]);
	}
	apply_skin_tone();
	// light under the skin: the high quality screen-space scattering (the project default is low), scaled for a head
	RenderingServer::get_singleton()->sub_surface_scattering_set_quality(RenderingServer::SUB_SURFACE_SCATTERING_QUALITY_HIGH);
	if (!skin_tex_path.is_empty()) {
		const Ref<Image> image = Image::load_from_file(skin_tex_path);
		if (image.is_valid()) {
			image->generate_mipmaps();
			material->set_shader_parameter("skin_tex", ImageTexture::create_from_image(image));
			material->set_shader_parameter("has_skin_tex", true);
		}
	}
	if (!skin_file.is_empty()) {
		on_skin_chosen(skin_file);
	}
	cloth_material = shader_material("res://shaders/human_underwear_fabric.gdshader");
	eye_material = shader_material("res://shaders/human_eye.gdshader");
	apply_eye_parameters();
	brow_material = shader_material("res://shaders/human_face_hair.gdshader");
	lash_material = shader_material("res://shaders/human_face_hair.gdshader");
	lash_material->set_shader_parameter("is_lash", true);
	brow_material->set_shader_parameter("grey", brow_grey);
	lash_material->set_shader_parameter("grey", brow_grey);
	if (!brow_given) {
		hair_color = HumanLabHair::brow_colour_for(head_hair_color);
	}
	apply_hair_parameters();
	head_hair_material = shader_material("res://shaders/human_hair.gdshader");
	head_hair_material->set_shader_parameter("hair_color", head_hair_color);
	head_hair_material->set_shader_parameter("scalp_layer", scalp_layer);
	head_hair_material->set_shader_parameter("density", head_hair_density);
	head_hair_material->set_shader_parameter("tip_color", tip_color);
	head_hair_material->set_shader_parameter("tip_mix", tip_mix);
	if (shine_override >= 0.0) {
		head_hair_material->set_shader_parameter("shine", shine_override);
	}
	const PackedStringArray beard = beard_colour_arg.split(",", false);
	for (int i = 0; i < beard.size(); i++) {
		const PackedStringArray parts = beard[i].split(":");
		if (parts.size() == 2) {
			head_hair_material->set_shader_parameter(StringName(String("beard_") + parts[0]), parts[1].to_float());
		}
	}
	head_hair_material->set_shader_parameter("wet", wet);
	if (beard_grey > 0.0) {
		head_hair_material->set_shader_parameter("beard_grey", beard_grey);
	}
	head_hair_material->set_shader_parameter("hair_grey", hair_grey);
	if (beard_ginger > 0.0) {
		head_hair_material->set_shader_parameter("beard_ginger", beard_ginger);
	}
	apply_light_parameters();
	head_hair_material->set_shader_parameter("wind", Vector3(1.0f, 0.0f, 0.35f) * (real_t)wind);
	Node *sway = Object::cast_to<Node>(ClassDB::instantiate("HairSway"));
	hair_sway = sway;
	add_child(sway);
}

void HumanBodyLab::on_gender_button(const String &p_gender) {
	const uint64_t start = Time::get_singleton()->get_ticks_usec();
	set_gender(p_gender);
	const uint64_t middle = Time::get_singleton()->get_ticks_usec();
	update_beard_enabled();
	const Dictionary defaults = table("DEFAULT_STYLE");
	if (defaults.has(p_gender) && p_gender != style_gender) {
		style_gender = p_gender;
		on_hair_preset(defaults[p_gender]);
	}
	const uint64_t end = Time::get_singleton()->get_ticks_usec();
	UtilityFunctions::print(String("GENDER_SWITCH to ") + p_gender + String(": set_gender ") + String::num((double)(middle - start) / 1000.0, 0) + String(" ms, beard + preset ") + String::num((double)(end - middle) / 1000.0, 0) + String(" ms"));
	switch_watch_until_ms = ticks_ms() + 10000;
}

// The female body has no beard: the Beard tab's controls are disabled (and the debug views off), and the hair is built with beard 0.
void HumanBodyLab::update_beard_enabled() {
	const bool female = gender == "Female";
	if (female) {
		hair_style[StringName("beard")] = 0.0;
		beard_follicles_shown = false;
		beard_area_shown = false;
		update_beard_follicles();
		update_beard_area();
	}
	if (beard_tab != nullptr) {
		set_disabled_deep(beard_tab.get(), female);
	}
}

void HumanBodyLab::set_disabled_deep(Node *p_node, bool p_disabled) {
	if (BaseButton *button = Object::cast_to<BaseButton>(p_node)) {
		button->set_disabled(p_disabled);
		if (p_disabled && Object::cast_to<CheckBox>(p_node) != nullptr) {
			button->set_pressed(false);
		}
	} else if (Range *range = Object::cast_to<Range>(p_node)) {
		range->set("editable", !p_disabled);
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		set_disabled_deep(p_node->get_child(i), p_disabled);
	}
}

void HumanBodyLab::set_gender(String p_gender) {
	uint64_t lap = Time::get_singleton()->get_ticks_usec();
	PackedStringArray laps;
	auto mark = [&](const char *what) {
		const uint64_t now = Time::get_singleton()->get_ticks_usec();
		laps.push_back(String(what) + String(" ") + String::num((double)(now - lap) / 1000.0, 0));
		lap = now;
	};
	gender = p_gender;
	stop_cloth(); // references cleared before the previous body frees its skeleton and garments
	if (Node3D *old = body) {
		old->queue_free();
	}
	const String lower = p_gender.to_lower();
	Node3D *made = instantiate(String("res://assets/models/humans/") + lower + String("_body.glb"));
	body = made;
	add_child(made);
	feet_lengths = Dictionary(); // (the new body's feet are measured on the next readout)
	if (hair_sway != nullptr) {
		hair_sway->set("target", made);
	}
	MeshInstance3D *skin = first_mesh(made);
	mesh = skin;
	if (OS::get_singleton()->get_cmdline_user_args().has("--hide-body")) {
		skin->set_visible(false); // (debug: the garments alone)
	}
	skin->set_material_override(material);
	mark("body");
	HumanLabSkin::set_face_frame(material, skin->get_mesh());
	mark("face_frame");
	if (!skin_shave_set) {
		const double shave = p_gender == "Male" ? 0.75 : 0.0; // (a shaved man's jaw is darker; the slider takes over once moved)
		material->set_shader_parameter("shave_shadow", shave);
		if (skin_sliders.has(StringName("shave_shadow"))) {
			Object::cast_to<HSlider>((Object *)skin_sliders[StringName("shave_shadow")])->set_value_no_signal(shave);
		}
	}
	// The underwear has the same blend shapes as the body, so the same weights fit it.
	Node3D *underwear = instantiate(String("res://assets/models/humans/") + lower + String("_underwear.glb"));
	made->add_child(underwear);
	underwear_mesh = first_mesh(underwear);
	underwear_mesh->set_material_override(cloth_material);
	load_clothes();
	// The eyes too: two spheres that move with the head under the same shape weights (generated by HumanEyes).
	MeshInstance3D *eyes = memnew(MeshInstance3D);
	eyes->set_name("GeneratedEyes");
	eyes->set_mesh(HumanEyes::build_for(p_gender));
	eyes->set_material_override(eye_material);
	eyes_mesh = eyes;
	made->add_child(eyes);
	const PackedStringArray pieces = mh_hair.split(":");
	const String shell_path = pieces.size() == 2 ? String("res://assets/models/humans/mh_hair/") + lower + String("_") + pieces[0] + String(".glb") : String();
	if (!mh_hair.is_empty() && !ResourceLoader::get_singleton()->exists(shell_path)) {
		UtilityFunctions::push_error(String("--mh-hair=") + mh_hair + String(": no such hair shell (style:texture)"));
	} else if (!mh_hair.is_empty()) {
		Node3D *shell = instantiate(shell_path);
		made->add_child(shell);
		Ref<StandardMaterial3D> shell_material;
		shell_material.instantiate();
		const Ref<Texture2D> albedo = load_resource(String("res://assets/models/humans/mh_hair/") + pieces[1]);
		shell_material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, albedo);
		shell_material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA_SCISSOR);
		shell_material->set_alpha_scissor_threshold(0.5);
		shell_material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
		shell_material->set_roughness(0.8);
		first_mesh(shell)->set_material_override(shell_material);
	}
	mark("underwear+eyes");
	load_face_hair();
	mark("face_hair");
	hair_mesh = nullptr;
	hair_dirty = true; // (if a build for the old body is still running, this one starts when it is done)
	rebuild_hair();
	mark("hair");
	body_hair_mesh = nullptr; // (went with the old body)
	rebuild_body_hair();
	mark("body_hair");
	apply();
	mark("apply");
	if (!switch_gender_arg.is_empty()) {
		UtilityFunctions::print(String("GENDER_SWITCH steps ms: "), String(", ").join(laps));
	}
	const TypedArray<Node> buttons = get_tree()->get_nodes_in_group("gender_buttons");
	for (int64_t i = 0; i < buttons.size(); i++) {
		Button *button = Object::cast_to<Button>((Object *)buttons[i]);
		button->set_pressed(String(button->get_name()) == p_gender);
	}
	made->set_rotation(Vector3(0.0f, (real_t)yaw, 0.0f));
}

// Brows and lashes: hair cards bound to the face. A new style swaps only these two.
void HumanBodyLab::load_face_hair() {
	for (MeshInstance3D *old : { brows_mesh.get(), lashes_mesh.get() }) {
		if (old == nullptr) {
			continue;
		}
		// only when they hang under the CURRENT body: after a gender switch the old ones go with the old body
		Node *root = old;
		while (root != nullptr && root->get_parent() != body.get()) {
			root = root->get_parent();
		}
		if (root != nullptr) {
			root->queue_free();
		}
	}
	brows_mesh = nullptr;
	build_generated_brows();
	lashes_mesh = nullptr;
	build_generated_lashes();
}

Ref<ArrayMesh> HumanBodyLab::face_baked(const Ref<ArrayMesh> &p_source) const {
	return HumanLabFace::face_baked(p_source, face_values);
}

void HumanBodyLab::build_generated_brows() {
	if (mesh == nullptr || eyes_mesh == nullptr) {
		return;
	}
	const Dictionary built = HumanLabFace::brows(mesh->get_mesh(), eyes_mesh->get_mesh(), face_values, gender, face_hair_suffix, brow_height_mm, brow_thickness);
	if (built.is_empty()) {
		return;
	}
	if (MeshInstance3D *old = brows_mesh) {
		old->queue_free();
	}
	MeshInstance3D *made = Object::cast_to<MeshInstance3D>((Object *)built["node"]);
	brows_mesh = made;
	brow_info = built["info"];
	if (made == nullptr) {
		return;
	}
	made->set_material_override(brow_material);
	body->add_child(made);
	apply(); // (the body's current height / weight / muscle on the new mesh)
}

// The lid-rim rows tied to the neutral body; once per gender.
Dictionary HumanBodyLab::lash_rows() {
	if (lash_binds.has(gender)) {
		return lash_binds[gender];
	}
	const Dictionary binds = HumanLabFace::lash_binds(gender, mesh->get_mesh());
	if (!binds.is_empty()) {
		lash_binds[gender] = binds;
	}
	return binds;
}

void HumanBodyLab::build_generated_lashes() {
	if (mesh == nullptr || eyes_mesh == nullptr) {
		return;
	}
	const Dictionary built = HumanLabFace::lashes(mesh->get_mesh(), eyes_mesh->get_mesh(), face_values, lash_rows(), lash_length, lash_curl, brow_thickness);
	if (built.is_empty()) {
		return;
	}
	if (MeshInstance3D *old = lashes_mesh) {
		old->queue_free();
	}
	MeshInstance3D *made = Object::cast_to<MeshInstance3D>((Object *)built["node"]);
	lashes_mesh = made;
	if (made == nullptr) {
		return;
	}
	made->set_material_override(lash_material);
	body->add_child(made);
	apply();
	brow_info += String(built["info"]);
}

void HumanBodyLab::on_lash_length_changed(double p_value) {
	lash_length = p_value;
	landmarks_dirty_ms = ticks_ms();
}

void HumanBodyLab::on_lash_curl_changed(double p_value) {
	lash_curl = p_value;
	landmarks_dirty_ms = ticks_ms();
}

void HumanBodyLab::on_brow_height_changed(double p_value) {
	brow_height_mm = p_value;
	landmarks_dirty_ms = ticks_ms(); // (rebuilt when the slider rests, with the skin's landmarks)
}

void HumanBodyLab::on_brow_thickness_changed(double p_value) {
	brow_thickness = p_value;
	landmarks_dirty_ms = ticks_ms();
}

void HumanBodyLab::on_brow_style(int64_t p_index) {
	face_hair_suffix = String(((Array)((Array)table("BROW_STYLES"))[p_index])[1]);
	if (body == nullptr) {
		return;
	}
	load_face_hair();
	apply_face_shapes(); // (the new meshes start with no blend shapes set)
	apply();
}

void HumanBodyLab::apply_eye_parameters() {
	eye_material->set_shader_parameter("iris_color", eye_color);
	eye_material->set_shader_parameter("iris_color_other", eye_color_other);
	eye_material->set_shader_parameter("different_eyes", different_eyes);
	eye_material->set_shader_parameter("iris_radius_deg", iris_deg);
	eye_material->set_shader_parameter("pupil_size", pupil);
	eye_material->set_shader_parameter("sclera_tint", sclera_tint);
	eye_material->set_shader_parameter("vein_amount", veins);
}

void HumanBodyLab::apply_hair_parameters() {
	brow_material->set_shader_parameter("hair_color", hair_color);
	lash_material->set_shader_parameter("hair_color", hair_color);
	brow_material->set_shader_parameter("brow_density", brow_density);
}

void HumanBodyLab::on_hair_color_changed(const Color &p_color) {
	hair_color = p_color;
	apply_hair_parameters();
}

void HumanBodyLab::on_brow_density_changed(double p_value) {
	brow_density = p_value;
	apply_hair_parameters();
}

void HumanBodyLab::on_eye_color_changed(const Color &p_color) {
	eye_color = p_color;
	apply_eye_parameters();
}

void HumanBodyLab::on_eye_color_other_changed(const Color &p_color) {
	eye_color_other = p_color;
	apply_eye_parameters();
}

void HumanBodyLab::on_eye_swatch(const Color &p_color) {
	eye_picker->set_pick_color(p_color);
	on_eye_color_changed(p_color);
}

void HumanBodyLab::on_different_eyes_toggled(bool p_pressed) {
	different_eyes = p_pressed;
	second_eye_row->set_visible(p_pressed);
	apply_eye_parameters();
}

void HumanBodyLab::on_iris_changed(double p_value) {
	iris_deg = p_value;
	apply_eye_parameters();
}

void HumanBodyLab::on_pupil_changed(double p_value) {
	pupil = p_value;
	apply_eye_parameters();
}

void HumanBodyLab::on_sclera_changed(double p_value) {
	sclera_tint = p_value;
	apply_eye_parameters();
}

void HumanBodyLab::on_veins_changed(double p_value) {
	veins = p_value;
	apply_eye_parameters();
}

void HumanBodyLab::apply_skin_tone() {
	HumanLabSkin::apply_skin_tone(material, skin_values);
}

void HumanBodyLab::on_skin_value(double p_value, const StringName &p_key, Label *p_label, const String &p_text) {
	skin_values[p_key] = p_value;
	if (p_key == StringName("shave_shadow")) {
		skin_shave_set = true;
	}
	p_label->set_text(p_text + String(": ") + two_decimals(p_value));
	if (p_key == StringName("skin_tone") || p_key == StringName("undertone")) {
		apply_skin_tone();
		return;
	}
	material->set_shader_parameter(p_key, p_value);
}

void HumanBodyLab::on_skin_colour(const Color &p_color, const StringName &p_key) {
	skin_values[p_key] = p_color;
	material->set_shader_parameter(p_key, p_color);
}

void HumanBodyLab::on_skin_debug(bool p_on) {
	material->set_shader_parameter("skin_debug", p_on ? 1 : 0);
}

void HumanBodyLab::on_skin_chosen(const String &p_file) {
	HumanLabSkin::choose_skin(material, p_file);
}

void HumanBodyLab::on_height_changed(double p_value) {
	height = p_value;
	apply();
}

void HumanBodyLab::on_muscle_changed(double p_value) {
	muscle = p_value;
	apply();
}

void HumanBodyLab::on_weight_changed(double p_value) {
	weight = p_value;
	apply();
}

void HumanBodyLab::apply() {
	if (mesh == nullptr) {
		return;
	}
	// Height slider -1..1 maps to weight -0.6..0.6 (a full shape is about 1.4 m taller, far too much); muscle and weight gains measured at the extremes.
	const double tall = positive(height) * 0.6;
	const double shorter = positive(-height) * 0.6;
	const double heavy = positive(weight) * 1.0;
	const double light = positive(-weight) * 1.25;
	const double high = positive(muscle) * 2.0;
	const double low = positive(-muscle) * 1.25;
	set_shape("height_tall", tall);
	set_shape("height_short", shorter);
	set_shape("weight_heavy", heavy);
	set_shape("weight_light", light);
	set_shape("muscle_high", high);
	set_shape("muscle_low", low);
	apply_face_shapes();
	if (cloth_sim && !garment_meshes.is_empty()) {
		Dictionary weights;
		weights[StringName("height_tall")] = tall;
		weights[StringName("height_short")] = shorter;
		weights[StringName("weight_heavy")] = heavy;
		weights[StringName("weight_light")] = light;
		weights[StringName("muscle_high")] = high;
		weights[StringName("muscle_low")] = low;
		const String key = cloth_key(weights);
		if (key != cloth_shape_key) {
			// (a slider being dragged: wait until it rests. apply() also runs when the brows are rebuilt: the same shape must not put the restart off again)
			if (cloth_restart_ms < 0 || key != cloth_pending_key) {
				cloth_restart_ms = ticks_ms() + 400;
				cloth_pending_key = key;
			}
			for (int64_t i = 0; i < garment_meshes.size(); i++) {
				if (MeshInstance3D *piece = Object::cast_to<MeshInstance3D>((Object *)garment_meshes[i])) {
					piece->set_visible(true); // (the static clothes follow the slider meanwhile)
				}
			}
			for (int64_t i = 0; i < cloth_pieces.size(); i++) {
				if (MeshInstance3D *piece = Object::cast_to<MeshInstance3D>((Object *)cloth_pieces[i])) {
					piece->set_visible(false);
				}
			}
		}
	}
	// the mesh's own bounding box spans every blend shape: the height comes from the base height and how far each height shape moves the head (Blender)
	const double base = ((Dictionary)table("BASE_HEIGHT"))[gender];
	const double height_m = base + tall * 0.70 + shorter * -0.36;
	String text = gender + String("   height ") + two_decimals(height_m) + String(" m");
	if (hair_enabled && !hair_info.is_empty()) {
		text += String("\n") + hair_info;
	}
	if (readout != nullptr) {
		readout->set_text(text);
	}
	if (face_mode) {
		// keep the camera on the eyes: eye height is 0.937 of the base height and moves with the head shapes (and the age shapes move the head)
		cam_y = base * 0.937 + tall * 0.67 - shorter * 0.343;
		const Dictionary age = ((Dictionary)table("FACE_AGE_EYE_DY"))[gender];
		cam_y += (double)face_values.get(StringName("age_young"), 0.0) * (double)age["young"] + (double)face_values.get(StringName("age_old"), 0.0) * (double)age["old"];
		look_y = cam_y - (beard_view ? 0.095 : 0.0);
		cam_y = beard_view ? look_y : cam_y;
		update_camera();
	}
}

void HumanBodyLab::set_shape(const StringName &p_name, double p_value) {
	Array targets;
	for (MeshInstance3D *target : { mesh.get(), underwear_mesh.get(), eyes_mesh.get(), brows_mesh.get(), lashes_mesh.get(), hair_mesh.get(), body_hair_mesh.get() }) {
		if (target != nullptr) {
			targets.append(target);
		}
	}
	targets.append_array(garment_meshes);
	for (int64_t i = 0; i < targets.size(); i++) {
		MeshInstance3D *target = Object::cast_to<MeshInstance3D>((Object *)targets[i]);
		if (target == nullptr) {
			continue;
		}
		const int index = target->find_blend_shape_by_name(p_name);
		if (index < 0) {
			UtilityFunctions::push_error(String("missing blend shape ") + String(p_name));
			continue;
		}
		target->set_blend_shape_value(index, (float)p_value);
	}
}

// The face keys as blend shapes on every mesh that has them; the hair has none of them: it is built on a body with them baked in.
void HumanBodyLab::apply_face_shapes() {
	Array targets;
	for (MeshInstance3D *target : { mesh.get(), underwear_mesh.get(), eyes_mesh.get(), brows_mesh.get(), lashes_mesh.get() }) {
		if (target != nullptr) {
			targets.append(target);
		}
	}
	targets.append_array(garment_meshes);
	const Array keys = face_values.keys();
	for (int64_t t = 0; t < targets.size(); t++) {
		MeshInstance3D *target = Object::cast_to<MeshInstance3D>((Object *)targets[t]);
		if (target == nullptr) {
			continue;
		}
		for (int64_t i = 0; i < keys.size(); i++) {
			const int index = target->find_blend_shape_by_name(keys[i]);
			if (index >= 0) {
				target->set_blend_shape_value(index, (float)(double)face_values[keys[i]]);
			}
		}
	}
	landmarks_dirty_ms = ticks_ms(); // (the skin's landmarks follow once the sliders rest)
	update_feet_readout();
}

void HumanBodyLab::update_feet_readout() {
	if (feet_label == nullptr) {
		return;
	}
	const Array feet_keys = table("FEET_KEYS");
	if (feet_lengths.is_empty() && mesh != nullptr) {
		feet_lengths = HumanLabHair::measure_feet(mesh->get_mesh(), PackedStringArray(feet_keys));
	}
	if (!feet_lengths.has("")) {
		feet_label->set_text("Foot length: (no feet shapes in this body: rebuild with make_bodies.py)");
		return;
	}
	const double base = feet_lengths[""];
	double foot = base;
	for (int64_t i = 0; i < feet_keys.size(); i++) {
		const String key = feet_keys[i];
		if (feet_lengths.has(key)) {
			foot += (double)face_values.get(StringName(key), 0.0) * ((double)feet_lengths[key] - base);
		}
	}
	const double cm = foot * 100.0;
	char buffer[64];
	snprintf(buffer, sizeof(buffer), "Foot length %.1f cm, EU size %d", cm, (int)std::round(1.5 * (cm + 1.5)));
	feet_label->set_text(buffer);
}

// The skin's landmarks from the reshaped body. Baking every blend shape into the body costs about 50 ms, so it waits until the shapes have rested.
void HumanBodyLab::update_landmarks() {
	if (mesh == nullptr || material.is_null()) {
		return;
	}
	HumanLabSkin::set_face_frame(material, HumanLabHair::shaped_mesh(mesh)); // (the zones follow the reshaped face: the shader sees every shape applied)
	if (eyes_mesh != nullptr) {
		HumanLabSkin::set_eye_centre(material, HumanLabHair::shaped_mesh(eyes_mesh));
	}
	HumanLabSkin::set_joints(material, mesh, gender, garment_materials, rig_cache);
	if (brows_mesh != nullptr && eyes_mesh != nullptr) {
		build_generated_brows();
		build_generated_lashes();
	}
	// (the rebuilt brows go through apply(), which marks the shapes as changed: without this it rebuilt them again every 0.15 s, for ever)
	landmarks_dirty_ms = -1;
}

// The body hair (men only): HumanBodyHair grown on the base body, drawn with the head hair's material (marked like the beard).
void HumanBodyLab::rebuild_body_hair() {
	if (MeshInstance3D *old = body_hair_mesh) {
		old->queue_free();
	}
	body_hair_mesh = nullptr;
	if (gender != "Male" || mesh == nullptr || (double)body_hair.get("amount", 0.0) <= 0.0) {
		return;
	}
	if (clothes != "Underwear") {
		return; // (under the clothes the curly chest hair would poke through the shirt)
	}
	Dictionary params = HumanBodyHair::default_params();
	const Array keys = body_hair.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		params[keys[i]] = body_hair[keys[i]];
	}
	// the joints of the rest body (the hair carries the height / weight / muscle shapes itself)
	Dictionary joints;
	const String path = String("res://assets/models/humans/") + gender.to_lower() + String("_rig.json");
	if (FileAccess::file_exists(path)) {
		const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
		if (parsed.get_type() == Variant::DICTIONARY) {
			const Dictionary rig = parsed;
			const Array bones = rig["bones"];
			const Array heads = rig["head"];
			const char *names[][2] = { { "shoulder_l", "LeftArm" }, { "shoulder_r", "RightArm" }, { "elbow_l", "LeftForeArm" }, { "elbow_r", "RightForeArm" }, { "wrist_l", "LeftHand" }, { "wrist_r", "RightHand" },
				{ "hip_l", "LeftUpLeg" }, { "hip_r", "RightUpLeg" }, { "knee_l", "LeftLeg" }, { "knee_r", "RightLeg" }, { "ankle_l", "LeftFoot" }, { "ankle_r", "RightFoot" }, { "neck", "Neck" }, { "hips", "Hips" } };
			for (const auto &name : names) {
				const int64_t index = bones.find(String("mixamorig:") + String(name[1]));
				if (index >= 0) {
					const Array head = heads[index];
					joints[name[0]] = Vector3((real_t)(double)head[0], (real_t)(double)head[1], (real_t)(double)head[2]);
				}
			}
		}
	}
	// the nipples of the BASE body: the face frame cached on the base mesh
	const Ref<Mesh> base = mesh->get_mesh();
	const Dictionary frame = base->get_meta("lab_face_frame", Dictionary());
	if ((bool)frame.get(StringName("has_nipples"), false)) {
		const PackedVector3Array nipples = frame[StringName("nipples")];
		if (nipples.size() == 2) {
			joints["nipple_l"] = nipples[0];
			joints["nipple_r"] = nipples[1];
		}
	}
	params["joints"] = joints;
	const Dictionary built = HumanBodyHair::build_arrays(HumanHair::prepare(base), params);
	if (!built.has("arrays")) {
		return;
	}
	MeshInstance3D *made = memnew(MeshInstance3D);
	made->set_name("BodyHair");
	made->set_mesh(HumanHair::make_mesh(built));
	made->set_material_override(head_hair_material);
	body_hair_mesh = made;
	body->add_child(made);
	apply();
}

void HumanBodyLab::on_tab_changed(int64_t p_index, TabContainer *p_tabs) {
	// The Eyes, Brows, Hair, Beard and Face tabs are about the head: the camera goes to the face; the other tabs show the whole body.
	const String tab = p_tabs->get_child(p_index)->get_name();
	const bool wants_face = tab == "Eyes" || tab == "Brows" || tab == "Hair" || tab == "Beard" || tab == "Face";
	const bool wants_hair = tab == "Hair";
	beard_view = tab == "Beard";
	const bool was_feet = feet_view;
	feet_view = tab == "Feet";
	if (feet_view) {
		if (face_mode) {
			on_face_toggled(false);
		}
		distance = 1.0; // the Feet tab's camera: this far from the feet, looking at 7 cm from half a metre up
		look_y = 0.07;
		cam_y = 0.5;
		update_camera();
		return;
	}
	if (was_feet && !wants_face) {
		on_face_toggled(false); // (back to the whole body)
		return;
	}
	if (wants_face != face_mode) {
		face_hair = wants_hair;
		on_face_toggled(wants_face);
	} else if (wants_face) {
		face_hair = wants_hair;
		distance = beard_view ? 0.26 : (wants_hair ? 0.55 : 0.35);
		apply();
		update_camera();
	}
}

void HumanBodyLab::on_face_toggled(bool p_pressed) {
	face_mode = p_pressed;
	if (p_pressed) {
		distance = beard_view ? 0.26 : (face_hair ? 0.55 : 0.35); // camera distance (m): beard, hair, eyes and brows
	} else {
		distance = 3.6;
		cam_y = 1.0;
		look_y = 0.95;
	}
	apply();
	update_camera();
}

void HumanBodyLab::update_camera() {
	if (camera == nullptr) {
		return;
	}
	const Vector3 right(1, 0, 0);
	if (use_aim) {
		// in close on a point: a little above and in front of it, looking at it
		camera->set_position(aim + (Vector3(0.0f, 0.035f, 0.05f) * (real_t)(distance / 0.06)).rotated(right, (real_t)-pitch));
		camera->look_at(aim);
		return;
	}
	Vector3 centre(0.0f, (real_t)look_y, 0.0f);
	if (beard_view) {
		// the body turns about its own axis, the beard is in front of it: look at the beard's place so it stays in the middle whatever the yaw
		centre = Vector3(0.0f, (real_t)(look_y + beard_look_dy), 0.1f).rotated(Vector3(0, 1, 0), (real_t)yaw);
	}
	camera->set_position(centre + Vector3(0.0f, (real_t)(cam_y - look_y), (real_t)distance).rotated(right, (real_t)-pitch));
	camera->look_at(centre);
}
