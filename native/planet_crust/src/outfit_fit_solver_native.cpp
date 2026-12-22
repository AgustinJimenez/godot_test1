#include "outfit_fit_solver_native_internal.h"

namespace {

String display_name(const String &p_node_name, const Dictionary &p_surface, int64_t p_component, const PackedInt32Array &p_indices, int64_t p_accessory) {
	if (p_node_name.contains("Male_Peasant_Body")) {
		const PackedVector3Array vertices = p_surface["base_vertices"];
		AABB bounds;
		bool has_bounds = false;
		for (int64_t i = 0; i < p_indices.size(); i++) {
			const AABB point(vertices[p_indices[i]], Vector3());
			bounds = has_bounds ? bounds.merge(point) : point;
			has_bounds = true;
		}
		if (bounds.size.y > 0.3) {
			return "Shirt";
		}
		if (p_indices.size() > 500) {
			return "Leather belt";
		}
		if (p_indices.size() > 100) {
			return "Metal buckle";
		}
		return String("Accessory ") + String::num_int64(p_accessory);
	}
	return String("Piece ") + String::num_int64(p_component + 1) + String(" (") + String::num_int64(p_indices.size()) + String(" vertices)");
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitComponents

void OutfitFitComponents::_bind_methods() {
	const StringName cls = "OutfitFitComponents";
	ClassDB::bind_static_method(cls, D_METHOD("clothing_surfaces", "mesh_states"), &OutfitFitComponents::clothing_surfaces);
	ClassDB::bind_static_method(cls, D_METHOD("surface_components", "mesh_states", "mesh_key", "surface_index"), &OutfitFitComponents::surface_components);
	ClassDB::bind_static_method(cls, D_METHOD("vertex_indices", "mesh_states", "mesh_key", "surface_index", "component_index"), &OutfitFitComponents::vertex_indices);
	ClassDB::bind_static_method(cls, D_METHOD("vertex_set", "surface", "component_index"), &OutfitFitComponents::vertex_set);
	ClassDB::bind_static_method(cls, D_METHOD("is_clothing_surface", "material"), &OutfitFitComponents::is_clothing_surface);
	ClassDB::bind_static_method(cls, D_METHOD("dot_material", "color"), &OutfitFitComponents::dot_material);
	ClassDB::bind_static_method(cls, D_METHOD("rebuild_preview_mesh", "source", "surfaces", "mesh_key", "clipping_colors", "visualize_clipping", "isolation", "deform_vertices"), &OutfitFitComponents::rebuild_preview_mesh);
	ClassDB::bind_static_method(cls, D_METHOD("source_surface_index", "mesh", "rendered_surface_index"), &OutfitFitComponents::source_surface_index);
	ClassDB::bind_static_method(cls, D_METHOD("synchronize_auto_offset_seams", "mesh_states", "auto_surface_offsets", "filter_mesh", "filter_surface"), &OutfitFitComponents::synchronize_auto_offset_seams, DEFVAL(String()), DEFVAL(-1));
	ClassDB::bind_static_method(cls, D_METHOD("synchronize_auto_offset_constraints", "mesh_states", "auto_surface_offsets", "filter_mesh", "filter_surface"), &OutfitFitComponents::synchronize_auto_offset_constraints, DEFVAL(String()), DEFVAL(-1));
	ClassDB::bind_static_method(cls, D_METHOD("center", "mesh_states", "mesh_key", "surface_index", "component_index"), &OutfitFitComponents::center);
}

TypedArray<Dictionary> OutfitFitComponents::clothing_surfaces(const Dictionary &p_mesh_states) {
	TypedArray<Dictionary> result;
	const Array keys = p_mesh_states.keys();
	for (int64_t k = 0; k < keys.size(); k++) {
		const String mesh_key = keys[k];
		const Dictionary state = p_mesh_states[keys[k]];
		MeshInstance3D *mesh = mesh_of(state.get("node", Variant()));
		const String node_name = mesh != nullptr ? String(mesh->get_name()).trim_suffix(":Mesh") : String();
		const Array surfaces = state["surfaces"];
		int cloth = 0;
		for (int64_t s = 0; s < surfaces.size(); s++) {
			if ((bool)((Dictionary)surfaces[s]).get("is_clothing", false)) {
				cloth++;
			}
		}
		for (int64_t s = 0; s < surfaces.size(); s++) {
			const Dictionary surface = surfaces[s];
			if (!(bool)surface.get("is_clothing", false)) {
				continue;
			}
			const Ref<Material> material = surface.get("material", Variant());
			const String material_name = material.is_valid() ? material->get_name() : String();
			const String surface_name = surface.get("name", "");
			String display = !node_name.is_empty() ? node_name : material_name;
			if (display.is_empty()) {
				display = String("Surface ") + String::num_int64(s);
			}
			if (cloth > 1 && !surface_name.is_empty()) {
				display += String(" / ") + surface_name;
			}
			Dictionary entry;
			entry["name"] = display;
			entry["mesh_key"] = mesh_key;
			entry["surface_index"] = s;
			result.append(entry);
		}
	}
	return result;
}

TypedArray<Dictionary> OutfitFitComponents::surface_components(const Dictionary &p_mesh_states, const String &p_mesh_key, int64_t p_surface) {
	TypedArray<Dictionary> result;
	const Dictionary surface = surface_of(p_mesh_states, p_mesh_key, p_surface);
	if (surface.is_empty()) {
		return result;
	}
	const Dictionary state = p_mesh_states[p_mesh_key];
	MeshInstance3D *mesh = mesh_of(state.get("node", Variant()));
	const String node_name = mesh != nullptr ? String(mesh->get_name()) : String();
	const Array components = surface.get("components", Array());
	int64_t accessory = 1;
	for (int64_t c = 0; c < components.size(); c++) {
		const PackedInt32Array indices = ((Dictionary)components[c])["vertex_indices"];
		const String name = display_name(node_name, surface, c, indices, accessory);
		if (name.begins_with("Accessory")) {
			accessory++;
		}
		Dictionary entry;
		entry["name"] = name;
		entry["component_index"] = c;
		entry["vertex_count"] = indices.size();
		result.append(entry);
	}
	return result;
}

PackedInt32Array OutfitFitComponents::vertex_indices(const Dictionary &p_mesh_states, const String &p_mesh_key, int64_t p_surface, int64_t p_component) {
	const Dictionary surface = surface_of(p_mesh_states, p_mesh_key, p_surface);
	if (surface.is_empty()) {
		return PackedInt32Array();
	}
	const Array components = surface.get("components", Array());
	if (p_component < 0 || p_component >= components.size()) {
		return PackedInt32Array();
	}
	return ((Dictionary)components[p_component])["vertex_indices"];
}

Dictionary OutfitFitComponents::vertex_set(const Dictionary &p_surface, int64_t p_component) {
	Dictionary result;
	if (p_component < 0) {
		return result;
	}
	const Array components = p_surface.get("components", Array());
	if (p_component >= components.size()) {
		return result;
	}
	const PackedInt32Array indices = ((Dictionary)components[p_component])["vertex_indices"];
	for (int64_t i = 0; i < indices.size(); i++) {
		result[(int64_t)indices[i]] = true;
	}
	return result;
}

bool OutfitFitComponents::is_clothing_surface(const Ref<Material> &p_material) {
	if (p_material.is_null()) {
		return true;
	}
	const String name = p_material->get_name().to_lower();
	return !name.contains("regular_male") && !name.contains("regular_female");
}

Ref<StandardMaterial3D> OutfitFitComponents::dot_material(const Color &p_color) {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(p_color);
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_flag(BaseMaterial3D::FLAG_DONT_RECEIVE_SHADOWS, true);
	return material;
}

Dictionary OutfitFitComponents::rebuild_preview_mesh(const Ref<Mesh> &p_source, Array p_surfaces, const String &p_mesh_key, const Dictionary &p_clipping_colors, bool p_visualize_clipping,
		const Dictionary &p_isolation, const Callable &p_deform_vertices) {
	for (int64_t s = 0; s < p_surfaces.size(); s++) {
		Dictionary surface = p_surfaces[s];
		PackedVector3Array base = surface["base_vertices"];
		Variant vertices = base.duplicate();
		if ((bool)surface["is_clothing"]) {
			vertices = p_deform_vertices.call(p_mesh_key, s, base);
		}
		surface["vertices"] = vertices;
		Array arrays = ((Array)surface["arrays"]).duplicate(true);
		arrays[Mesh::ARRAY_VERTEX] = vertices;
		const bool has_clipping = p_visualize_clipping && (bool)surface["is_clothing"] && p_clipping_colors.has(s);
		surface["_has_clipping"] = has_clipping;
		// (rebuilds are cumulative: the imported colours come back after debug rendering)
		arrays[Mesh::ARRAY_COLOR] = has_clipping ? p_clipping_colors[s] : surface["source_colors"];
		surface["arrays"] = arrays;
	}
	const Ref<ArrayMesh> source = p_source;
	Ref<ArrayMesh> rebuilt;
	rebuilt.instantiate();
	if (source.is_valid()) {
		for (int i = 0; i < source->get_blend_shape_count(); i++) {
			rebuilt->add_blend_shape(source->get_blend_shape_name(i));
		}
		rebuilt->set_blend_shape_mode(source->get_blend_shape_mode());
	}
	PackedInt32Array rendered;
	for (int64_t s = 0; s < p_surfaces.size(); s++) {
		if (!p_isolation.is_empty() && ((String)p_isolation["mesh_key"] != p_mesh_key || (int64_t)p_isolation["surface_index"] != s)) {
			continue;
		}
		const Dictionary surface = p_surfaces[s];
		uint64_t format = (uint64_t)(int64_t)surface["format"];
		if ((bool)surface.get("_has_clipping", false)) {
			format |= (uint64_t)Mesh::ARRAY_FORMAT_COLOR;
		}
		Array render = surface["arrays"];
		if (!p_isolation.is_empty()) {
			render = render.duplicate(true);
			const Array components = surface["components"];
			const int64_t component = p_isolation["component_index"];
			if (component < 0 || component >= components.size()) {
				continue;
			}
			render[Mesh::ARRAY_INDEX] = ((Dictionary)components[component])["indices"];
		}
		rebuilt->add_surface_from_arrays((Mesh::PrimitiveType)(int64_t)surface["primitive"], render, surface["blend_shapes"], Dictionary(), BitField<Mesh::ArrayFormat>((int64_t)format));
		const int index = rebuilt->get_surface_count() - 1;
		rebuilt->surface_set_material(index, surface["material"]);
		rebuilt->surface_set_name(index, surface["name"]);
		rendered.push_back((int32_t)s);
	}
	rebuilt->set_meta("source_surface_indices", rendered);
	Dictionary out;
	out["mesh"] = rebuilt;
	out["surface_indices"] = rendered;
	return out;
}

int64_t OutfitFitComponents::source_surface_index(const Ref<Mesh> &p_mesh, int64_t p_rendered) {
	const PackedInt32Array rendered = p_mesh->get_meta("source_surface_indices", PackedInt32Array());
	if (p_rendered < 0 || p_rendered >= rendered.size()) {
		return p_rendered;
	}
	return rendered[p_rendered];
}
