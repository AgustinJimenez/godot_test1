#include "human_lab_tools_native.h"

#include "bakers_native.h"
#include "flora_meshes_native.h"
#include "planet_support_native.h"
#include "plant_species_native.h"
#include "species_registry_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/fast_noise_lite.hpp>
#include <godot_cpp/classes/gradient.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/noise_texture2d.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace godot;

namespace {

const double kTau = 6.283185307179586476925286766559;

Ref<StandardMaterial3D> unshaded(const Color &p_color) {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_albedo(p_color);
	return material;
}

Ref<SphereMesh> dot_mesh(double p_radius, int p_segments, const Ref<StandardMaterial3D> &p_material) {
	Ref<SphereMesh> dot;
	dot.instantiate();
	dot->set_radius(p_radius);
	dot->set_height(p_radius * 2.0);
	dot->set_radial_segments(p_segments);
	dot->set_rings(3);
	dot->set_material(p_material);
	return dot;
}

MultiMeshInstance3D *instanced(const Ref<MultiMesh> &p_multi) {
	MultiMeshInstance3D *node = memnew(MultiMeshInstance3D);
	node->set_multimesh(p_multi);
	return node;
}

} // namespace

void HumanLabTools::_bind_methods() {
	const StringName cls = "HumanLabTools";
	ClassDB::bind_static_method(cls, D_METHOD("follicles", "hair_mesh"), &HumanLabTools::follicles);
	ClassDB::bind_static_method(cls, D_METHOD("guide_count", "hair_mesh"), &HumanLabTools::guide_count);
	ClassDB::bind_static_method(cls, D_METHOD("beard_follicles", "hair_mesh"), &HumanLabTools::beard_follicles);
	ClassDB::bind_static_method(cls, D_METHOD("beard_area", "hair_mesh"), &HumanLabTools::beard_area);
	ClassDB::bind_static_method(cls, D_METHOD("scalp_debug", "hair_mesh"), &HumanLabTools::scalp_debug);
	ClassDB::bind_static_method(cls, D_METHOD("build_forest", "host", "root", "bake_bark"), &HumanLabTools::build_forest);
}

int64_t HumanLabTools::guide_count(const Ref<Mesh> &p_hair) {
	return p_hair.is_valid() ? (int64_t)p_hair->get_meta("hair_guide_count", 0) : 0;
}

MultiMeshInstance3D *HumanLabTools::follicles(const Ref<Mesh> &p_hair) {
	const int64_t count = guide_count(p_hair);
	if (count == 0) {
		return nullptr;
	}
	const PackedVector3Array guides = p_hair->get_meta("hair_guides", PackedVector3Array());
	const int64_t steps = p_hair->get_meta("hair_guide_steps", 1);
	Ref<MultiMesh> multi;
	multi.instantiate();
	multi->set_transform_format(MultiMesh::TRANSFORM_3D);
	multi->set_mesh(dot_mesh(0.0016, 6, unshaded(Color(0.05f, 0.9f, 1.0f))));
	multi->set_instance_count((int32_t)count);
	for (int64_t g = 0; g < count; g++) {
		multi->set_instance_transform((int32_t)g, Transform3D(Basis(), guides[g * steps]));
	}
	return instanced(multi);
}

MultiMeshInstance3D *HumanLabTools::beard_follicles(const Ref<Mesh> &p_hair) {
	if (p_hair.is_null()) {
		return nullptr;
	}
	const PackedVector3Array roots = p_hair->get_meta("hair_beard_roots", PackedVector3Array());
	if (roots.size() == 0) {
		return nullptr;
	}
	Ref<MultiMesh> multi;
	multi.instantiate();
	multi->set_transform_format(MultiMesh::TRANSFORM_3D);
	multi->set_mesh(dot_mesh(0.0007, 5, unshaded(Color(1.0f, 0.55f, 0.05f))));
	multi->set_instance_count((int32_t)roots.size());
	for (int64_t f = 0; f < roots.size(); f++) {
		multi->set_instance_transform((int32_t)f, Transform3D(Basis(), roots[f]));
	}
	return instanced(multi);
}

MeshInstance3D *HumanLabTools::beard_area(const Ref<Mesh> &p_hair) {
	if (p_hair.is_null()) {
		return nullptr;
	}
	const PackedVector3Array points = p_hair->get_meta("hair_beard_area", PackedVector3Array());
	if (points.size() == 0) {
		return nullptr;
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = points;
	arrays[Mesh::ARRAY_COLOR] = p_hair->get_meta("hair_beard_area_colors", PackedColorArray());
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	const Ref<StandardMaterial3D> material = unshaded(Color(1, 1, 1));
	material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	material->set_flag(BaseMaterial3D::FLAG_SRGB_VERTEX_COLOR, true);
	material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	mesh->surface_set_material(0, material);
	MeshInstance3D *node = memnew(MeshInstance3D);
	node->set_mesh(mesh);
	return node;
}

// The regions are worked out from where a root is in the head's own box (front / back, height, side), so they follow the head size.
Node3D *HumanLabTools::scalp_debug(const Ref<Mesh> &p_hair) {
	const int64_t count = guide_count(p_hair);
	if (count == 0) {
		return nullptr;
	}
	const PackedVector3Array guides = p_hair->get_meta("hair_guides", PackedVector3Array());
	const int64_t steps = p_hair->get_meta("hair_guide_steps", 1);
	if (steps < 2) {
		return nullptr;
	}
	Vector3 low(1e9f, 1e9f, 1e9f);
	Vector3 high(-1e9f, -1e9f, -1e9f);
	for (int64_t g = 0; g < count; g++) {
		const Vector3 root = guides[g * steps];
		low = low.min(root);
		high = high.max(root);
	}
	const double centre_z = 0.5 * ((double)low.z + (double)high.z);
	const double half_depth = 0.5 * ((double)high.z - (double)low.z);
	const double half_width = std::max(std::abs((double)low.x), std::abs((double)high.x));
	Vector3 crown;
	int64_t crown_count = 0;
	for (int64_t g = 0; g < count; g++) {
		const Vector3 root = guides[g * steps];
		if (root.y > (double)high.y - 0.012) {
			crown += root;
			crown_count++;
		}
	}
	if (crown_count > 0) {
		crown /= (real_t)crown_count;
	}
	if (p_hair->has_meta("hair_crown")) {
		crown = p_hair->get_meta("hair_crown"); // (the crown the builder uses)
	}
	const Ref<StandardMaterial3D> dot_material = unshaded(Color(1, 1, 1));
	dot_material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	dot_material->set_flag(BaseMaterial3D::FLAG_SRGB_VERTEX_COLOR, true);
	Ref<MultiMesh> multi;
	multi.instantiate();
	multi->set_transform_format(MultiMesh::TRANSFORM_3D);
	multi->set_use_colors(true);
	multi->set_mesh(dot_mesh(0.0013, 5, dot_material));
	multi->set_instance_count((int32_t)count);
	PackedVector3Array lines;
	for (int64_t g = 0; g < count; g++) {
		const Vector3 root = guides[g * steps];
		const double u = ((double)root.z - centre_z) / std::max(half_depth, 0.001); // +1 front .. -1 back
		const double h = ((double)root.y - (double)low.y) / std::max((double)high.y - (double)low.y, 0.001); // 0 lowest root .. 1 top
		const double side = std::abs((double)root.x) / std::max(half_width, 0.001); // 0 middle .. 1 side
		const double crown_distance = Vector2(root.x - crown.x, root.z - crown.z).length();
		Color colour(1.0f, 0.9f, 0.3f); // parietal
		if (crown_distance < 0.035) {
			colour = Color(0.9f, 0.3f, 0.85f); // vertex / crown whorl
		} else if (u < -0.35 && h < 0.2) {
			colour = Color(1.0f, 0.55f, 0.7f); // nape
		} else if (u < -0.2 && h < 0.55) {
			colour = Color(0.3f, 0.5f, 0.95f); // occipital
		} else if (side > 0.72 && h < 0.55 && u > 0.1) {
			colour = Color(0.55f, 0.9f, 0.3f); // temples
		} else if (side > 0.72 && h < 0.6) {
			colour = Color(0.3f, 0.85f, 0.6f); // temporal
		} else if (u > 0.35 && h < 0.45) {
			colour = Color(0.45f, 0.75f, 1.0f); // frontal hairline
		} else if (u > 0.05) {
			colour = Color(0.7f, 0.4f, 0.95f); // frontal top
		}
		multi->set_instance_transform((int32_t)g, Transform3D(Basis(), root));
		multi->set_instance_color((int32_t)g, colour);
		if (g % 14 == 0) {
			const Vector3 direction = (guides[g * steps + std::min((int64_t)4, steps - 1)] - root).normalized();
			const Vector3 tip = root + direction * 0.03f;
			lines.push_back(root);
			lines.push_back(tip);
			const Vector3 side_direction = direction.cross(Vector3(0, 1, 0)).normalized() * 0.004f; // (a small head for the arrow)
			lines.push_back(tip);
			lines.push_back(tip - direction * 0.006f + side_direction);
			lines.push_back(tip);
			lines.push_back(tip - direction * 0.006f - side_direction);
		}
	}
	Node3D *node = memnew(Node3D);
	node->add_child(instanced(multi));
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = lines;
	Ref<ArrayMesh> line_mesh;
	line_mesh.instantiate();
	line_mesh->add_surface_from_arrays(Mesh::PRIMITIVE_LINES, arrays);
	line_mesh->surface_set_material(0, unshaded(Color(1.0f, 1.0f, 1.0f)));
	MeshInstance3D *line_node = memnew(MeshInstance3D);
	line_node->set_mesh(line_mesh);
	node->add_child(line_node);
	return node;
}

// A grass clearing with trees around it (the planet's own plant species, realistic meshes), shrubs, ferns and tall grass near its edge. Nothing stands within
// 6 m, so no tree shadow crosses the body (the sun's shadow reaches only a short way, to stay sharp on the head).
void HumanLabTools::build_forest(Node *p_host, Node3D *p_root, bool p_bake_bark) {
	MeshInstance3D *ground = memnew(MeshInstance3D);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2(240.0f, 240.0f));
	ground->set_mesh(plane);
	ground->set_position(Vector3(0.0f, -0.002f, 0.0f));
	Ref<StandardMaterial3D> ground_material;
	ground_material.instantiate();
	Ref<FastNoiseLite> noise;
	noise.instantiate();
	noise->set_frequency(0.02);
	Ref<NoiseTexture2D> noise_texture;
	noise_texture.instantiate();
	noise_texture->set_noise(noise);
	noise_texture->set_seamless(true);
	Ref<Gradient> ramp; // patches of grass, dry grass and soil
	ramp.instantiate();
	ramp->set_color(0, Color(0.2f, 0.27f, 0.11f));
	ramp->set_color(1, Color(0.36f, 0.38f, 0.18f));
	ramp->add_point(0.75, Color(0.33f, 0.28f, 0.17f));
	noise_texture->set_color_ramp(ramp);
	ground_material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, noise_texture);
	ground_material->set_uv1_scale(Vector3(24.0f, 24.0f, 1.0f));
	ground_material->set_roughness(0.95);
	ground->set_material_override(ground_material);
	p_root->add_child(ground);

	WorldWind::set_realism(1.0);
	if (p_bake_bark) {
		// the barks are drawn once into the plants' shader, as the planet does when it starts (white trunks till then)
		PlanetBarkBake *bark = memnew(PlanetBarkBake);
		p_host->add_child(bark);
		bark->call("run");
	}
	const Ref<SpeciesRegistry> registry = SpeciesRegistry::create(7, 36);
	std::vector<Ref<PlantSpecies>> trees;
	std::vector<Ref<PlantSpecies>> undergrowth;
	const Array species = registry->get_species();
	for (int64_t i = 0; i < species.size(); i++) {
		const Ref<PlantSpecies> one = species[i];
		if (one->get_form() == PlantSpecies::CONIFER || one->get_form() == PlantSpecies::BROADLEAF) {
			trees.push_back(one);
		} else if (one->get_form() == PlantSpecies::SHRUB || one->get_form() == PlantSpecies::TALL_GRASS || one->get_form() == PlantSpecies::FERN) {
			undergrowth.push_back(one);
		}
	}
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(11);
	auto add_plant = [&](const Ref<PlantSpecies> &p_species, const Vector3 &p_at, double p_size) {
		MeshInstance3D *instance = memnew(MeshInstance3D);
		const int variant = (int)(rng->randi() % (uint32_t)std::max((int64_t)p_species->get_variants(), (int64_t)1));
		instance->set_mesh(registry->mesh(p_species->get_id(), variant, true));
		instance->set_material_override(FloraMeshes::material());
		instance->set_position(p_at);
		instance->set_rotation(Vector3(0.0f, (real_t)(rng->randf() * kTau), 0.0f));
		instance->set_scale(Vector3(1, 1, 1) * (real_t)p_size);
		p_root->add_child(instance);
	};
	std::vector<Vector2> placed;
	int tries = 0;
	while (placed.size() < 70 && tries < 2000 && !trees.empty()) {
		tries++;
		const double angle = rng->randf() * kTau;
		const double distance = 15.0 + std::pow((double)rng->randf(), 0.7) * 45.0;
		const Vector2 spot = Vector2((real_t)std::cos(angle), (real_t)std::sin(angle)) * (real_t)distance;
		bool free = true;
		for (const Vector2 &other : placed) {
			if (other.distance_to(spot) < 4.0) {
				free = false;
				break;
			}
		}
		if (!free) {
			continue;
		}
		placed.push_back(spot);
		const Ref<PlantSpecies> tree = trees[rng->randi() % (uint32_t)trees.size()];
		const double size = rng->randf_range(0.8, 1.2);
		add_plant(tree, Vector3(spot.x, 0.0f, spot.y), size);
	}
	for (int i = 0; i < 60 && !undergrowth.empty(); i++) {
		const double angle = rng->randf() * kTau;
		const double distance = rng->randf_range(6.0, 16.0);
		const Vector2 spot = Vector2((real_t)std::cos(angle), (real_t)std::sin(angle)) * (real_t)distance;
		const Ref<PlantSpecies> plant = undergrowth[rng->randi() % (uint32_t)undergrowth.size()];
		const double size = rng->randf_range(0.8, 1.3);
		add_plant(plant, Vector3(spot.x, 0.0f, spot.y), size);
	}
}
