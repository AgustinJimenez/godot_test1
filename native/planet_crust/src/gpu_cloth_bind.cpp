// GPUClothSolver: the bindings (the inspector's groups, hints and names as the script had them).
#include "gpu_cloth_native.h"

#include <godot_cpp/core/class_db.hpp>

using namespace godot;

GPUClothSolver::GPUClothSolver() {}

void GPUClothSolver::set_cloth_render_offset(double p_value) {
	cloth_render_offset = p_value;
	if (surf_mat.is_valid()) {
		surf_mat->set_shader_parameter("render_offset", p_value);
	}
}

void GPUClothSolver::_bind_methods() {
#define GPU_CLOTH_BIND(NAME, TYPE, VT, DEFAULT)                                         \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &GPUClothSolver::get_##NAME);          \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &GPUClothSolver::set_##NAME);
	GPU_CLOTH_PLAIN_PROPERTIES(GPU_CLOTH_BIND)
#undef GPU_CLOTH_BIND
#define GETSET(NAME)                                                                    \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &GPUClothSolver::get_##NAME);          \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &GPUClothSolver::set_##NAME);
	GETSET(target_mesh)
	GETSET(skeleton)
	GETSET(body_mesh)
	GETSET(weld_epsilon)
	GETSET(cloth_weight_channel)
	GETSET(cloth_render_offset)
	GETSET(debug_particle_size)
	GETSET(pin_targets)
	GETSET(collider_targets)
	GETSET(peer_cloth_solvers)
	GETSET(stretch_curve)
	GETSET(cloth_material)
#undef GETSET

#define PROP(NAME, VT) ADD_PROPERTY(PropertyInfo(Variant::VT, #NAME), "set_" #NAME, "get_" #NAME);
#define RANGE(NAME, VT, HINT) ADD_PROPERTY(PropertyInfo(Variant::VT, #NAME, PROPERTY_HINT_RANGE, HINT), "set_" #NAME, "get_" #NAME);
#define PATHS(NAME) ADD_PROPERTY(PropertyInfo(Variant::ARRAY, #NAME, PROPERTY_HINT_ARRAY_TYPE, "NodePath"), "set_" #NAME, "get_" #NAME);
#define RESOURCE(NAME, CLASS) ADD_PROPERTY(PropertyInfo(Variant::OBJECT, #NAME, PROPERTY_HINT_RESOURCE_TYPE, CLASS), "set_" #NAME, "get_" #NAME);
	ADD_GROUP("Mesh Input", "");
	PROP(target_mesh, NODE_PATH)
	PROP(skeleton, NODE_PATH)
	PROP(weld_epsilon, FLOAT)
	RANGE(cloth_weight_channel, INT, "0,3")
	ADD_GROUP("Physics", "");
	PROP(gravity, VECTOR3)
	RANGE(solver_iterations, INT, "1,32")
	RANGE(substeps, INT, "1,32")
	RANGE(stiffness, FLOAT, "0,1")
	RANGE(bend_stiffness, FLOAT, "0,1")
	PROP(bending_from_topology, BOOL)
	RANGE(damping, FLOAT, "0,1")
	PROP(max_speed, FLOAT)
	PROP(max_travel_distance, FLOAT)
	ADD_GROUP("Pinning", "");
	PATHS(pin_targets)
	PROP(pin_smooth_speed, FLOAT)
	ADD_GROUP("Fishing Line", "");
	PROP(enable_fishing_line, BOOL)
	PROP(fishing_stretch, FLOAT)
	RESOURCE(stretch_curve, "Curve")
	RANGE(bindings_per_particle, INT, "1,8")
	ADD_GROUP("Appearance", "");
	RESOURCE(cloth_material, "Material")
	PROP(port_standard_material_pbr_maps, BOOL)
	PROP(flip_normals, BOOL)
	PROP(cloth_render_offset, FLOAT)
	RANGE(cloth_skin_offset, FLOAT, "0,0.1,0.001")
	ADD_GROUP("Inertia", "");
	PROP(inertia_scale, VECTOR3)
	RANGE(rotational_inertia_scale, FLOAT, "0,1")
	ADD_GROUP("Wind", "");
	PROP(wind, VECTOR3)
	RANGE(wind_turbulence, FLOAT, "0,2")
	PROP(wind_frequency, FLOAT)
	ADD_GROUP("Colliders", "");
	PATHS(collider_targets)
	PROP(body_mesh, NODE_PATH)
	RANGE(auto_collider_lod, INT, "0,3")
	RANGE(auto_collider_radius_percentile, FLOAT, "0.5,1")
	RANGE(auto_collider_radius_scale, FLOAT, "0.5,2")
	PROP(auto_collider_bone_overrides, DICTIONARY)
	PROP(body_collider_preparer, CALLABLE)
	PROP(body_collider_packer, CALLABLE)
	PROP(body_collider_contact_reach, FLOAT)
	PROP(free_side_collision, BOOL)
	PROP(edge_collision, BOOL)
	PROP(interpolate_colliders, BOOL)
	RANGE(auto_collider_dominance_threshold, FLOAT, "0.3,0.95")
	RANGE(body_sphere_lod, INT, "0,3")
	RANGE(body_sphere_radius, FLOAT, "0.005,0.1")
	RANGE(body_collider_voxel_resolution, INT, "0,128")
	RANGE(body_collider_thickness, FLOAT, "0.001,0.1")
	RANGE(collider_friction, FLOAT, "0,1")
	PATHS(peer_cloth_solvers)
	PROP(peer_layer, INT)
	RANGE(layered_peer_thickness, FLOAT, "0.001,0.05")
	PROP(self_collide, BOOL)
	RANGE(self_collide_thickness, FLOAT, "0.001,0.05")
	RANGE(peer_collider_voxel_resolution, INT, "0,64")
	ADD_GROUP("Debug", "");
	PROP(debug_show_particles, BOOL)
	PROP(debug_show_colliders, BOOL)
	PROP(debug_show_peer_proxy, BOOL)
	PROP(debug_particle_size, FLOAT)
	PROP(use_final_pose, BOOL)

	// what tests and labs read, under the script's names
#define PEEK(NAME, VT)                                                            \
	ClassDB::bind_method(D_METHOD("peek_" #NAME), &GPUClothSolver::peek_##NAME); \
	ADD_PROPERTY(PropertyInfo(Variant::VT, "_" #NAME, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "peek_" #NAME);
	PEEK(rd, OBJECT)
	PEEK(positions_buffer, RID)
	PEEK(skinned_targets_buffer, RID)
	PEEK(collider_tri_buffer, RID)
	PEEK(welded_positions, PACKED_VECTOR3_ARRAY)
	PEEK(welded_indices, PACKED_INT32_ARRAY)
	PEEK(src_indices, PACKED_INT32_ARRAY)
	PEEK(original_to_welded, PACKED_INT32_ARRAY)
	PEEK(render_vert_count, INT)
	PEEK(debug_cloth_weights, PACKED_FLOAT32_ARRAY)
	PEEK(native_collider_data, DICTIONARY)
	PEEK(surf_mat, OBJECT)
	PEEK(ref_node, OBJECT)
	PEEK(gpu_init_done, BOOL)
#undef PEEK
	ClassDB::bind_method(D_METHOD("peek_latest_positions"), &GPUClothSolver::peek_latest_positions);
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "latest_positions", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "peek_latest_positions");
	ClassDB::bind_method(D_METHOD("peek_latest_positions_frame"), &GPUClothSolver::peek_latest_positions_frame);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "latest_positions_frame", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "peek_latest_positions_frame");

	ClassDB::bind_static_method("GPUClothSolver", D_METHOD("extract_mesh_data", "mesh"), &GPUClothSolver::extract_mesh_data);
	ClassDB::bind_static_method("GPUClothSolver", D_METHOD("weld_vertices", "vertices", "epsilon"), &GPUClothSolver::weld_vertices);
	ClassDB::bind_method(D_METHOD("get_pose_tap"), &GPUClothSolver::get_pose_tap);
	ClassDB::bind_method(D_METHOD("request_positions"), &GPUClothSolver::request_positions);
	// run on the render thread, or deferred from it
	ClassDB::bind_method(D_METHOD("_gpu_do_init", "data"), &GPUClothSolver::gpu_do_init);
	ClassDB::bind_method(D_METHOD("_gpu_do_warm_start"), &GPUClothSolver::gpu_do_warm_start);
	ClassDB::bind_method(D_METHOD("_gpu_do_simulate", "bones", "colliders", "push", "pins", "tris", "flip", "substeps", "iterations"), &GPUClothSolver::gpu_do_simulate);
	ClassDB::bind_method(D_METHOD("_read_positions_render"), &GPUClothSolver::read_positions_render);
	ClassDB::bind_method(D_METHOD("_store_positions", "data"), &GPUClothSolver::store_positions);
	ClassDB::bind_method(D_METHOD("_debug_readback"), &GPUClothSolver::debug_readback);
	ClassDB::bind_method(D_METHOD("_debug_apply", "positions", "velocities"), &GPUClothSolver::debug_apply);
}
