// GPUClothSolver: the GPU side. Buffers, shaders and passes on the render thread, and each frame's simulation.
#include "gpu_cloth_native.h"

#include <godot_cpp/classes/rd_shader_file.hpp>
#include <godot_cpp/classes/rd_shader_spirv.hpp>
#include <godot_cpp/classes/rd_texture_format.hpp>
#include <godot_cpp/classes/rd_texture_view.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

PackedByteArray sized(int64_t p_size) {
	PackedByteArray bytes;
	bytes.resize(p_size);
	bytes.fill(0);
	return bytes;
}

int64_t groups_of(int64_t p_count) {
	return (int64_t)std::ceil((double)p_count / 64.0);
}

// Frees the solver's GPU objects on the render thread, after the node itself may be gone (it holds itself alive through the bound argument).
class ClothRelease : public RefCounted {
	GDCLASS(ClothRelease, RefCounted)

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("run", "self"), &ClothRelease::run);
	}

public:
	Array textures, uniform_sets, rids;
	void run(const Ref<RefCounted> &) {
		RenderingDevice *device = RenderingServer::get_singleton()->get_rendering_device();
		if (device == nullptr) {
			return;
		}
		for (int64_t i = 0; i < textures.size(); i++) {
			const Ref<Texture2DRD> texture = textures[i];
			if (texture.is_valid()) {
				texture->set_texture_rd_rid(RID());
			}
		}
		// uniform sets first: freeing a buffer destroys the sets that use it, and RID.is_valid() cannot tell
		for (int64_t i = 0; i < uniform_sets.size(); i++) {
			const RID set = uniform_sets[i];
			if (set.is_valid() && device->uniform_set_is_valid(set)) {
				device->free_rid(set);
			}
		}
		for (int64_t i = 0; i < rids.size(); i++) {
			const RID rid = rids[i];
			if (rid.is_valid()) {
				device->free_rid(rid);
			}
		}
	}
};

} // namespace

namespace godot {
void register_gpu_cloth_release() {
	GDREGISTER_INTERNAL_CLASS(ClothRelease);
}
} // namespace godot

void GPUClothSolver::_exit_tree() {
	if (!gpu_init_done) {
		return;
	}
	gpu_init_done = false;
	// stop sampling the output before releasing its textures
	if (surf_mat.is_valid()) {
		surf_mat->set_shader_parameter("gpu_driven", false);
		surf_mat->set_shader_parameter("positions_tex", Variant());
		surf_mat->set_shader_parameter("normals_tex", Variant());
		surf_mat->set_shader_parameter("welded_index_tex", Variant());
	}
	Ref<ClothRelease> release;
	release.instantiate();
	for (const RID &rid : { positions_buffer, predicted_buffer, velocities_buffer, constraints_buffer, colliders_buffer, colliders_prev_buffer, rest_positions_buffer,
				 bone_indices_buffer, bone_weights_skin_buffer, bone_transforms_buffer, skinned_targets_buffer, cloth_weights_buffer, face_normals_buffer, indices_gpu_buffer,
				 peer_proxy_indices_buffer, vert_tri_counts_buffer, vert_tri_offsets_buffer, vert_tri_list_buffer, bindings_buffer, pin_overrides_buffer, welded_index_lookup_rid,
				 lambda_buffer, positions_img_rid, normals_img_rid, collider_tri_buffer }) {
		release->rids.append(rid);
	}
	const Pass *passes[] = { &skin_pass, &predict_pass, &solve_pass, &update_pass, &collide_pass, &warm_start_pass, &normals_pass, &output_pass, &fishing_pass, &pin_override_pass,
		&skin_collide_pass, &collide_tris_pass, &skin_collide_tris_pass, &collide_edges_pass };
	for (const Pass *pass : passes) {
		release->rids.append(pass->pipeline);
	}
	release->rids.append(peer_collide_pipeline);
	release->rids.append(peer_skin_collide_pipeline);
	for (const Pass *pass : passes) {
		release->rids.append(pass->shader);
		release->uniform_sets.append(pass->uniform_set);
	}
	release->rids.append(peer_collide_shader);
	release->rids.append(peer_skin_collide_shader);
	release->uniform_sets.append(self_collide_uniform_set);
	for (const Peer &peer : peers) {
		release->uniform_sets.append(peer.uniform_set);
		release->uniform_sets.append(peer.sanitize_uniform_set);
	}
	release->textures.append(positions_tex);
	release->textures.append(normals_tex);
	release->textures.append(welded_index_tex);
	RenderingServer::get_singleton()->call_on_render_thread(Callable(release.ptr(), "run").bind(release));
	UtilityFunctions::print("[GPUCloth] GPU resource cleanup queued on render thread.");
}

RID GPUClothSolver::load_shader(const char *p_file) {
	const String path = String("res://addons/godot_gpu_cloth/shaders/compute/") + String(p_file);
	const Ref<RDShaderFile> file = ResourceLoader::get_singleton()->load(path);
	if (file.is_null()) {
		UtilityFunctions::push_error(vformat("[GPUCloth] Failed to load shader: %s", path));
		return RID();
	}
	const RID shader = rd->shader_create_from_spirv(file->get_spirv());
	if (!shader.is_valid()) {
		UtilityFunctions::push_error(vformat("[GPUCloth] Shader compilation failed: %s", path));
	}
	return shader;
}

RID GPUClothSolver::make_buffer(int64_t p_size, const PackedByteArray &p_data) const {
	return rd->storage_buffer_create(p_size, p_data);
}

Ref<RDUniform> GPUClothSolver::make_uniform(int p_binding, const RID &p_buffer) const {
	Ref<RDUniform> uniform;
	uniform.instantiate();
	uniform->set_uniform_type(RenderingDevice::UNIFORM_TYPE_STORAGE_BUFFER);
	uniform->set_binding(p_binding);
	uniform->add_id(p_buffer);
	return uniform;
}

Ref<RDUniform> GPUClothSolver::make_image_uniform(int p_binding, const RID &p_image) const {
	Ref<RDUniform> uniform = make_uniform(p_binding, p_image);
	uniform->set_uniform_type(RenderingDevice::UNIFORM_TYPE_IMAGE);
	return uniform;
}

RID GPUClothSolver::uniform_set(const RID &p_shader, std::initializer_list<Ref<RDUniform>> p_uniforms) const {
	TypedArray<RDUniform> uniforms;
	for (const Ref<RDUniform> &uniform : p_uniforms) {
		uniforms.append(uniform);
	}
	return rd->uniform_set_create(uniforms, p_shader, 0);
}

void GPUClothSolver::make_pass(Pass &r_pass, const char *p_shader) {
	r_pass.shader = load_shader(p_shader);
	r_pass.pipeline = rd->compute_pipeline_create(r_pass.shader);
}

void GPUClothSolver::gpu_do_init(const Dictionary &p_data) {
	rd = RenderingServer::get_singleton()->get_rendering_device();
	auto bytes = [&p_data](const char *key) { return (PackedByteArray)p_data[key]; };
	auto buffer = [this](const PackedByteArray &data) { return make_buffer(data.size(), data); };
	auto at_least = [this](int64_t size, const PackedByteArray &data) { return make_buffer(MAX((int64_t)data.size(), size), data); };
	const PackedByteArray positions = bytes("pos_bytes");
	const PackedByteArray collider_bytes = bytes("col_bytes");

	// ── storage buffers ──
	positions_buffer = buffer(positions);
	predicted_buffer = buffer(positions);
	velocities_buffer = buffer(bytes("vel_bytes"));
	constraints_buffer = at_least(64, bytes("con_bytes"));
	lambda_buffer = buffer(sized(MAX(constraint_count * 4, (int64_t)16))); // (XPBD: reset by the first iteration of every substep)
	colliders_buffer = at_least(64, collider_bytes);
	colliders_prev_buffer = at_least(64, collider_bytes);
	prev_col_bytes = collider_bytes;
	rest_positions_buffer = buffer(bytes("rest_bytes"));
	bone_indices_buffer = buffer(bytes("bone_idx_bytes"));
	bone_weights_skin_buffer = buffer(bytes("bone_w_bytes"));
	bone_transforms_buffer = at_least(64, bytes("bone_mat_bytes"));
	cloth_weights_buffer = buffer(bytes("cloth_w_bytes"));
	skinned_targets_buffer = buffer(positions);
	if (collider_tri_count > 0) {
		collider_tri_buffer = rd->storage_buffer_create(MAX((int64_t)collider_tri_bytes.size(), (int64_t)64));
	}
	face_normals_buffer = rd->storage_buffer_create(MAX(tri_count * 16, (int64_t)64));
	indices_gpu_buffer = buffer(bytes("idx_bytes"));
	if (peer_proxy_tri_count > 0) {
		peer_proxy_indices_buffer = buffer(bytes("peer_proxy_idx_bytes"));
	}
	vert_tri_counts_buffer = buffer(bytes("adj_counts_bytes"));
	vert_tri_offsets_buffer = buffer(bytes("adj_offsets_bytes"));
	vert_tri_list_buffer = at_least(16, bytes("adj_list_bytes"));
	if (has_anchors) {
		bindings_buffer = at_least(16, bytes("binding_bytes"));
		pin_overrides_buffer = at_least(16, bytes("pin_override_bytes"));
	}

	// ── output images, and the lookup from render vertex to particle ──
	Ref<RDTextureFormat> format;
	format.instantiate();
	format->set_format(RenderingDevice::DATA_FORMAT_R32G32B32A32_SFLOAT);
	format->set_width(tex_w);
	format->set_height(tex_h);
	format->set_usage_bits(RenderingDevice::TEXTURE_USAGE_STORAGE_BIT | RenderingDevice::TEXTURE_USAGE_SAMPLING_BIT | RenderingDevice::TEXTURE_USAGE_CAN_UPDATE_BIT);
	Ref<RDTextureView> view;
	view.instantiate();
	positions_img_rid = rd->texture_create(format, view);
	normals_img_rid = rd->texture_create(format, view);
	positions_tex->set_texture_rd_rid(positions_img_rid);
	normals_tex->set_texture_rd_rid(normals_img_rid);
	Ref<RDTextureFormat> lookup_format;
	lookup_format.instantiate();
	lookup_format->set_format(RenderingDevice::DATA_FORMAT_R32G32B32A32_SFLOAT);
	lookup_format->set_width(render_tex_w);
	lookup_format->set_height(render_tex_h);
	lookup_format->set_usage_bits(RenderingDevice::TEXTURE_USAGE_SAMPLING_BIT | RenderingDevice::TEXTURE_USAGE_CAN_UPDATE_BIT);
	welded_index_lookup_rid = rd->texture_create(lookup_format, view);
	rd->texture_update(welded_index_lookup_rid, 0, bytes("lookup_bytes"));
	welded_index_tex->set_texture_rd_rid(welded_index_lookup_rid);

	// ── shaders and pipelines ──
	const bool has_triangles = collider_tri_count > 0;
	const bool has_peers = !peer_cloth_solvers.is_empty();
	make_pass(skin_pass, "cloth_skin.glsl");
	make_pass(predict_pass, "cloth_predict.glsl");
	make_pass(solve_pass, "cloth_solve.glsl");
	make_pass(update_pass, "cloth_update.glsl");
	make_pass(collide_pass, "cloth_collide.glsl");
	make_pass(warm_start_pass, "cloth_warm_start.glsl");
	make_pass(normals_pass, "cloth_normals.glsl");
	make_pass(output_pass, "cloth_output.glsl");
	make_pass(skin_collide_pass, "cloth_skin_collide.glsl");
	if (edge_collision) {
		make_pass(collide_edges_pass, "cloth_collide_edges.glsl");
	}
	if (has_triangles) {
		make_pass(collide_tris_pass, "cloth_collide_triangles.glsl");
		make_pass(skin_collide_tris_pass, "cloth_skin_collide_triangles.glsl");
	}
	if (has_peers || self_collide) { // (the peer shader is also the self collision: a flag in the push constant)
		peer_collide_shader = load_shader("cloth_collide_peer.glsl");
		peer_collide_pipeline = rd->compute_pipeline_create(peer_collide_shader);
	}
	if (has_peers) {
		peer_skin_collide_shader = load_shader("cloth_skin_collide_peer.glsl");
		peer_skin_collide_pipeline = rd->compute_pipeline_create(peer_skin_collide_shader);
	}
	if (has_anchors) {
		make_pass(fishing_pass, "cloth_fishing.glsl");
		make_pass(pin_override_pass, "cloth_pin_override.glsl");
	}

	// ── uniform sets ──
	auto storage = [this](int binding, const RID &rid) { return make_uniform(binding, rid); };
	skin_pass.uniform_set = uniform_set(skin_pass.shader, { storage(0, rest_positions_buffer), storage(1, bone_indices_buffer), storage(2, bone_weights_skin_buffer),
			storage(3, bone_transforms_buffer), storage(4, skinned_targets_buffer) });
	predict_pass.uniform_set = uniform_set(predict_pass.shader, { storage(0, positions_buffer), storage(1, predicted_buffer), storage(2, velocities_buffer), storage(5, skinned_targets_buffer) });
	solve_pass.uniform_set = uniform_set(solve_pass.shader, { storage(1, predicted_buffer), storage(3, constraints_buffer), storage(8, lambda_buffer) });
	update_pass.uniform_set = uniform_set(update_pass.shader, { storage(0, positions_buffer), storage(1, predicted_buffer), storage(2, velocities_buffer), storage(5, cloth_weights_buffer),
			storage(6, skinned_targets_buffer) });
	collide_pass.uniform_set = uniform_set(collide_pass.shader, { storage(0, positions_buffer), storage(1, predicted_buffer), storage(4, colliders_buffer), storage(5, skinned_targets_buffer),
			storage(6, colliders_prev_buffer) });
	if (edge_collision) {
		collide_edges_pass.uniform_set = uniform_set(collide_edges_pass.shader, { storage(0, positions_buffer), storage(1, predicted_buffer), storage(3, constraints_buffer),
				storage(4, colliders_buffer), storage(6, colliders_prev_buffer) });
		collide_edges_push = sized(32);
	}
	warm_start_pass.uniform_set = uniform_set(warm_start_pass.shader, { storage(0, positions_buffer), storage(1, predicted_buffer), storage(2, velocities_buffer), storage(4, skinned_targets_buffer) });
	normals_pass.uniform_set = uniform_set(normals_pass.shader, { storage(0, positions_buffer), storage(1, indices_gpu_buffer), storage(2, face_normals_buffer) });
	output_pass.uniform_set = uniform_set(output_pass.shader, { storage(0, positions_buffer), storage(1, face_normals_buffer), storage(2, vert_tri_counts_buffer),
			storage(3, vert_tri_offsets_buffer), storage(4, vert_tri_list_buffer), make_image_uniform(5, positions_img_rid), make_image_uniform(6, normals_img_rid) });
	if (has_anchors) {
		fishing_pass.uniform_set = uniform_set(fishing_pass.shader, { storage(1, predicted_buffer), storage(7, bindings_buffer) });
		pin_override_pass.uniform_set = uniform_set(pin_override_pass.shader, { storage(0, skinned_targets_buffer), storage(1, pin_overrides_buffer) });
	}
	skin_collide_pass.uniform_set = uniform_set(skin_collide_pass.shader, { storage(0, skinned_targets_buffer), storage(1, colliders_buffer) });
	if (has_triangles) {
		collide_tris_pass.uniform_set = uniform_set(collide_tris_pass.shader, { storage(0, positions_buffer), storage(1, predicted_buffer), storage(4, collider_tri_buffer),
				storage(5, cloth_weights_buffer), storage(6, skinned_targets_buffer) });
		skin_collide_tris_pass.uniform_set = uniform_set(skin_collide_tris_pass.shader, { storage(0, skinned_targets_buffer), storage(1, collider_tri_buffer) });
	}
	if (self_collide && peer_proxy_tri_count > 0) {
		self_collide_uniform_set = uniform_set(peer_collide_shader, { storage(0, positions_buffer), storage(1, predicted_buffer), storage(2, positions_buffer),
				storage(3, peer_proxy_indices_buffer), storage(5, cloth_weights_buffer) });
		self_collide_push = sized(32);
		self_collide_push.encode_u32(0, particle_count);
		self_collide_push.encode_u32(4, peer_proxy_tri_count);
		self_collide_push.encode_float(8, self_collide_thickness);
		self_collide_push.encode_float(12, collider_friction);
		self_collide_push.encode_u32(16, 1); // is_self
		UtilityFunctions::print(vformat("[GPUCloth] Self-collide wired: %d proxy tris, thickness %.4f m", peer_proxy_tri_count, self_collide_thickness));
	} else if (self_collide) {
		UtilityFunctions::push_warning("[GPUCloth] self_collide is enabled but peer_collider_voxel_resolution = 0 (no proxy mesh built) — self-collision disabled. Set peer_collider_voxel_resolution > 0.");
	}
	gpu_init_done = true; // (the peers are wired from the first simulate on: they may still be initialising)
	UtilityFunctions::print("[GPUCloth] GPU init complete on render thread.");
}

// One compute pass followed by a barrier.
void GPUClothSolver::dispatch(int64_t p_list, const RID &p_pipeline, const RID &p_set, const PackedByteArray &p_push, int64_t p_push_size, int64_t p_groups) const {
	rd->compute_list_bind_compute_pipeline(p_list, p_pipeline);
	rd->compute_list_bind_uniform_set(p_list, p_set, 0);
	rd->compute_list_set_push_constant(p_list, p_push, p_push_size);
	rd->compute_list_dispatch(p_list, p_groups, 1, 1);
	rd->compute_list_add_barrier(p_list);
}

// Once: skin, pins, push the targets out of whatever they start inside, and copy them to the particles.
void GPUClothSolver::gpu_do_warm_start() {
	const int64_t groups = groups_of(particle_count);
	const int64_t list = rd->compute_list_begin();
	if (use_skinning) {
		dispatch(list, skin_pass.pipeline, skin_pass.uniform_set, skin_push, 64, groups);
	}
	if (has_anchors && !pin_map.empty()) {
		dispatch(list, pin_override_pass.pipeline, pin_override_pass.uniform_set, pin_override_push, 16, groups_of(pin_map.size()));
	}
	if (collider_count > 0) {
		skin_collide_push.encode_u32(4, collider_count);
		dispatch(list, skin_collide_pass.pipeline, skin_collide_pass.uniform_set, skin_collide_push, 16, groups);
	}
	if (collider_tri_count > 0) {
		dispatch(list, skin_collide_tris_pass.pipeline, skin_collide_tris_pass.uniform_set, collide_tris_push, 16, groups);
	}
	for (const Peer &peer : peers) {
		dispatch(list, peer_skin_collide_pipeline, peer.sanitize_uniform_set, peer.push, 32, groups);
	}
	PackedByteArray push = sized(16);
	push.encode_u32(0, particle_count);
	dispatch(list, warm_start_pass.pipeline, warm_start_pass.uniform_set, push, 16, groups);
	dispatch_output_passes(list, groups, flip_normals ? -1.0 : 1.0);
	rd->compute_list_end();
	UtilityFunctions::print("[GPUCloth] Warm start complete.");
}

// Game thread: pack this frame's poses, pins, inertia, wind and gravity and hand them to the render thread.
void GPUClothSolver::simulate(double p_delta) {
	const double sub_delta = p_delta / (double)substeps;
	const PackedByteArray bones = pack_bone_matrices();
	const PackedByteArray collider_bytes = collider_count > 0 ? pack_colliders() : PackedByteArray();
	const PackedByteArray triangle_bytes = collider_tri_count > 0 ? pack_collider_tris() : PackedByteArray();
	Node3D *reference = ref_node();

	const double pin_lerp = CLAMP(pin_smooth_speed * p_delta, 0.0, 1.0);
	const Transform3D ref_inverse = reference->get_global_transform().affine_inverse();
	if (has_anchors) {
		for (Pin &pin : pin_map) {
			const Node3D *marker = Object::cast_to<Node3D>(ObjectDB::get_instance(pin.marker));
			if (marker == nullptr) {
				continue;
			}
			pin.smoothed = pin.smoothed.lerp(ref_inverse.xform(marker->get_global_position()), (real_t)pin_lerp);
		}
		pack_pin_overrides(pin_overrides_bytes);
	}

	// inertia: the particles live in the reference frame, so its motion is subtracted from them to make them lag
	const Vector3 moved = reference->get_global_position() - prev_skel_world_pos;
	const Vector3 moved_local = reference->get_global_transform().basis.inverse().xform(moved);
	const Vector3 inertia_step = moved_local * inertia_scale / (real_t)substeps;
	prev_skel_world_pos = reference->get_global_position();
	const Basis counter = (reference->get_global_transform().basis.inverse() * prev_skel_world_basis).orthonormalized();
	const Quaternion full = counter.get_rotation_quaternion();
	Quaternion per_step = Quaternion().slerp(full, (real_t)(1.0 / (double)substeps));
	per_step = Quaternion().slerp(per_step, (real_t)rotational_inertia_scale);
	prev_skel_world_basis = reference->get_global_transform().basis;

	const double t = (double)Time::get_singleton()->get_ticks_msec() / 1000.0 * wind_frequency;
	const Vector3 gust = Vector3((real_t)(std::sin(t * 1.7) + std::sin(t * 3.1 + 1.3)), (real_t)(std::sin(t * 1.3 + 2.0) + std::sin(t * 2.7 + 0.7)),
								 (real_t)(std::sin(t * 2.1 + 4.0) + std::sin(t * 1.9 + 3.1))) *
			0.5f;
	const Vector3 blowing = wind + wind.length() * gust * (real_t)wind_turbulence;
	const Vector3 local_wind = get_global_transform().basis.inverse().xform(blowing);
	const Vector3 local_gravity = reference->get_global_transform().basis.inverse().xform(gravity);

	// the 96 byte push constant of predict / solve / update / collide
	pbd_push.encode_float(0, sub_delta);
	pbd_push.encode_float(4, local_gravity.x);
	pbd_push.encode_u32(8, particle_count);
	pbd_push.encode_u32(12, constraint_count);
	pbd_push.encode_float(16, damping);
	pbd_push.encode_float(20, max_speed);
	pbd_push.encode_u32(24, collider_count);
	pbd_push.encode_u32(28, 0);
	pbd_push.encode_float(32, inertia_step.x);
	pbd_push.encode_float(36, inertia_step.y);
	pbd_push.encode_float(40, inertia_step.z);
	pbd_push.encode_float(44, max_travel_distance); // (rigged: stays close to the body; unrigged: a leash to the rest pose; 0: off)
	pbd_push.encode_float(48, local_wind.x);
	pbd_push.encode_float(52, local_wind.y);
	pbd_push.encode_float(56, local_wind.z);
	pbd_push.encode_float(60, 1.0 / (double)substeps);
	pbd_push.encode_float(64, per_step.x);
	pbd_push.encode_float(68, per_step.y);
	pbd_push.encode_float(72, per_step.z);
	pbd_push.encode_float(76, per_step.w);
	pbd_push.encode_float(80, local_gravity.y);
	pbd_push.encode_float(84, local_gravity.z);
	pbd_push.encode_float(88, free_side_collision ? 1.0 : 0.0);
	pbd_push.encode_float(92, 0.0);

	Array arguments;
	arguments.append(bones);
	arguments.append(collider_bytes);
	arguments.append(pbd_push.duplicate());
	arguments.append(has_anchors ? pin_overrides_bytes.duplicate() : PackedByteArray());
	arguments.append(triangle_bytes);
	arguments.append(flip_normals ? -1.0 : 1.0);
	arguments.append(substeps);
	arguments.append(solver_iterations);
	RenderingServer::get_singleton()->call_on_render_thread(Callable(this, "_gpu_do_simulate").bindv(arguments));
}

void GPUClothSolver::gpu_do_simulate(const PackedByteArray &p_bones, const PackedByteArray &p_colliders, PackedByteArray p_push, const PackedByteArray &p_pins,
		const PackedByteArray &p_tris, double p_flip, int64_t p_substeps, int64_t p_iterations) {
	if (p_bones.size() > 0) {
		rd->buffer_update(bone_transforms_buffer, 0, p_bones.size(), p_bones);
	}
	if (p_colliders.size() > 0) {
		if (prev_col_bytes.size() == p_colliders.size()) {
			rd->buffer_update(colliders_prev_buffer, 0, prev_col_bytes.size(), prev_col_bytes);
		} else {
			rd->buffer_update(colliders_prev_buffer, 0, p_colliders.size(), p_colliders);
		}
		rd->buffer_update(colliders_buffer, 0, p_colliders.size(), p_colliders);
		prev_col_bytes = p_colliders;
	}
	if (has_anchors && p_pins.size() > 0) {
		rd->buffer_update(pin_overrides_buffer, 0, p_pins.size(), p_pins);
	}
	if (p_tris.size() > 0) {
		rd->buffer_update(collider_tri_buffer, 0, p_tris.size(), p_tris);
	}
	ensure_peer_uniform_sets();

	const int64_t groups = groups_of(particle_count);
	const int64_t list = rd->compute_list_begin();
	if (use_skinning) {
		dispatch(list, skin_pass.pipeline, skin_pass.uniform_set, skin_push, 64, groups);
	}
	if (has_anchors && !pin_map.empty()) {
		dispatch(list, pin_override_pass.pipeline, pin_override_pass.uniform_set, pin_override_push, 16, groups_of(pin_map.size()));
	}
	// once a frame: the targets pushed out of the colliders, so the anchors are reachable from outside them
	if (collider_count > 0) {
		skin_collide_push.encode_u32(4, collider_count);
		dispatch(list, skin_collide_pass.pipeline, skin_collide_pass.uniform_set, skin_collide_push, 16, groups);
	}
	if (collider_tri_count > 0) {
		dispatch(list, skin_collide_tris_pass.pipeline, skin_collide_tris_pass.uniform_set, collide_tris_push, 16, groups);
	}
	for (const Peer &peer : peers) {
		dispatch(list, peer_skin_collide_pipeline, peer.sanitize_uniform_set, peer.push, 32, groups);
	}
	const bool native_contact = !native_collider_data.is_empty();
	auto bind = [this, list](const RID &pipeline, const RID &set) {
		rd->compute_list_bind_compute_pipeline(list, pipeline);
		rd->compute_list_bind_uniform_set(list, set, 0);
	};
	auto run = [this, list](const PackedByteArray &push, int64_t size, int64_t count) {
		rd->compute_list_set_push_constant(list, push, size);
		rd->compute_list_dispatch(list, count, 1, 1);
		rd->compute_list_add_barrier(list);
	};
	for (int64_t step = 0; step < p_substeps; step++) {
		// the colliders' place this substep (1: the current pose; less: between last frame's and this one)
		const double blend = interpolate_colliders ? (double)(step + 1) / (double)p_substeps : 1.0;
		p_push.encode_float(92, blend);
		collide_edges_blend = blend;
		dispatch(list, predict_pass.pipeline, predict_pass.uniform_set, p_push, 96, groups);
		// iterations x colour groups, with the collision inside the loop
		bind(solve_pass.pipeline, solve_pass.uniform_set);
		for (int64_t iteration = 0; iteration < p_iterations; iteration++) {
			const uint32_t reset = iteration == 0 ? 0x80000000u : 0u; // (XPBD: the first iteration treats lambda as 0)
			for (const Group &group : constraint_groups) {
				p_push.encode_u32(12, group.count);
				p_push.encode_u32(28, (uint32_t)group.offset | reset);
				run(p_push, 96, groups_of(group.count));
			}
			if (collider_count > 0) {
				p_push.encode_u32(12, constraint_count);
				p_push.encode_float(28, collider_friction); // (the collide shader reads friction where solve reads its offset)
				dispatch(list, collide_pass.pipeline, collide_pass.uniform_set, p_push, 96, groups);
				if (edge_collision) {
					bind(collide_edges_pass.pipeline, collide_edges_pass.uniform_set);
					collide_edges_push.encode_u32(8, collider_count);
					collide_edges_push.encode_float(12, collide_edges_blend);
					collide_edges_push.encode_float(16, 1.0 / (double)p_substeps);
					for (const Group &group : constraint_groups) {
						collide_edges_push.encode_u32(0, group.offset);
						collide_edges_push.encode_u32(4, group.count);
						run(collide_edges_push, 32, groups_of(group.count));
					}
				}
				bind(solve_pass.pipeline, solve_pass.uniform_set);
			}
			if (collider_tri_count > 0 && !native_contact) { // (the signed contact of the exact surface is run once a substep, below)
				dispatch(list, collide_tris_pass.pipeline, collide_tris_pass.uniform_set, collide_tris_push, 32, groups);
				bind(solve_pass.pipeline, solve_pass.uniform_set);
			}
		}
		// fishing line: a hard limit, once after the iterations
		if (has_anchors) {
			dispatch(list, fishing_pass.pipeline, fishing_pass.uniform_set, fishing_push, 16, groups);
		}
		for (size_t i = 0; i < peers.size(); i++) {
			dispatch(list, peer_collide_pipeline, peers[i].uniform_set, peers[i].push, 32, groups);
		}
		if (self_collide_uniform_set.is_valid()) {
			dispatch(list, peer_collide_pipeline, self_collide_uniform_set, self_collide_push, 32, groups);
		}
		if (native_contact) { // (fishing and peers can move cloth after the body contact: restored last)
			dispatch(list, collide_tris_pass.pipeline, collide_tris_pass.uniform_set, collide_tris_push, 32, groups);
		}
		// update: the soft pull toward the targets and the travel limit
		p_push.encode_u32(12, constraint_count);
		p_push.encode_u32(28, 0);
		dispatch(list, update_pass.pipeline, update_pass.uniform_set, p_push, 96, groups);
	}
	dispatch_output_passes(list, groups, p_flip);
	rd->compute_list_end();
}

// Normals, then positions and normals into the textures the cloth shader reads.
void GPUClothSolver::dispatch_output_passes(int64_t p_list, int64_t p_groups, double p_flip) {
	PackedByteArray push = sized(16);
	push.encode_u32(0, tri_count);
	push.encode_float(4, p_flip);
	dispatch(p_list, normals_pass.pipeline, normals_pass.uniform_set, push, 16, groups_of(tri_count));
	rd->compute_list_bind_compute_pipeline(p_list, output_pass.pipeline);
	rd->compute_list_bind_uniform_set(p_list, output_pass.uniform_set, 0);
	rd->compute_list_set_push_constant(p_list, output_push, 16);
	rd->compute_list_dispatch(p_list, p_groups, 1, 1);
}
