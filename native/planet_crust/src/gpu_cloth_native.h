#pragma once

// GPUClothSolver, GPUClothCollider and ClothPoseTap: native port of the GDScript of addons/godot_gpu_cloth (GPU Cloth Sim 3.0.0 by alien-life, MIT License,
// Copyright (c) 2026 alien-life; see addons/godot_gpu_cloth/LICENSE and UPSTREAM.md, whose local patches are included). The shaders stay in the addon.
//
// A GPU position-based cloth on the main RenderingDevice: compute passes write each particle's position and normal into storage images that the cloth's vertex
// shader reads (no readback). Every GPU call is made on the render thread. The members tests and labs read keep the script's names as bound properties.
//
// Parts: gpu_cloth_bind.cpp (properties), _init (CPU setup), _mesh (mesh, welding, constraints, bindings), _bodies (colliders from the body, packing),
// _gpu (render thread), _debug (overlay and readbacks), _nodes (collider and pose tap).

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/curve.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/rd_uniform.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/rendering_device.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/texture2drd.hpp>
#include <godot_cpp/templates/local_vector.hpp>

#include <vector>

namespace godot {

// Records the skeleton's FINAL pose: placed after every other modifier, it reads the global poses from inside the modifier stack, where they include what the
// other modifiers did (a foot IK moving the legs). Read from outside, get_bone_global_pose() gives the pose before the modifiers.
class ClothPoseTap : public SkeletonModifier3D {
	GDCLASS(ClothPoseTap, SkeletonModifier3D)

protected:
	static void _bind_methods();

public:
	std::vector<Transform3D> poses;
	void _process_modification_with_delta(double p_delta) override;
	void move_last(); // (the modifiers run in child order: call it after another modifier was added to the skeleton)
	Array get_poses() const;
};

class GPUClothCollider : public Node3D {
	GDCLASS(GPUClothCollider, Node3D)

public:
	enum Shape {
		SPHERE,
		CAPSULE,
		BOX
	};

private:
	int shape = CAPSULE;
	double radius = 0.3, height = 1.6;
	Vector3 extents = Vector3(0.5f, 0.5f, 0.5f);
	NodePath target;
	uint64_t tracked_id = 0;

protected:
	static void _bind_methods();

public:
	void _ready() override;
	PackedFloat32Array pack_collider_data(const Transform3D &p_cloth_inv) const;

	void set_shape(int p_value) { shape = p_value; update_gizmos(); }
	int get_shape() const { return shape; }
	void set_radius(double p_value) { radius = p_value; update_gizmos(); }
	double get_radius() const { return radius; }
	void set_height(double p_value) { height = p_value; update_gizmos(); }
	double get_height() const { return height; }
	void set_extents(const Vector3 &p_value) { extents = p_value; update_gizmos(); }
	Vector3 get_extents() const { return extents; }
	void set_target(const NodePath &p_value) { target = p_value; }
	NodePath get_target() const { return target; }
};

// name, C++ type, Variant type, default. The inspector's groups and hints are set in gpu_cloth_bind.cpp.
#define GPU_CLOTH_PLAIN_PROPERTIES(X)                          \
	X(gravity, Vector3, VECTOR3, Vector3(0.0f, -9.8f, 0.0f))     \
	X(solver_iterations, int64_t, INT, 8)                        \
	X(substeps, int64_t, INT, 8)                                 \
	X(stiffness, double, FLOAT, 0.5)                             \
	X(bend_stiffness, double, FLOAT, 0.1)                        \
	X(bending_from_topology, bool, BOOL, true)                   \
	X(damping, double, FLOAT, 0.99)                              \
	X(max_speed, double, FLOAT, 5.0)                             \
	X(max_travel_distance, double, FLOAT, 0.1)                   \
	X(pin_smooth_speed, double, FLOAT, 20.0)                     \
	X(enable_fishing_line, bool, BOOL, true)                     \
	X(fishing_stretch, double, FLOAT, 1.02)                      \
	X(bindings_per_particle, int64_t, INT, 4)                    \
	X(port_standard_material_pbr_maps, bool, BOOL, false)        \
	X(flip_normals, bool, BOOL, true)                            \
	X(cloth_skin_offset, double, FLOAT, 0.0)                     \
	X(inertia_scale, Vector3, VECTOR3, Vector3(1.0f, 1.0f, 1.0f)) \
	X(rotational_inertia_scale, double, FLOAT, 1.0)              \
	X(wind, Vector3, VECTOR3, Vector3())                         \
	X(wind_turbulence, double, FLOAT, 0.3)                       \
	X(wind_frequency, double, FLOAT, 1.0)                        \
	X(auto_collider_lod, int64_t, INT, 0)                        \
	X(auto_collider_radius_percentile, double, FLOAT, 0.85)      \
	X(auto_collider_radius_scale, double, FLOAT, 1.0)            \
	X(auto_collider_bone_overrides, Dictionary, DICTIONARY, Dictionary()) \
	X(body_collider_preparer, Callable, CALLABLE, Callable())    \
	X(body_collider_packer, Callable, CALLABLE, Callable())      \
	X(body_collider_contact_reach, double, FLOAT, 0.04)          \
	X(free_side_collision, bool, BOOL, false)                    \
	X(edge_collision, bool, BOOL, false)                         \
	X(interpolate_colliders, bool, BOOL, false)                  \
	X(auto_collider_dominance_threshold, double, FLOAT, 0.7)     \
	X(body_sphere_lod, int64_t, INT, 0)                          \
	X(body_sphere_radius, double, FLOAT, 0.03)                   \
	X(body_collider_voxel_resolution, int64_t, INT, 0)           \
	X(body_collider_thickness, double, FLOAT, 0.01)              \
	X(collider_friction, double, FLOAT, 0.3)                     \
	X(peer_layer, int64_t, INT, -1)                              \
	X(layered_peer_thickness, double, FLOAT, 0.008)              \
	X(self_collide, bool, BOOL, false)                           \
	X(self_collide_thickness, double, FLOAT, 0.005)              \
	X(peer_collider_voxel_resolution, int64_t, INT, 12)          \
	X(debug_show_particles, bool, BOOL, false)                   \
	X(debug_show_colliders, bool, BOOL, false)                   \
	X(debug_show_peer_proxy, bool, BOOL, false)                  \
	X(use_final_pose, bool, BOOL, false)

class GPUClothSolver : public Node3D {
	GDCLASS(GPUClothSolver, Node3D)

#define GPU_CLOTH_DECLARE(NAME, TYPE, VT, DEFAULT) \
	TYPE NAME = DEFAULT;
	GPU_CLOTH_PLAIN_PROPERTIES(GPU_CLOTH_DECLARE)
#undef GPU_CLOTH_DECLARE

	// properties whose setter does something, or that hold nodes and resources
	NodePath target_mesh, skeleton, body_mesh;
	double weld_epsilon = 0.001, cloth_render_offset = 0.0, debug_particle_size = 0.03;
	int64_t cloth_weight_channel = 0;
	Array pin_targets, collider_targets, peer_cloth_solvers;
	Ref<Curve> stretch_curve;
	Ref<Material> cloth_material;

	// GPU resources (on the main RenderingDevice; freed on the render thread)
	RenderingDevice *rd = nullptr;
	RID positions_buffer, predicted_buffer, velocities_buffer, constraints_buffer, colliders_buffer, colliders_prev_buffer, rest_positions_buffer, bone_indices_buffer,
			bone_weights_skin_buffer, bone_transforms_buffer, skinned_targets_buffer, cloth_weights_buffer, face_normals_buffer, indices_gpu_buffer, vert_tri_counts_buffer,
			vert_tri_offsets_buffer, vert_tri_list_buffer, bindings_buffer, pin_overrides_buffer, welded_index_lookup_rid, lambda_buffer, positions_img_rid, normals_img_rid,
			collider_tri_buffer, peer_proxy_indices_buffer;
	Ref<Texture2DRD> positions_tex, normals_tex, welded_index_tex;
	struct Pass {
		RID shader, pipeline, uniform_set;
	};
	Pass skin_pass, predict_pass, solve_pass, update_pass, collide_pass, warm_start_pass, normals_pass, output_pass, fishing_pass, pin_override_pass, skin_collide_pass,
			collide_edges_pass, collide_tris_pass, skin_collide_tris_pass;
	RID peer_collide_shader, peer_collide_pipeline, peer_skin_collide_shader, peer_skin_collide_pipeline, self_collide_uniform_set;
	PackedByteArray skin_push, pbd_push, output_push, fishing_push, pin_override_push, skin_collide_push, collide_tris_push, collide_edges_push, self_collide_push,
			prev_col_bytes;
	double collide_edges_blend = 1.0;

	// runtime state
	uint64_t mesh_instance_id = 0, skeleton_id = 0, ref_node_id = 0, pose_tap_id = 0, debug_mesh_id = 0;
	Ref<Skin> skin;
	bool use_skinning = false, has_anchors = false, gpu_init_done = false, needs_warm_start = true, debug_setup_done = false;
	int64_t particle_count = 0, render_vert_count = 0, raw_render_count = 0, tri_count = 0, constraint_count = 0, bind_count = 0, collider_count = 0, peer_proxy_tri_count = 0;
	int64_t tex_w = 0, tex_h = 0, render_tex_w = 0, render_tex_h = 0;
	struct Group {
		int64_t offset, count;
	};
	std::vector<Group> constraint_groups;
	PackedInt32Array raw_to_filtered_lookup, bind_to_bone, src_indices, src_bones, original_to_welded, first_sv, welded_indices, peer_proxy_indices;
	PackedVector3Array src_vertices, welded_positions;
	PackedVector2Array src_uvs;
	PackedColorArray src_colors;
	PackedFloat32Array src_weights, debug_cloth_weights;

	struct Pin {
		uint64_t marker;
		int64_t particle;
		Vector3 smoothed;
	};
	std::vector<Pin> pin_map;
	PackedByteArray pin_overrides_bytes;

	std::vector<uint64_t> colliders; // GPUClothCollider ids
	struct Capsule {
		int bone_a, bone_b;
		double radius;
	};
	struct Sphere {
		int bone;
		Vector3 local;
		double radius;
	};
	struct BoneVertex {
		int bone;
		Vector3 local;
	};
	std::vector<Capsule> auto_colliders;
	std::vector<Sphere> auto_spheres;
	std::vector<BoneVertex> collider_tri_verts; // three a triangle
	int64_t collider_tri_count = 0;
	Dictionary native_collider_data;
	PackedByteArray collider_tri_bytes;

	struct Peer {
		RID uniform_set, sanitize_uniform_set;
		PackedByteArray push;
	};
	std::vector<Peer> peers;

	Ref<ShaderMaterial> surf_mat;
	Vector3 prev_skel_world_pos;
	Basis prev_skel_world_basis;
	double outward_winding_cache = 0.0;

	PackedVector3Array latest_positions;
	int64_t latest_positions_frame = -1;
	std::vector<int64_t> position_requests;

	// setup
	MeshInstance3D *mesh_node() const;
	Skeleton3D *skeleton_node() const;
	Node3D *ref_node() const;
	Transform3D bone_pose(int p_bone) const;
	int channel_weight_index() const;
	void initialize();
	PackedFloat32Array build_mesh_constraints(const Transform3D &p_mesh_to_ref);
	PackedFloat32Array build_bindings(const PackedFloat32Array &p_positions, int64_t p_k) const;
	void build_adjacency(PackedInt32Array &r_counts, PackedInt32Array &r_offsets, PackedInt32Array &r_list) const;
	PackedInt32Array build_peer_proxy_indices() const;
	void find_colliders(Node *p_node);
	void build_auto_colliders();
	void build_collider_mesh();
	PackedByteArray pack_bone_matrices() const;
	void pack_pin_overrides(PackedByteArray &r_out) const;
	PackedByteArray pack_colliders() const;
	PackedByteArray pack_collider_tris();
	double outward_winding();
	bool declares_substrate(const Ref<Shader> &p_shader) const;
	void port_standard_material(const Ref<ShaderMaterial> &p_target, const Ref<StandardMaterial3D> &p_source) const;

	// GPU (render thread)
	RID load_shader(const char *p_file);
	RID make_buffer(int64_t p_size, const PackedByteArray &p_data) const;
	Ref<RDUniform> make_uniform(int p_binding, const RID &p_buffer) const;
	Ref<RDUniform> make_image_uniform(int p_binding, const RID &p_image) const;
	void make_pass(Pass &r_pass, const char *p_shader);
	RID uniform_set(const RID &p_shader, std::initializer_list<Ref<RDUniform>> p_uniforms) const;
	void gpu_do_init(const Dictionary &p_data);
	void gpu_do_warm_start();
	void simulate(double p_delta);
	void gpu_do_simulate(const PackedByteArray &p_bones, const PackedByteArray &p_colliders, PackedByteArray p_push, const PackedByteArray &p_pins,
			const PackedByteArray &p_tris, double p_flip, int64_t p_substeps, int64_t p_iterations);
	void dispatch(int64_t p_list, const RID &p_pipeline, const RID &p_set, const PackedByteArray &p_push, int64_t p_push_size, int64_t p_groups) const;
	void dispatch_output_passes(int64_t p_list, int64_t p_groups, double p_flip);
	void ensure_peer_uniform_sets();

	// debug
	void ensure_debug_setup();
	void read_positions_render();
	void store_positions(const PackedByteArray &p_data);
	void debug_readback();
	void debug_apply(const PackedByteArray &p_positions, const PackedByteArray &p_velocities);
	void draw_debug_colliders(const Ref<ImmediateMesh> &p_mesh);
	void draw_debug_peer_proxy(const Ref<ImmediateMesh> &p_mesh, const PackedByteArray &p_positions) const;

protected:
	static void _bind_methods();

public:
	GPUClothSolver();
	void _ready() override;
	void _process(double p_delta) override;
	void _exit_tree() override;
	PackedStringArray _get_configuration_warnings() const override;

	static Dictionary extract_mesh_data(const Ref<Mesh> &p_mesh);
	static Dictionary weld_vertices(const PackedVector3Array &p_vertices, double p_epsilon);
	ClothPoseTap *get_pose_tap() const;
	void request_positions(); // for tests and tuning labs only (it stalls the render thread for the readback)

#define GPU_CLOTH_ACCESS(NAME, TYPE, VT, DEFAULT) \
	TYPE get_##NAME() const { return NAME; }        \
	void set_##NAME(TYPE p_value) { NAME = p_value; }
	GPU_CLOTH_PLAIN_PROPERTIES(GPU_CLOTH_ACCESS)
#undef GPU_CLOTH_ACCESS

	NodePath get_target_mesh() const { return target_mesh; }
	void set_target_mesh(const NodePath &p_value) { target_mesh = p_value; update_configuration_warnings(); update_gizmos(); }
	NodePath get_skeleton() const { return skeleton; }
	void set_skeleton(const NodePath &p_value) { skeleton = p_value; update_configuration_warnings(); update_gizmos(); }
	NodePath get_body_mesh() const { return body_mesh; }
	void set_body_mesh(const NodePath &p_value) { body_mesh = p_value; }
	double get_weld_epsilon() const { return weld_epsilon; }
	void set_weld_epsilon(double p_value) { weld_epsilon = p_value; update_gizmos(); }
	int64_t get_cloth_weight_channel() const { return cloth_weight_channel; }
	void set_cloth_weight_channel(int64_t p_value) { cloth_weight_channel = p_value; update_gizmos(); }
	double get_cloth_render_offset() const { return cloth_render_offset; }
	void set_cloth_render_offset(double p_value);
	double get_debug_particle_size() const { return debug_particle_size; }
	void set_debug_particle_size(double p_value) { debug_particle_size = p_value; update_gizmos(); }
	Array get_pin_targets() const { return pin_targets; }
	void set_pin_targets(const Array &p_value) { pin_targets = p_value; update_gizmos(); }
	Array get_collider_targets() const { return collider_targets; }
	void set_collider_targets(const Array &p_value) { collider_targets = p_value; }
	Array get_peer_cloth_solvers() const { return peer_cloth_solvers; }
	void set_peer_cloth_solvers(const Array &p_value) { peer_cloth_solvers = p_value; }
	Ref<Curve> get_stretch_curve() const { return stretch_curve; }
	void set_stretch_curve(const Ref<Curve> &p_value) { stretch_curve = p_value; }
	Ref<Material> get_cloth_material() const { return cloth_material; }
	void set_cloth_material(const Ref<Material> &p_value) { cloth_material = p_value; }

	// read by tests and labs
	Object *peek_rd() const { return rd; }
	RID peek_positions_buffer() const { return positions_buffer; }
	RID peek_skinned_targets_buffer() const { return skinned_targets_buffer; }
	RID peek_collider_tri_buffer() const { return collider_tri_buffer; }
	PackedVector3Array peek_welded_positions() const { return welded_positions; }
	PackedInt32Array peek_welded_indices() const { return welded_indices; }
	PackedInt32Array peek_src_indices() const { return src_indices; }
	PackedInt32Array peek_original_to_welded() const { return original_to_welded; }
	int64_t peek_render_vert_count() const { return render_vert_count; }
	PackedFloat32Array peek_debug_cloth_weights() const { return debug_cloth_weights; }
	Dictionary peek_native_collider_data() const { return native_collider_data; }
	Ref<ShaderMaterial> peek_surf_mat() const { return surf_mat; }
	Node3D *peek_ref_node() const { return ref_node(); }
	bool peek_gpu_init_done() const { return gpu_init_done; }
	PackedVector3Array peek_latest_positions() const { return latest_positions; }
	int64_t peek_latest_positions_frame() const { return latest_positions_frame; }
};

void register_gpu_cloth_release(); // (the helper that frees a solver's GPU objects)

} // namespace godot

VARIANT_ENUM_CAST(godot::GPUClothCollider::Shape);
