#include "human_lab_hair_native.h"

#include "human_hair_native.h"

#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace godot;

void HumanLabHair::_bind_methods() {
	const StringName cls = "HumanLabHair";
	ClassDB::bind_static_method(cls, D_METHOD("build_params", "style", "zones", "preview", "gender", "lod", "lod_row", "strand_scale"), &HumanLabHair::build_params);
	ClassDB::bind_static_method(cls, D_METHOD("real_hairs", "built", "vertices"), &HumanLabHair::real_hairs);
	ClassDB::bind_static_method(cls, D_METHOD("brow_colour_for", "head"), &HumanLabHair::brow_colour_for);
	ClassDB::bind_static_method(cls, D_METHOD("upload_scalp", "skin", "built", "body_vertices"), &HumanLabHair::upload_scalp);
	ClassDB::bind_static_method(cls, D_METHOD("shaped_mesh", "instance"), &HumanLabHair::shaped_mesh);
	ClassDB::bind_static_method(cls, D_METHOD("baked_mesh", "instance"), &HumanLabHair::baked_mesh);
	ClassDB::bind_static_method(cls, D_METHOD("measure_feet", "body", "feet_keys"), &HumanLabHair::measure_feet);
}

Dictionary HumanLabHair::build_params(const Dictionary &p_style, const Dictionary &p_zones, bool p_preview, const String &p_gender, int64_t p_lod, const Array &p_lod_row, double p_strand_scale) {
	Dictionary params = p_style.duplicate();
	const StringName strands("strands");
	const StringName points("points");
	const StringName width("strand_width");
	const StringName wisps("wisps");
	const StringName beard("beard");
	if (!p_zones.is_empty()) {
		params["zones"] = p_zones.duplicate(true); // (the builder reads each lock's settings from the zones its root is in)
	}
	if (p_preview && (int64_t)params.get(strands, 0) > 8) {
		params[strands] = std::max((int64_t)params[strands] / 6, (int64_t)4); // (the preview while dragging)
	}
	params["eye_drop"] = HumanHair::default_params_for(p_gender)["eye_drop"];
	if (p_lod > 0) {
		const int64_t cap = p_lod_row[1];
		const int64_t own = params.get(points, 0);
		params[points] = own < 3 ? cap : std::min(own, cap);
		params[width] = (double)params.get(width, 0.0004) * (double)p_lod_row[2];
		// (a SUBSET of the full hair's follicles: the same guides, so the style does not change between levels)
		params[StringName("lock_share")] = std::pow((double)p_lod_row[0], 0.4);
		if (!(bool)p_lod_row[3]) {
			params[beard] = 0.0;
		}
		params[wisps] = (double)params.get(wisps, 0.0) * (double)p_lod_row[4];
	}
	// the beard length is the switch: 0 is shaved, anything above it covers the whole beard area
	params[beard] = (double)params.get(StringName("beard_length"), 0.0) > 0.00005 ? 1.0 : 0.0;
	if (p_gender == "Female") {
		params[beard] = 0.0;
	}
	if (!p_preview && (int64_t)params.get(strands, 0) > 8) {
		params[strands] = std::min(std::max((int64_t)std::round(40.0 * p_strand_scale), (int64_t)3), (int64_t)96); // (every style: the same hairs per follicle)
	}
	return params;
}

int64_t HumanLabHair::real_hairs(const Ref<ArrayMesh> &p_built, int64_t p_vertices) {
	// every hair is a ribbon of `steps` points (2 vertices each); near the hairline a lock grows fewer hairs than asked, so guides x strands overstates it
	const int64_t steps = std::max((int64_t)p_built->get_meta("hair_render_steps", p_built->get_meta("hair_guide_steps", 1)), (int64_t)1);
	const int64_t head = p_built->get_meta("hair_head_vertices", 0); // (the head hair alone, from the builder)
	if (head > 0) {
		return (head - 600) / (2 * steps);
	}
	return (p_vertices - 600 - (int64_t)p_built->get_meta("hair_beard_vertices", 0)) / (2 * steps);
}

// Brows and lashes follow the head hair, but light hair has darker ones, and a blond head's lean to light brown, not olive.
Color HumanLabHair::brow_colour_for(const Color &p_head) {
	const double luma = p_head.r * 0.3 + p_head.g * 0.59 + p_head.b * 0.11;
	const double light = CLAMP(luma * 2.2, 0.0, 1.0);
	const Color base = p_head.darkened((float)(0.45 * light));
	return Color((float)(base.r * (1.0 + 0.12 * light)), (float)(base.g * (1.0 - 0.08 * light)), (float)(base.b * (1.0 - 0.12 * light)));
}

void HumanLabHair::upload_scalp(const Ref<ShaderMaterial> &p_skin, const Ref<ArrayMesh> &p_built, int64_t p_body_vertices) {
	if (p_skin.is_null() || p_built.is_null() || !p_built->has_meta("hair_scalp_weight")) {
		return;
	}
	const PackedFloat32Array weights = p_built->get_meta("hair_scalp_weight");
	int64_t nonzero = 0;
	double top = 0.0;
	for (int64_t i = 0; i < weights.size(); i++) {
		const double w = weights[i];
		if (w > 0.0) {
			nonzero++;
		}
		top = std::max(top, w);
	}
	UtilityFunctions::print("HUMAN_LAB scalp weights: ", weights.size(), " vertices, ", nonzero, " above zero, max ", top, " mesh vertices ", p_body_vertices);
	const int width = 1024;
	const int height = (int)std::ceil((double)weights.size() / (double)width);
	PackedFloat32Array padded;
	padded.resize(width * height);
	padded.fill(0.0f);
	float *out = padded.ptrw();
	for (int64_t i = 0; i < weights.size(); i++) {
		out[i] = weights[i];
	}
	const Ref<Image> image = Image::create_from_data(width, height, false, Image::FORMAT_RF, padded.to_byte_array());
	p_skin->set_shader_parameter("scalp_tex", ImageTexture::create_from_image(image));
	p_skin->set_shader_parameter("scalp_width", width);
	if (p_built->has_meta("hair_mouth")) {
		const Vector3 mouth = p_built->get_meta("hair_mouth");
		p_skin->set_shader_parameter("lip_info", mouth);
		p_skin->set_shader_parameter("has_lips", mouth != Vector3());
	}
	p_skin->set_shader_parameter("has_scalp", true);
}

Ref<ArrayMesh> HumanLabHair::shaped_mesh(MeshInstance3D *p_instance) {
	const Ref<ArrayMesh> base = p_instance->get_mesh();
	PackedStringArray names;
	PackedFloat32Array values;
	for (int index = 0; index < base->get_blend_shape_count(); index++) {
		const double value = p_instance->get_blend_shape_value(index);
		if (std::abs(value) > 0.0001) {
			names.push_back(String(base->get_blend_shape_name(index)));
			values.push_back((float)value);
		}
	}
	return names.is_empty() ? base : HumanHair::bake_shapes(base, names, values);
}

Ref<ArrayMesh> HumanLabHair::baked_mesh(MeshInstance3D *p_instance) {
	const Ref<ArrayMesh> source = p_instance->get_mesh();
	Ref<ArrayMesh> baked;
	baked.instantiate();
	const bool relative = source->get_blend_shape_mode() == Mesh::BLEND_SHAPE_MODE_RELATIVE;
	for (int surface = 0; surface < source->get_surface_count(); surface++) {
		Array arrays = source->surface_get_arrays(surface);
		const Array shapes = source->surface_get_blend_shape_arrays(surface);
		const PackedVector3Array base = arrays[Mesh::ARRAY_VERTEX];
		PackedVector3Array vertices = PackedVector3Array(base).duplicate();
		Vector3 *out = vertices.ptrw();
		for (int shape = 0; shape < source->get_blend_shape_count(); shape++) {
			const double amount = p_instance->get_blend_shape_value(shape);
			if (std::abs(amount) < 0.00001) {
				continue;
			}
			const PackedVector3Array moved = ((Array)shapes[shape])[Mesh::ARRAY_VERTEX];
			for (int64_t v = 0; v < vertices.size(); v++) {
				out[v] += (relative ? moved[v] : moved[v] - base[v]) * (real_t)amount;
			}
		}
		arrays[Mesh::ARRAY_VERTEX] = vertices;
		const int64_t flags = (int64_t)source->surface_get_format(surface) & (int64_t)Mesh::ARRAY_FLAG_USE_8_BONE_WEIGHTS;
		baked->add_surface_from_arrays(source->surface_get_primitive_type(surface), arrays, Array(), Dictionary(), BitField<Mesh::ArrayFormat>(flags));
		baked->surface_set_material(surface, source->surface_get_material(surface));
	}
	return baked;
}

Dictionary HumanLabHair::measure_feet(const Ref<ArrayMesh> &p_body, const PackedStringArray &p_feet_keys) {
	Dictionary lengths;
	if (p_body.is_null()) {
		return lengths;
	}
	const PackedVector3Array base = p_body->surface_get_arrays(0)[Mesh::ARRAY_VERTEX];
	std::vector<int64_t> foot;
	for (int64_t i = 0; i < base.size(); i++) {
		if (base[i].y < 0.12 && base[i].x > 0.03) {
			foot.push_back(i);
		}
	}
	if (foot.empty()) {
		return lengths;
	}
	auto length = [&](const PackedVector3Array &points, bool relative) {
		double low = 1e9;
		double high = -1e9;
		for (const int64_t i : foot) {
			const double z = relative ? (double)base[i].z + (double)points[i].z : (double)points[i].z;
			low = std::min(low, z);
			high = std::max(high, z);
		}
		return high - low;
	};
	lengths[""] = length(base, false);
	const Array shapes = p_body->surface_get_blend_shape_arrays(0);
	const bool relative = p_body->get_blend_shape_mode() == Mesh::BLEND_SHAPE_MODE_RELATIVE;
	for (int k = 0; k < p_body->get_blend_shape_count(); k++) {
		const String key = p_body->get_blend_shape_name(k);
		if (p_feet_keys.has(key)) {
			lengths[key] = length(((Array)shapes[k])[Mesh::ARRAY_VERTEX], relative);
		}
	}
	return lengths;
}
