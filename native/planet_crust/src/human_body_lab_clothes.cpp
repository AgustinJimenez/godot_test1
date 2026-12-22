// HumanBodyLab: the clothes, static and simulated.
#include "human_body_lab_native.h"

#include "cloth_setup_native.h"
#include "human_lab_cloth_native.h"
#include "human_lab_skin_native.h"

#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace godot;

namespace {

const char *CLOTH_BODY_SHAPES[] = { "height_tall", "height_short", "weight_heavy", "weight_light", "muscle_high", "muscle_low" };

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

} // namespace

// An outfit's name as the list has it (any case), or "Underwear"; an unknown one falls back to the first outfit.
String HumanBodyLab::clothes_name(const String &p_wanted) {
	if (clothes_list.is_empty()) {
		clothes_list = Array(ClothSetup::outfit_names());
		clothes_list.append("Underwear");
	}
	for (int64_t i = 0; i < clothes_list.size(); i++) {
		const String known = clothes_list[i];
		if (known.to_lower() == p_wanted.to_lower()) {
			return known;
		}
	}
	return clothes_list[0];
}

void HumanBodyLab::load_clothes() {
	stop_cloth();
	for (int64_t i = 0; i < garment_meshes.size(); i++) {
		MeshInstance3D *old = Object::cast_to<MeshInstance3D>((Object *)garment_meshes[i]);
		if (old != nullptr && body != nullptr && body->is_ancestor_of(old)) {
			Node *root = old;
			while (root != nullptr && root->get_parent() != body.get()) {
				root = root->get_parent();
			}
			if (root != nullptr) {
				root->queue_free();
			}
		}
	}
	garment_meshes = Array();
	garment_materials = Array();
	clothes = clothes_name(clothes);
	outfit = clothes == "Underwear" ? Dictionary() : ClothSetup::load_outfit(clothes);
	const String lower = gender.to_lower();
	auto glb_of = [this, &lower](const Dictionary &garment) {
		return String("res://assets/models/humans/") + lower + String("_") + String(outfit["name"]) + String("_") + String(garment["name"]) + String(".glb");
	};
	const Array listed = outfit.get("garments", Array());
	for (int64_t i = 0; i < listed.size(); i++) {
		const String glb = glb_of(listed[i]);
		if (!ResourceLoader::get_singleton()->exists(glb)) {
			// (an outfit listed before its garments are built, or built for the other body only: the underwear)
			UtilityFunctions::push_warning(String("Clothes: ") + glb + String(" is not built (tools/blender/build_outfit.py): the underwear instead"));
			clothes = "Underwear";
			outfit = Dictionary();
			break;
		}
	}
	const Array garments = outfit.get("garments", Array());
	const bool clothed = !garments.is_empty();
	if (underwear_mesh != nullptr) {
		underwear_mesh->set_visible(!clothed);
	}
	if (body != nullptr) {
		Vector3 at = body->get_position();
		at.y = 0.0f; // (barefoot on the ground; shoes lift it below)
		body->set_position(at);
	}
	if (!clothed || body == nullptr) {
		return;
	}
	for (int64_t i = 0; i < garments.size(); i++) {
		garment_materials.append(HumanLabCloth::garment_material(garments[i], outfit, gender, sun_dir));
	}
	apply_cloth_flaws();
	if (mesh != nullptr) {
		// (the new materials need the joints too: the wear at the elbows and knees, the bend wrinkles)
		HumanLabSkin::set_joints(material, mesh, gender, garment_materials, rig_cache);
	}
	for (int64_t i = 0; i < garments.size(); i++) {
		const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(glb_of(garments[i]));
		Node *piece = scene->instantiate();
		body->add_child(piece);
		MeshInstance3D *garment_mesh = first_mesh(piece);
		garment_mesh->set_material_override(garment_materials[i]);
		garment_meshes.append(garment_mesh);
	}
	ClothSetup::apply_covered(garments, garment_meshes, garment_materials); // (under-layers drawn in where a higher one covers them)
	Vector3 at = body->get_position();
	at.y = (real_t)ClothSetup::footwear_lift(garments); // (in shoes, standing on their soles)
	body->set_position(at);
	apply_bump_debug();
	cloth_shape_key = String();
	cloth_restart_ms = ticks_ms() + 100; // (after the shapes are set on the new pieces)
}

void HumanBodyLab::on_bump_debug_toggled(bool p_on) {
	bump_debug = p_on;
	for (int64_t i = 0; i < bump_checks.size(); i++) {
		if (CheckBox *check = Object::cast_to<CheckBox>(ObjectDB::get_instance((uint64_t)(int64_t)bump_checks[i]))) {
			check->set_pressed_no_signal(p_on);
		}
	}
	apply_bump_debug();
}

// The bump heatmap on every garment (or off): computed per garment the first time, then a shader switch.
void HumanBodyLab::apply_bump_debug() {
	for (int64_t i = 0; i < garment_materials.size(); i++) {
		const Ref<ShaderMaterial> cloth = garment_materials[i];
		if (bump_debug && !cloth->has_meta("bump_tex") && i < garment_meshes.size()) {
			MeshInstance3D *piece = Object::cast_to<MeshInstance3D>((Object *)garment_meshes[i]);
			if (piece != nullptr) {
				const Ref<ImageTexture> texture = ClothSetup::bump_texture(piece->get_mesh(), bump_passes);
				cloth->set_meta("bump_tex", texture);
				cloth->set_shader_parameter("bump_debug_tex", texture);
				cloth->set_shader_parameter("bump_debug_width", ClothSetup::covered_tex_width());
			}
		}
		cloth->set_shader_parameter("bump_debug", bump_debug ? 1.0 : 0.0);
		cloth->set_shader_parameter("bump_debug_range", bump_range);
	}
	if (cloth_rig != nullptr) {
		cloth_restart_ms = ticks_ms() + 400; // (the simulated pieces draw with copies of these materials)
	}
}

void HumanBodyLab::apply_cloth_flaws() {
	for (int64_t i = 0; i < garment_materials.size(); i++) {
		const Ref<ShaderMaterial> cloth = garment_materials[i];
		cloth->set_shader_parameter("flaw_seed", (double)cloth_flaws["seed"] + (double)i * 7.3); // (each garment its own flaws)
		cloth->set_shader_parameter("imperfection", (double)cloth_flaws["imperfection"]);
		cloth->set_shader_parameter("wear", (double)cloth_flaws["wear"]);
	}
	if (cloth_rig != nullptr) {
		cloth_restart_ms = ticks_ms() + 400;
	}
}

void HumanBodyLab::on_cloth_flaw_changed(double p_value, const String &p_key) {
	cloth_flaws[p_key] = p_value;
	apply_cloth_flaws();
}

void HumanBodyLab::on_new_flaws() {
	cloth_flaws["seed"] = (double)(UtilityFunctions::randi() % 10000);
	apply_cloth_flaws();
}

void HumanBodyLab::on_cloth_toggled(bool p_on) {
	cloth_sim = p_on;
	restart_cloth();
}

void HumanBodyLab::on_bump_range_changed(double p_value) {
	bump_range = p_value * 0.001;
	apply_bump_debug();
}

void HumanBodyLab::on_bump_passes_changed(double p_value) {
	bump_passes = std::max((int64_t)std::round(p_value), (int64_t)1);
	bump_recompute_ms = ticks_ms() + 300;
}

void HumanBodyLab::stop_cloth() {
	for (int64_t i = 0; i < cloth_solvers.size(); i++) {
		if (Node *solver = Object::cast_to<Node>((Object *)cloth_solvers[i])) {
			solver->queue_free();
		}
	}
	cloth_solvers = Array();
	cloth_pieces = Array();
	if (Node3D *rig = cloth_rig) {
		rig->queue_free();
	}
	cloth_rig = nullptr;
	cloth_restart_ms = -1;
}

// Only the garments simulated as cloth (the shoes follow the skeleton: they stay static meshes).
void HumanBodyLab::restart_cloth() {
	stop_cloth();
	const Array all = outfit.get("garments", Array());
	Array simulated;
	Array materials;
	std::vector<bool> is_simulated(all.size(), false);
	for (int64_t i = 0; i < all.size(); i++) {
		if (ClothSetup::is_simulated(all[i])) {
			is_simulated[i] = true;
			simulated.append(all[i]);
		}
	}
	const bool simulate = cloth_sim && body != nullptr && !simulated.is_empty() && garment_meshes.size() == all.size();
	for (int64_t i = 0; i < garment_meshes.size(); i++) {
		MeshInstance3D *piece = Object::cast_to<MeshInstance3D>((Object *)garment_meshes[i]);
		if (piece != nullptr) {
			piece->set_visible(!(simulate && i < all.size() && is_simulated[i]));
		}
	}
	if (!simulate) {
		return;
	}
	for (int64_t i = 0; i < all.size(); i++) {
		if (is_simulated[i]) {
			materials.append(garment_materials[i]);
		}
	}
	Dictionary weights;
	for (const char *shape : CLOTH_BODY_SHAPES) {
		weights[StringName(shape)] = (double)mesh->get_blend_shape_value(mesh->find_blend_shape_by_name(shape));
	}
	cloth_shape_key = cloth_key(weights);
	const Dictionary started = HumanLabCloth::start(body, gender, String(outfit["name"]), simulated, materials, weights);
	cloth_rig = Object::cast_to<Node3D>((Object *)started["rig"]);
	cloth_pieces = started["pieces"];
	cloth_solvers = started["solvers"];
}

String HumanBodyLab::cloth_key(const Dictionary &p_weights) const {
	String key;
	for (const char *shape : CLOTH_BODY_SHAPES) {
		char buffer[32];
		snprintf(buffer, sizeof(buffer), "%.4f", (double)p_weights.get(StringName(shape), 0.0));
		key += String(key.is_empty() ? "" : ",") + String(buffer);
	}
	return key;
}

void HumanBodyLab::on_clothes_selected(int64_t p_index) {
	clothes = clothes_list[p_index];
	load_clothes();
	apply_face_shapes(); // (the new pieces start with no shape set)
	apply();
	rebuild_body_hair();
}

void HumanBodyLab::on_body_hair_changed(double p_value, const String &p_key) {
	body_hair[p_key] = p_value;
	body_hair_dirty_ms = ticks_ms();
}

void HumanBodyLab::on_body_hair_length_changed(double p_value) {
	body_hair["length"] = p_value / 1000.0;
	body_hair_dirty_ms = ticks_ms();
}
