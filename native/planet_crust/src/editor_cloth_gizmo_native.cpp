// The GPU cloth gizmos: the collider's wire shape, and the solver's rest state (CPU only, it does not run the simulation).
#include "editor_plugins_native.h"

#include <godot_cpp/classes/marker3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <cmath>
#include <vector>

using namespace godot;

namespace {

const int SEGMENTS = 24;

void add_circle(PackedVector3Array &r_lines, const Vector3 &p_center, double p_radius, const Vector3 &p_normal) {
	Vector3 ax = p_normal.cross(Vector3(0, 1, 0));
	if (ax.length_squared() < (real_t)0.01) {
		ax = p_normal.cross(Vector3(0, 0, -1));
	}
	ax = ax.normalized();
	const Vector3 ay = p_normal.cross(ax).normalized();
	for (int i = 0; i < SEGMENTS; i++) {
		const double a0 = i * Math_TAU / SEGMENTS;
		const double a1 = (i + 1) * Math_TAU / SEGMENTS;
		r_lines.push_back(p_center + (ax * (real_t)std::cos(a0) + ay * (real_t)std::sin(a0)) * (real_t)p_radius);
		r_lines.push_back(p_center + (ax * (real_t)std::cos(a1) + ay * (real_t)std::sin(a1)) * (real_t)p_radius);
	}
}

void add_semicircle(PackedVector3Array &r_lines, const Vector3 &p_center, double p_radius, const Vector3 &p_side, bool p_top) {
	const int half = SEGMENTS / 2;
	const double up = p_top ? 1.0 : -1.0;
	for (int i = 0; i < half; i++) {
		const double a0 = i * Math_PI / half;
		const double a1 = (i + 1) * Math_PI / half;
		r_lines.push_back(p_center + (p_side * (real_t)std::cos(a0) + Vector3(0, 1, 0) * (real_t)std::sin(a0) * (real_t)up) * (real_t)p_radius);
		r_lines.push_back(p_center + (p_side * (real_t)std::cos(a1) + Vector3(0, 1, 0) * (real_t)std::sin(a1) * (real_t)up) * (real_t)p_radius);
	}
}

void add_box(PackedVector3Array &r_lines, const Vector3 &p_extents) {
	const real_t x = p_extents.x, y = p_extents.y, z = p_extents.z;
	const Vector3 c[8] = { Vector3(-x, -y, -z), Vector3(x, -y, -z), Vector3(x, y, -z), Vector3(-x, y, -z), Vector3(-x, -y, z), Vector3(x, -y, z), Vector3(x, y, z), Vector3(-x, y, z) };
	const int edges[12][2] = { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
	for (const auto &edge : edges) {
		r_lines.push_back(c[edge[0]]);
		r_lines.push_back(c[edge[1]]);
	}
}

void add_cross(PackedVector3Array &r_lines, const Vector3 &p_at, double p_size) {
	const real_t s = (real_t)p_size;
	for (const Vector3 &axis : { Vector3(s, 0, 0), Vector3(0, s, 0), Vector3(0, 0, s) }) {
		r_lines.push_back(p_at + axis);
		r_lines.push_back(p_at - axis);
	}
}

} // namespace

void GpuClothGizmoLines::_bind_methods() {
	const StringName cls = get_class_static();
	ClassDB::bind_static_method(cls, D_METHOD("collider", "node"), &GpuClothGizmoLines::collider);
	ClassDB::bind_static_method(cls, D_METHOD("solver", "solver"), &GpuClothGizmoLines::solver);
}

PackedVector3Array GpuClothGizmoLines::collider(GPUClothCollider *p_node) {
	PackedVector3Array lines;
	ERR_FAIL_NULL_V(p_node, lines);
	const double radius = p_node->get_radius();
	if (p_node->get_shape() == GPUClothCollider::SPHERE) {
		add_circle(lines, Vector3(), radius, Vector3(0, 1, 0));
		add_circle(lines, Vector3(), radius, Vector3(1, 0, 0));
		add_circle(lines, Vector3(), radius, Vector3(0, 0, -1));
	} else if (p_node->get_shape() == GPUClothCollider::CAPSULE) {
		const double half_inner = MAX(p_node->get_height() * 0.5 - radius, 0.0);
		const Vector3 top = Vector3(0, 1, 0) * (real_t)half_inner;
		const Vector3 bottom = Vector3(0, -1, 0) * (real_t)half_inner;
		add_circle(lines, top, radius, Vector3(0, 1, 0));
		add_circle(lines, bottom, radius, Vector3(0, 1, 0));
		for (int i = 0; i < 4; i++) {
			const double a = i * Math_PI * 0.5;
			const Vector3 off = Vector3((real_t)std::cos(a), 0.0, (real_t)std::sin(a)) * (real_t)radius;
			lines.push_back(top + off);
			lines.push_back(bottom + off);
		}
		add_semicircle(lines, top, radius, Vector3(1, 0, 0), true);
		add_semicircle(lines, top, radius, Vector3(0, 0, -1), true);
		add_semicircle(lines, bottom, radius, Vector3(1, 0, 0), false);
		add_semicircle(lines, bottom, radius, Vector3(0, 0, -1), false);
	} else {
		add_box(lines, p_node->get_extents());
	}
	return lines;
}

// Welds the target mesh as the solver does, skins it at the current pose with the runtime's matrix convention (bone global pose * bind pose) and draws a cross
// per particle coloured by cloth weight, plus a line from each pin marker to the particle it will snap to.
Dictionary GpuClothGizmoLines::solver(GPUClothSolver *p_solver) {
	Dictionary out;
	ERR_FAIL_NULL_V(p_solver, out);
	MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(p_solver->get_node_or_null(p_solver->get_target_mesh()));
	if (instance == nullptr || instance->get_mesh().is_null()) {
		return out;
	}
	const Dictionary extracted = GPUClothSolver::extract_mesh_data(instance->get_mesh());
	const PackedVector3Array vertices = extracted.get("vertices", PackedVector3Array());
	const PackedColorArray colors = extracted.get("colors", PackedColorArray());
	const PackedInt32Array bones = extracted.get("bones", PackedInt32Array());
	const PackedFloat32Array weights = extracted.get("weights", PackedFloat32Array());
	if (vertices.is_empty()) {
		return out;
	}
	const Dictionary welded = GPUClothSolver::weld_vertices(vertices, p_solver->get_weld_epsilon());
	const PackedVector3Array positions = welded.get("welded_positions", PackedVector3Array());
	const PackedInt32Array to_welded = welded.get("original_to_welded", PackedInt32Array());
	const int64_t particles = positions.size();
	if (particles == 0) {
		return out;
	}
	// the first source vertex of each particle gives its bone weights
	std::vector<int64_t> first(particles, -1);
	for (int64_t i = 0; i < vertices.size(); i++) {
		if (first[to_welded[i]] == -1) {
			first[to_welded[i]] = i;
		}
	}
	// the particle's cloth weight is the minimum of its copies (the most pinned wins), as the runtime has it
	std::vector<double> weight_min(particles, 2.0);
	if (!colors.is_empty()) {
		const int64_t channel = p_solver->get_cloth_weight_channel();
		for (int64_t i = 0; i < vertices.size(); i++) {
			const Color c = colors[i];
			const double value = CLAMP((double)(channel == 1 ? c.g : (channel == 2 ? c.b : (channel == 3 ? c.a : c.r))), 0.0, 1.0);
			const int64_t w = to_welded[i];
			if (value < weight_min[w]) {
				weight_min[w] = value;
			}
		}
	}
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(p_solver->get_node_or_null(p_solver->get_skeleton()));
	const Ref<Skin> skin = instance->get_skin();
	const bool skinned = skeleton != nullptr && skin.is_valid() && !bones.is_empty() && !weights.is_empty() && bones.size() == vertices.size() * 4;
	std::vector<Transform3D> matrices;
	if (skinned) {
		matrices.resize(skin->get_bind_count());
		for (int bind = 0; bind < skin->get_bind_count(); bind++) {
			int bone = skin->get_bind_bone(bind);
			if (bone < 0) {
				bone = skeleton->find_bone(skin->get_bind_name(bind));
			}
			if (bone >= 0) {
				matrices[bind] = skeleton->get_bone_global_pose(bone) * skin->get_bind_pose(bind);
			}
		}
	}
	const Transform3D inverse = p_solver->get_global_transform().affine_inverse();
	const Transform3D skinned_to_solver = skinned ? inverse * skeleton->get_global_transform() : Transform3D();
	const Transform3D unskinned_to_solver = inverse * (skeleton != nullptr ? skeleton->get_global_transform() : instance->get_global_transform());
	PackedVector3Array anchored, blend, free_points, no_colors;
	std::vector<Vector3> local(particles);
	const double size = p_solver->get_debug_particle_size();
	for (int64_t w = 0; w < particles; w++) {
		const Vector3 v = positions[w];
		if (skinned) {
			const int64_t source = first[w];
			Vector3 total;
			double sum = 0.0;
			for (int k = 0; k < 4; k++) {
				const double weight = weights[source * 4 + k];
				const int64_t bind = bones[source * 4 + k];
				if (weight <= 0.0001 || bind < 0 || bind >= (int64_t)matrices.size()) {
					continue;
				}
				total += (real_t)weight * matrices[bind].xform(v);
				sum += weight;
			}
			local[w] = sum > 0.0 ? skinned_to_solver.xform(total) : unskinned_to_solver.xform(v);
		} else {
			local[w] = unskinned_to_solver.xform(v);
		}
		if (colors.is_empty()) {
			add_cross(no_colors, local[w], size);
		} else if (weight_min[w] < 0.01) {
			add_cross(anchored, local[w], size);
		} else if (weight_min[w] > 0.99) {
			add_cross(free_points, local[w], size);
		} else {
			add_cross(blend, local[w], size);
		}
	}
	if (!anchored.is_empty()) {
		out["anchored"] = anchored;
	}
	if (!blend.is_empty()) {
		out["blend"] = blend;
	}
	if (!free_points.is_empty()) {
		out["free"] = free_points;
	}
	if (!no_colors.is_empty()) {
		out["no_colors"] = no_colors;
	}
	// pin lines: the nearest particle in world space, as the runtime searches
	const Transform3D global = p_solver->get_global_transform();
	const Array targets = p_solver->get_pin_targets();
	PackedVector3Array pins;
	for (int64_t t = 0; t < targets.size(); t++) {
		const NodePath path = targets[t];
		if (path.is_empty()) {
			continue;
		}
		Node3D *marker = Object::cast_to<Node3D>(p_solver->get_node_or_null(path));
		if (marker == nullptr) {
			continue;
		}
		const Vector3 at = marker->get_global_position();
		int64_t best = 0;
		double best_distance = INFINITY;
		for (int64_t w = 0; w < particles; w++) {
			const double distance = at.distance_squared_to(global.xform(local[w]));
			if (distance < best_distance) {
				best_distance = distance;
				best = w;
			}
		}
		pins.push_back(inverse.xform(at));
		pins.push_back(local[best]);
	}
	if (!pins.is_empty()) {
		out["pin_lines"] = pins;
	}
	return out;
}

GpuClothColliderGizmo::GpuClothColliderGizmo() {
	create_material("main", Color(0.0, 0.85, 1.0));
}

bool GpuClothColliderGizmo::_has_gizmo(Node3D *p_node) const {
	return Object::cast_to<GPUClothCollider>(p_node) != nullptr;
}

void GpuClothColliderGizmo::_redraw(const Ref<EditorNode3DGizmo> &p_gizmo) {
	Ref<EditorNode3DGizmo> gizmo = p_gizmo;
	gizmo->clear();
	GPUClothCollider *node = Object::cast_to<GPUClothCollider>(gizmo->get_node_3d());
	if (node != nullptr) {
		gizmo->add_lines(GpuClothGizmoLines::collider(node), get_material("main", gizmo));
	}
}

GpuClothSolverGizmo::GpuClothSolverGizmo() {
	create_material("anchored", Color(1.0, 0.25, 0.25));  // cloth weight < 0.01
	create_material("blend", Color(1.0, 0.9, 0.25));      // 0.01 .. 0.99
	create_material("free", Color(0.3, 1.0, 0.3));        // > 0.99
	create_material("pin_lines", Color(1.0, 0.3, 0.9));   // marker -> snapped particle
	create_material("no_colors", Color(0.4, 0.6, 1.0));   // the mesh has no vertex colours
}

bool GpuClothSolverGizmo::_has_gizmo(Node3D *p_node) const {
	return Object::cast_to<GPUClothSolver>(p_node) != nullptr;
}

void GpuClothSolverGizmo::_redraw(const Ref<EditorNode3DGizmo> &p_gizmo) {
	Ref<EditorNode3DGizmo> gizmo = p_gizmo;
	gizmo->clear();
	GPUClothSolver *solver_node = Object::cast_to<GPUClothSolver>(gizmo->get_node_3d());
	if (solver_node == nullptr) {
		return;
	}
	const Dictionary lines = GpuClothGizmoLines::solver(solver_node);
	const Array names = lines.keys();
	for (int64_t i = 0; i < names.size(); i++) {
		gizmo->add_lines(lines[names[i]], get_material(names[i], gizmo));
	}
}

void GpuClothEditorPlugin::_enter_tree() {
	collider_gizmo.instantiate();
	add_node_3d_gizmo_plugin(collider_gizmo);
	solver_gizmo.instantiate();
	add_node_3d_gizmo_plugin(solver_gizmo);
}

void GpuClothEditorPlugin::_exit_tree() {
	remove_node_3d_gizmo_plugin(collider_gizmo);
	remove_node_3d_gizmo_plugin(solver_gizmo);
	collider_gizmo.unref();
	solver_gizmo.unref();
}
