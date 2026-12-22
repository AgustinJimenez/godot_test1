// GPUClothSolver: the debug overlay and the readbacks (each stalls the GPU: tuning and tests only).
#include "gpu_cloth_native.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/rendering_server.hpp>

#include <cmath>

using namespace godot;

namespace {

Vector3 point_at(const PackedByteArray &p_data, int64_t p_index) {
	return Vector3((real_t)p_data.decode_float(p_index * 16), (real_t)p_data.decode_float(p_index * 16 + 4), (real_t)p_data.decode_float(p_index * 16 + 8));
}

void line(const Ref<ImmediateMesh> &p_mesh, const Color &p_colour, const Vector3 &p_from, const Vector3 &p_to) {
	p_mesh->surface_set_color(p_colour);
	p_mesh->surface_add_vertex(p_from);
	p_mesh->surface_set_color(p_colour);
	p_mesh->surface_add_vertex(p_to);
}

Vector3 on_circle(const Vector3 &p_x, const Vector3 &p_y, double p_angle, double p_radius) {
	return p_x * (real_t)(std::cos(p_angle) * p_radius) + p_y * (real_t)(std::sin(p_angle) * p_radius);
}

// Three circles.
void sphere(const Ref<ImmediateMesh> &p_mesh, const Vector3 &p_centre, double p_radius, const Color &p_colour) {
	const int SEGMENTS = 12;
	const Vector3 pairs[3][2] = { { Vector3(1, 0, 0), Vector3(0, 1, 0) }, { Vector3(1, 0, 0), Vector3(0, 0, -1) }, { Vector3(0, 1, 0), Vector3(0, 0, -1) } };
	for (const auto &pair : pairs) {
		for (int i = 0; i < SEGMENTS; i++) {
			line(p_mesh, p_colour, p_centre + on_circle(pair[0], pair[1], (double)i * Math_TAU / SEGMENTS, p_radius), p_centre + on_circle(pair[0], pair[1], (double)(i + 1) * Math_TAU / SEGMENTS, p_radius));
		}
	}
}

// Two end circles, four lines and two caps; a == b draws as a sphere.
void capsule(const Ref<ImmediateMesh> &p_mesh, const Vector3 &p_a, const Vector3 &p_b, double p_radius, const Color &p_colour) {
	const int SEGMENTS = 16;
	const Vector3 axis = p_b - p_a;
	const double length = axis.length();
	const Vector3 direction = length > 1e-5 ? axis / (real_t)length : Vector3(0, 1, 0);
	Vector3 x = direction.cross(Vector3(0, 1, 0));
	if (x.length_squared() < 0.01f) {
		x = direction.cross(Vector3(1, 0, 0));
	}
	x.normalize();
	const Vector3 y = direction.cross(x).normalized();
	for (int i = 0; i < SEGMENTS; i++) {
		const Vector3 from = on_circle(x, y, (double)i * Math_TAU / SEGMENTS, p_radius);
		const Vector3 to = on_circle(x, y, (double)(i + 1) * Math_TAU / SEGMENTS, p_radius);
		line(p_mesh, p_colour, p_a + from, p_a + to);
		if (length > 1e-5) {
			line(p_mesh, p_colour, p_b + from, p_b + to);
		}
	}
	if (length > 1e-5) {
		for (int k = 0; k < 4; k++) {
			const Vector3 off = on_circle(x, y, (double)k * Math_PI * 0.5, p_radius);
			line(p_mesh, p_colour, p_a + off, p_b + off);
		}
	}
	const int HALF = SEGMENTS / 2;
	for (int i = 0; i < HALF; i++) {
		const double from = (double)i * Math_PI / HALF;
		const double to = (double)(i + 1) * Math_PI / HALF;
		line(p_mesh, p_colour, p_a + on_circle(x, -direction, from, p_radius), p_a + on_circle(x, -direction, to, p_radius));
		line(p_mesh, p_colour, p_a + on_circle(y, -direction, from, p_radius), p_a + on_circle(y, -direction, to, p_radius));
		if (length > 1e-5) {
			line(p_mesh, p_colour, p_b + on_circle(x, direction, from, p_radius), p_b + on_circle(x, direction, to, p_radius));
			line(p_mesh, p_colour, p_b + on_circle(y, direction, from, p_radius), p_b + on_circle(y, direction, to, p_radius));
		}
	}
}

} // namespace

void GPUClothSolver::ensure_debug_setup() {
	if (debug_setup_done) {
		return;
	}
	Ref<ImmediateMesh> lines;
	lines.instantiate();
	MeshInstance3D *overlay = memnew(MeshInstance3D);
	overlay->set_mesh(lines);
	overlay->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	overlay->set_gi_mode(GeometryInstance3D::GI_MODE_DISABLED);
	overlay->set_as_top_level(true);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	material->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	overlay->set_material_override(material);
	add_child(overlay);
	debug_mesh_id = overlay->get_instance_id();
	debug_setup_done = true;
}

// The positions of a few frames from now in latest_positions.
void GPUClothSolver::request_positions() {
	if (rd != nullptr) {
		position_requests.push_back(Engine::get_singleton()->get_process_frames());
		RenderingServer::get_singleton()->call_on_render_thread(Callable(this, "_read_positions_render"));
	}
}

void GPUClothSolver::read_positions_render() {
	if (rd == nullptr || !positions_buffer.is_valid()) {
		return;
	}
	call_deferred("_store_positions", rd->buffer_get_data(positions_buffer));
}

void GPUClothSolver::store_positions(const PackedByteArray &p_data) {
	if (!position_requests.empty()) {
		latest_positions_frame = position_requests.front();
		position_requests.erase(position_requests.begin());
	}
	const int64_t count = MIN(particle_count, (int64_t)p_data.size() / 16);
	PackedVector3Array result;
	result.resize(count);
	for (int64_t i = 0; i < count; i++) {
		result.set(i, point_at(p_data, i));
	}
	latest_positions = result;
}

void GPUClothSolver::debug_readback() {
	if (rd == nullptr) {
		return;
	}
	call_deferred("_debug_apply", rd->buffer_get_data(positions_buffer), rd->buffer_get_data(velocities_buffer));
}

// The particles as crosses (red anchored .. green free) with yellow velocity lines, the colliders and the peers' proxy.
void GPUClothSolver::debug_apply(const PackedByteArray &p_positions, const PackedByteArray &p_velocities) {
	MeshInstance3D *overlay = Object::cast_to<MeshInstance3D>(ObjectDB::get_instance(debug_mesh_id));
	if (!debug_setup_done || overlay == nullptr) {
		return;
	}
	const Ref<ImmediateMesh> mesh = overlay->get_mesh();
	mesh->clear_surfaces();
	mesh->surface_begin(Mesh::PRIMITIVE_LINES);
	if (debug_show_particles && p_positions.size() >= particle_count * 16) {
		const real_t s = (real_t)debug_particle_size;
		const Color velocity_colour(1.0f, 1.0f, 0.0f, 0.9f);
		for (int64_t p = 0; p < particle_count; p++) {
			const Vector3 at = point_at(p_positions, p);
			const Vector3 velocity = point_at(p_velocities, p);
			const float weight = p < debug_cloth_weights.size() ? debug_cloth_weights[p] : 1.0f;
			const Color colour(1.0f - weight, weight, 0.0f, 0.9f);
			line(mesh, colour, at + Vector3(s, 0, 0), at - Vector3(s, 0, 0));
			line(mesh, colour, at + Vector3(0, s, 0), at - Vector3(0, s, 0));
			line(mesh, colour, at + Vector3(0, 0, s), at - Vector3(0, 0, s));
			if (velocity.length() > 0.01f) {
				line(mesh, velocity_colour, at, at + velocity * 0.05f);
			}
		}
	}
	if (debug_show_colliders) {
		draw_debug_colliders(mesh);
	}
	if (debug_show_peer_proxy && peer_proxy_indices.size() >= 3 && p_positions.size() >= particle_count * 16) {
		draw_debug_peer_proxy(mesh, p_positions);
	}
	mesh->surface_end();
}

// Cyan: bone capsules; yellow: body spheres; magenta: authored colliders (boxes are not drawn); green: the body triangles.
void GPUClothSolver::draw_debug_colliders(const Ref<ImmediateMesh> &p_mesh) {
	if (use_skinning) {
		for (const Capsule &c : auto_colliders) {
			capsule(p_mesh, bone_pose(c.bone_a).origin, bone_pose(c.bone_b).origin, c.radius, Color(0.2f, 1.0f, 1.0f, 0.85f));
		}
		for (const Sphere &s : auto_spheres) {
			sphere(p_mesh, bone_pose(s.bone).xform(s.local), s.radius, Color(1.0f, 0.85f, 0.2f, 0.7f));
		}
	}
	const Transform3D cloth_inverse = ref_node()->get_global_transform().affine_inverse();
	for (const uint64_t id : colliders) {
		const GPUClothCollider *collider = Object::cast_to<GPUClothCollider>(ObjectDB::get_instance(id));
		if (collider == nullptr || collider->get_shape() == GPUClothCollider::BOX) {
			continue;
		}
		const PackedFloat32Array floats = collider->pack_collider_data(cloth_inverse);
		capsule(p_mesh, Vector3(floats[0], floats[1], floats[2]), Vector3(floats[4], floats[5], floats[6]), floats[3], Color(1.0f, 0.3f, 0.9f, 0.85f));
	}
	if (use_skinning) {
		const Color colour(0.4f, 1.0f, 0.4f, 0.85f);
		for (size_t t = 0; t + 2 < collider_tri_verts.size(); t += 3) {
			Vector3 at[3];
			for (int c = 0; c < 3; c++) {
				at[c] = bone_pose(collider_tri_verts[t + c].bone).xform(collider_tri_verts[t + c].local);
			}
			line(p_mesh, colour, at[0], at[1]);
			line(p_mesh, colour, at[1], at[2]);
			line(p_mesh, colour, at[2], at[0]);
		}
	}
}

void GPUClothSolver::draw_debug_peer_proxy(const Ref<ImmediateMesh> &p_mesh, const PackedByteArray &p_positions) const {
	const Color colour(1.0f, 0.55f, 0.1f, 0.85f);
	for (int64_t t = 0; t < peer_proxy_indices.size() / 3; t++) {
		const Vector3 a = point_at(p_positions, peer_proxy_indices[t * 3]);
		const Vector3 b = point_at(p_positions, peer_proxy_indices[t * 3 + 1]);
		const Vector3 c = point_at(p_positions, peer_proxy_indices[t * 3 + 2]);
		line(p_mesh, colour, a, b);
		line(p_mesh, colour, b, c);
		line(p_mesh, colour, c, a);
	}
}
