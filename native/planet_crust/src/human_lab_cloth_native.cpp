#include "human_lab_cloth_native.h"

#include "cloth_setup_native.h"
#include "human_lab_hair_native.h"
#include "human_rig_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

namespace {

MeshInstance3D *first_mesh(Node *p_root) {
	MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(p_root);
	if (mesh != nullptr) {
		return mesh;
	}
	for (int i = 0; i < p_root->get_child_count(); i++) {
		MeshInstance3D *found = first_mesh(p_root->get_child(i));
		if (found != nullptr) {
			return found;
		}
	}
	return nullptr;
}

Node *instantiate(const String &p_path) {
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_path);
	return scene.is_valid() ? scene->instantiate() : nullptr;
}

double debug_arg(const String &p_prefix, double p_fallback) {
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	for (int i = 0; i < args.size(); i++) {
		if (args[i].begins_with(p_prefix)) {
			return args[i].trim_prefix(p_prefix).to_float();
		}
	}
	return p_fallback;
}

String from(Node *p_base, Node *p_node) {
	return String("../") + String(p_base->get_path_to(p_node));
}

} // namespace

void HumanLabCloth::_bind_methods() {
	const StringName cls = "HumanLabCloth";
	ClassDB::bind_static_method(cls, D_METHOD("garment_material", "garment", "outfit", "gender", "sun_dir"), &HumanLabCloth::garment_material);
	ClassDB::bind_static_method(cls, D_METHOD("start", "body", "gender", "outfit_name", "garments", "materials", "weights"), &HumanLabCloth::start);
}

// The clothes shader with its material's look (materials.json: wool's thicker yarn, ...) and the outfit's colour.
Ref<ShaderMaterial> HumanLabCloth::garment_material(const Dictionary &p_garment, const Dictionary &p_outfit, const String &p_gender, const Vector3 &p_sun_dir) {
	Ref<ShaderMaterial> cloth;
	cloth.instantiate();
	const Ref<Shader> shader = ResourceLoader::get_singleton()->load(ClothSetup::shader_path(p_garment));
	cloth->set_shader(shader);
	const Dictionary materials = ClothSetup::materials();
	const Dictionary material = materials.get(String(p_garment.get("material", "linen")), Dictionary());
	const Dictionary look = material.get("look", Dictionary());
	const Array keys = look.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		cloth->set_shader_parameter(StringName(String(keys[i])), (double)look[keys[i]]);
	}
	const Dictionary colours = p_outfit.get("colours", Dictionary());
	const Dictionary by_gender = colours.get(p_garment["name"], Dictionary());
	Array fallback;
	fallback.append(0.6);
	fallback.append(0.55);
	fallback.append(0.45);
	const Array colour = by_gender.get(p_gender.to_lower(), fallback);
	cloth->set_shader_parameter("cloth_color", Color((float)(double)colour[0], (float)(double)colour[1], (float)(double)colour[2]));
	cloth->set_shader_parameter("sun_dir_world", p_sun_dir);
	return cloth;
}

Dictionary HumanLabCloth::start(Node3D *p_body, const String &p_gender, const String &p_outfit_name, const Array &p_garments, const Array &p_materials, const Dictionary &p_weights) {
	Dictionary out;
	Array solvers;
	Array pieces;
	out["solvers"] = solvers;
	out["pieces"] = pieces;
	const String gender = p_gender.to_lower();
	const String base = String("res://assets/models/humans/") + gender + String("_");
	Node3D *rig_node = Object::cast_to<Node3D>(instantiate(base + String("rigged.glb")));
	out["rig"] = rig_node;
	if (rig_node == nullptr) {
		return out;
	}
	rig_node->set_name("ClothRig");
	p_body->add_child(rig_node);
	const TypedArray<Node> skeletons = rig_node->find_children("*", "Skeleton3D", true, false);
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>((Object *)skeletons[0]);
	MeshInstance3D *collider = nullptr;
	int64_t largest = -1;
	const TypedArray<Node> meshes = rig_node->find_children("*", "MeshInstance3D", true, false);
	for (int64_t i = 0; i < meshes.size(); i++) {
		MeshInstance3D *candidate = Object::cast_to<MeshInstance3D>((Object *)meshes[i]);
		const Ref<ArrayMesh> mesh = candidate->get_mesh();
		const int64_t count = mesh->surface_get_array_len(0);
		candidate->set_visible(false);
		if (count > largest) { // (the male rigged glb carries a small extra mesh: the body is the largest)
			largest = count;
			collider = candidate;
		}
	}
	for (int64_t i = 0; i < p_garments.size(); i++) {
		const Dictionary garment = p_garments[i];
		Node *scene = instantiate(String("res://assets/models/humans/") + gender + String("_") + p_outfit_name + String("_") + String(garment["name"]) + String(".glb"));
		MeshInstance3D *piece = first_mesh(scene);
		piece->get_parent()->remove_child(piece);
		memdelete(scene);
		piece->set_name(String(garment["name"]) + String("Sim"));
		skeleton->add_child(piece);
		HumanRig::attach_skinned(piece, collider, skeleton);
		pieces.append(piece);
	}
	Array skinned;
	skinned.append(collider);
	skinned.append_array(pieces);
	const Array shapes = p_weights.keys();
	for (int64_t t = 0; t < skinned.size(); t++) {
		MeshInstance3D *target = Object::cast_to<MeshInstance3D>((Object *)skinned[t]);
		for (int64_t s = 0; s < shapes.size(); s++) {
			const int index = target->find_blend_shape_by_name(shapes[s]);
			if (index >= 0) {
				target->set_blend_shape_value(index, (float)(double)p_weights[shapes[s]]);
			}
		}
	}
	Ref<HumanRig> rig;
	rig.instantiate();
	if (!rig->setup(skeleton, skinned, HumanRig::load_data(base + String("rig.json")))) {
		ERR_PRINT("cloth: HumanRig.setup failed");
		return out;
	}
	rig->apply(p_weights); // (the bones and the skin binds follow the shapes)
	for (int64_t t = 0; t < skinned.size(); t++) {
		MeshInstance3D *target = Object::cast_to<MeshInstance3D>((Object *)skinned[t]);
		target->set_mesh(HumanLabHair::baked_mesh(target));
	}
	const Ref<Script> solver_script = ResourceLoader::get_singleton()->load("res://addons/godot_gpu_cloth/src/gpu_cloth_solver.gd");
	if (solver_script.is_null()) {
		return out;
	}
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	for (int64_t i = 0; i < p_garments.size(); i++) {
		const Dictionary garment = p_garments[i];
		Object *solver = Ref<Script>(solver_script)->call("new");
		Object::cast_to<Node>(solver)->set_name(String(garment["name"]) + String("Cloth"));
		ClothSetup::configure(solver, garment);
		solver->set("cloth_material", p_materials[i]);
		// (debug switches: a bone's capsule shrunk, the peers' resolution)
		for (int a = 0; a < args.size(); a++) {
			if (args[a].begins_with("--cloth-no-capsule=")) {
				Dictionary overrides = solver->get("auto_collider_bone_overrides");
				overrides[String("mixamorig_") + args[a].trim_prefix("--cloth-no-capsule=")] = Vector2(0.0f, 0.1f);
				solver->set("auto_collider_bone_overrides", overrides);
			}
		}
		solver->set("peer_collider_voxel_resolution", (int64_t)debug_arg("--cloth-peer-res=", 8));
		solvers.append(solver);
	}
	// (paths set before the solvers enter the tree: they start on their own _ready)
	for (int64_t i = 0; i < solvers.size(); i++) {
		Object *solver = solvers[i];
		solver->set("target_mesh", NodePath(from(rig_node, Object::cast_to<Node>((Object *)pieces[i]))));
		solver->set("skeleton", NodePath(from(rig_node, skeleton)));
		solver->set("body_mesh", NodePath(from(rig_node, collider)));
	}
	if (!args.has("--cloth-peers=off")) {
		ClothSetup::connect_peers(solvers);
	}
	for (int64_t i = 0; i < solvers.size(); i++) {
		rig_node->add_child(Object::cast_to<Node>((Object *)solvers[i]));
	}
	return out;
}
