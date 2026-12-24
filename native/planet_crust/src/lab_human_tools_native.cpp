#include "lab_human_tools_native.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cstdio>
#include <set>
#include <vector>

namespace godot {

MeshInstance3D *lab_take_mesh(const String &p_path) {
	const Ref<PackedScene> packed = ResourceLoader::get_singleton()->load(p_path);
	ERR_FAIL_COND_V(packed.is_null(), nullptr);
	Node *scene = packed->instantiate();
	MeshInstance3D *found = lab_first<MeshInstance3D>(scene);
	if (found != nullptr && found != scene) {
		found->get_parent()->remove_child(found);
		found->set_owner(nullptr);
		memdelete(scene);
	}
	return found;
}

Dictionary lab_body_hair_joints(const String &p_gender) {
	static const char *const JOINTS[][2] = { { "shoulder_l", "LeftArm" }, { "shoulder_r", "RightArm" }, { "elbow_l", "LeftForeArm" }, { "elbow_r", "RightForeArm" },
		{ "wrist_l", "LeftHand" }, { "wrist_r", "RightHand" }, { "hip_l", "LeftUpLeg" }, { "hip_r", "RightUpLeg" }, { "knee_l", "LeftLeg" }, { "knee_r", "RightLeg" },
		{ "ankle_l", "LeftFoot" }, { "ankle_r", "RightFoot" }, { "neck", "Neck" }, { "hips", "Hips" } };
	Dictionary out;
	const String path = vformat("res://assets/models/humans/%s_rig.json", p_gender.to_lower());
	if (!FileAccess::file_exists(path)) {
		return out;
	}
	const Variant rig = JSON::parse_string(FileAccess::get_file_as_string(path));
	if (rig.get_type() != Variant::DICTIONARY) {
		return out;
	}
	const Array bones = Dictionary(rig)["bones"];
	const Array heads = Dictionary(rig)["head"];
	for (const auto &joint : JOINTS) {
		const int64_t i = bones.find("mixamorig:" + String(joint[1]));
		if (i >= 0) {
			const Array head = heads[i];
			out[joint[0]] = Vector3((double)head[0], (double)head[1], (double)head[2]);
		}
	}
	return out;
}

PackedVector3Array lab_eye_centres(const Ref<ArrayMesh> &p_eyes) {
	Vector3 plus, minus;
	int n_plus = 0, n_minus = 0;
	const PackedVector3Array points = p_eyes->surface_get_arrays(0)[Mesh::ARRAY_VERTEX];
	for (const Vector3 &p : points) {
		(p.x > 0.0 ? plus : minus) += p;
		(p.x > 0.0 ? n_plus : n_minus)++;
	}
	PackedVector3Array out;
	out.push_back(plus / (real_t)MAX(n_plus, 1));
	out.push_back(minus / (real_t)MAX(n_minus, 1));
	return out;
}

PackedFloat32Array lab_cloth_buffer(const GPUClothSolver *p_solver, const RID &p_buffer) {
	RenderingDevice *device = Object::cast_to<RenderingDevice>(p_solver->peek_rd());
	return device != nullptr ? device->buffer_get_data(p_buffer).to_float32_array() : PackedFloat32Array();
}

namespace lab_cloth_overlap {

int last_inside = -1;

namespace {

char worst_text[320] = "";
std::vector<Vector3> leg_points, leg_normals;
double leg_worst = 1.0e9;
int leg_most = 0;

Dictionary garment_of(const Object *p_solver) { return p_solver->get_meta("garment"); }

// The garments of an outfit, inside out (each solver carries its garment's recipe, ClothSetup).
std::vector<GPUClothSolver *> by_layer(const Array &p_solvers) {
	std::vector<GPUClothSolver *> layered;
	for (int64_t i = 0; i < p_solvers.size(); i++) {
		GPUClothSolver *solver = Object::cast_to<GPUClothSolver>((Object *)p_solvers[i]);
		if (solver != nullptr && solver->has_meta("garment")) {
			layered.push_back(solver);
		}
	}
	std::stable_sort(layered.begin(), layered.end(), [](GPUClothSolver *a, GPUClothSolver *b) { return (int)garment_of(a)["layer"] < (int)garment_of(b)["layer"]; });
	return layered;
}

// (Ericson, Real-Time Collision Detection 5.1.5)
Vector3 closest_on_triangle(const Vector3 &p, const Vector3 &a, const Vector3 &b, const Vector3 &c) {
	const Vector3 ab = b - a, ac = c - a, ap = p - a, bp = p - b, cp = p - c;
	const double d1 = ab.dot(ap), d2 = ac.dot(ap), d3 = ab.dot(bp), d4 = ac.dot(bp), d5 = ab.dot(cp), d6 = ac.dot(cp);
	if (d1 <= 0.0 && d2 <= 0.0) {
		return a;
	}
	if (d3 >= 0.0 && d4 <= d3) {
		return b;
	}
	const double vc = d1 * d4 - d3 * d2;
	if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
		return a + ab * (real_t)(d1 / (d1 - d3));
	}
	if (d6 >= 0.0 && d5 <= d6) {
		return c;
	}
	const double vb = d5 * d2 - d1 * d6;
	if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
		return a + ac * (real_t)(d2 / (d2 - d6));
	}
	const double va = d3 * d6 - d5 * d4;
	if (va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0) {
		return b + (c - b) * (real_t)((d4 - d3) / ((d4 - d3) + (d5 - d6)));
	}
	const double denom = 1.0 / (va + vb + vc);
	return a + ab * (real_t)(vb * denom) + ac * (real_t)(vc * denom);
}

int surface_inside(const GPUClothSolver *p_upper, const GPUClothSolver *p_lower, double &r_worst) {
	const PackedFloat32Array up = lab_cloth_buffer(p_upper, p_upper->peek_positions_buffer());
	const PackedFloat32Array lp = lab_cloth_buffer(p_lower, p_lower->peek_positions_buffer());
	std::vector<Vector3> lower(lp.size() / 4);
	double top = -1.0e9;
	for (size_t i = 0; i < lower.size(); i++) {
		lower[i] = lab_vec4(lp, i);
		top = MAX(top, (double)lower[i].y);
	}
	// the lower garment's triangles near its top (where an upper layer can cover it), in particle indices
	const PackedInt32Array source = p_lower->peek_src_indices(), welded = p_lower->peek_original_to_welded();
	std::vector<Vector3i> tris;
	for (int64_t t = 0; t < source.size() / 3; t++) {
		const Vector3i tri(welded[source[t * 3]], welded[source[t * 3 + 1]], welded[source[t * 3 + 2]]);
		if (lower[tri.x].y > top - 0.2) {
			tris.push_back(tri);
		}
	}
	int inside = 0;
	double worst = 0.0;
	for (int64_t i = 0; i < up.size() / 4; i++) {
		const Vector3 p = lab_vec4(up, i);
		if (p.y > top - 0.015) {
			continue; // (from 1.5 cm under the lower garment's top: at its edge the nearest feature is the edge itself and in / out has no sign)
		}
		double best_d = 1.0e9, best_gap = 1.0e9;
		Vector3 best_q;
		for (const Vector3i &tri : tris) {
			const Vector3 a = lower[tri.x];
			if (a.distance_squared_to(p) > 0.01) { // (more than 10 cm away: not the nearest)
				continue;
			}
			const Vector3 b = lower[tri.y], c = lower[tri.z];
			const Vector3 q = closest_on_triangle(p, a, b, c);
			const double d = q.distance_squared_to(p);
			if (d >= best_d) {
				continue;
			}
			Vector3 n = (b - a).cross(c - a);
			if (n.length_squared() < 1e-14) {
				continue;
			}
			n = -n.normalized(); // (our garments' winding gives inward normals: the solver's flip_normals is on for them)
			if (Math::abs(n.y) > 0.7) {
				continue; // (the rolled lip on top of a waistband faces up: "under" it is not inside the garment; the sides decide)
			}
			best_d = d;
			best_gap = (p - q).dot(n);
			best_q = q;
		}
		if (best_gap < -0.001) { // (1 mm: the sleeve checks' tolerance; the lab's particle surface and Blender's disagree by that much at a slope)
			inside++;
			if (best_gap < worst) {
				worst = best_gap;
				if (worst < r_worst) {
					r_worst = worst;
				}
				const String text = vformat("%s %.1f mm inside %s at %s (rest %s); the lower layer's top %.3f, nearest on it %s", p_upper->get_name(), -best_gap * 1000.0,
						p_lower->get_name(), p, p_upper->peek_welded_positions()[i], top, best_q);
				snprintf(worst_text, sizeof(worst_text), "%s", text.utf8().get_data());
			}
		}
	}
	return inside;
}

struct Row {
	double gap;
	Vector3 rest;
	double upper_move, lower_move;
};

} // namespace

String last_worst() { return String::utf8(worst_text); }

void measure_layers(const Array &p_solvers) {
	const std::vector<GPUClothSolver *> layered = by_layer(p_solvers);
	for (size_t k = 1; k < layered.size(); k++) {
		measure(layered[k], layered[k - 1]);
	}
}

void count_inside(const Array &p_solvers) {
	const std::vector<GPUClothSolver *> layered = by_layer(p_solvers);
	int total = 0;
	double worst = 0.0;
	worst_text[0] = 0;
	for (size_t k = 1; k < layered.size(); k++) {
		total += surface_inside(layered[k], layered[k - 1], worst);
	}
	last_inside = total;
}

int measure(const GPUClothSolver *p_upper, const GPUClothSolver *p_lower) {
	const PackedFloat32Array sp = lab_cloth_buffer(p_upper, p_upper->peek_positions_buffer());
	const PackedFloat32Array pp = lab_cloth_buffer(p_lower, p_lower->peek_positions_buffer());
	const PackedVector3Array s_rest = p_upper->peek_welded_positions(), p_rest = p_lower->peek_welded_positions();
	double top = -1.0e9;
	for (const Vector3 &v : p_rest) {
		top = MAX(top, (double)v.y);
	}
	Vector3 axis;
	int n_axis = 0;
	for (const Vector3 &v : p_rest) {
		if (v.y > top - 0.05) {
			axis += v;
			n_axis++;
		}
	}
	axis /= (real_t)MAX(n_axis, 1);
	std::vector<Row> rows;
	int inside = 0;
	for (int64_t i = 0; i < s_rest.size(); i++) {
		if (s_rest[i].y > top + 0.005) {
			continue;
		}
		const Vector3 s_now = lab_vec4(sp, i);
		int64_t best = 0;
		double best_d = 1.0e9;
		for (int64_t j = 0; j < p_rest.size(); j++) {
			if (p_rest[j].y < top - 0.12) {
				continue;
			}
			const double d = lab_vec4(pp, j).distance_squared_to(s_now);
			if (d < best_d) {
				best_d = d;
				best = j;
			}
		}
		const Vector3 p_now = lab_vec4(pp, best);
		const Vector3 out = Vector3(s_now.x - axis.x, 0.0, s_now.z - axis.z).normalized();
		const double gap = (s_now - p_now).dot(out);
		inside += gap < 0.0;
		rows.push_back({ gap, s_rest[i], (s_now - s_rest[i]).dot(out), (p_now - p_rest[best]).dot(out) });
	}
	static std::set<uint64_t> rest_done;
	if (rest_done.insert(p_upper->get_instance_id()).second) {
		// the same at rest, from the garments' own shapes: where the shirt is built inside the trousers
		Array rest_inside;
		for (int64_t i = 0; i < s_rest.size(); i++) {
			if (s_rest[i].y > top + 0.005) {
				continue;
			}
			int64_t best = 0;
			double best_d = 1.0e9;
			for (int64_t j = 0; j < p_rest.size(); j++) {
				const double d = p_rest[j].distance_squared_to(s_rest[i]);
				if (d < best_d) {
					best_d = d;
					best = j;
				}
			}
			const Vector3 out = Vector3(s_rest[i].x - axis.x, 0.0, s_rest[i].z - axis.z).normalized();
			const double gap = (s_rest[i] - p_rest[best]).dot(out);
			if (gap < 0.002) {
				rest_inside.append(vformat("(%.3f %.3f %.3f) %.4f", s_rest[i].x, s_rest[i].y, s_rest[i].z, gap));
			}
		}
		UtilityFunctions::print(vformat("CLOTH_OVERLAP rest: trousers top y %.3f axis %s, shirt particles closer than 2 mm or inside: %d  %s", top, axis, rest_inside.size(), rest_inside.slice(0, 30)));
	}
	std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) { return a.gap < b.gap; });
	UtilityFunctions::print("CLOTH_OVERLAP frame ", Engine::get_singleton()->get_process_frames(), " shirt particles over the trousers ", (int64_t)rows.size(), " inside ", inside);
	for (size_t k = 0; k < MIN((size_t)4, rows.size()); k++) {
		UtilityFunctions::print(vformat("CLOTH_OVERLAP   gap %.4f at rest %s  shirt moved %+.4f out, trousers %+.4f out", rows[k].gap, rows[k].rest, rows[k].upper_move, rows[k].lower_move));
	}
	return inside;
}

void back_hem(Object *p_solver) {
	const GPUClothSolver *solver = Object::cast_to<GPUClothSolver>(p_solver);
	const PackedFloat32Array now = lab_cloth_buffer(solver, solver->peek_positions_buffer());
	const PackedVector3Array rest = solver->peek_welded_positions();
	std::vector<std::pair<double, int64_t>> rows;
	for (int64_t i = 0; i < rest.size(); i++) {
		if (rest[i].y < 0.88 || rest[i].y > 1.0 || rest[i].z > -0.02 || Math::abs(rest[i].x) > 0.2) {
			continue;
		}
		rows.push_back({ (lab_vec4(now, i) - rest[i]).dot(Vector3(rest[i].x, 0.0, rest[i].z - 0.02).normalized()), i });
	}
	std::stable_sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
	UtilityFunctions::print("CLOTH_BACKHEM particles ", (int64_t)rows.size());
	for (size_t k = 0; k < MIN((size_t)10, rows.size()); k++) {
		const Vector3 at = rest[rows[k].second], move = lab_vec4(now, rows[k].second) - at;
		UtilityFunctions::print(vformat("CLOTH_BACKHEM   in %+.4f rest (%.3f %.3f %.3f) move (%.4f %.4f %.4f)", rows[k].first, at.x, at.y, at.z, move.x, move.y, move.z));
	}
}

void legs(Object *p_solver, Object *p_body) {
	const GPUClothSolver *solver = Object::cast_to<GPUClothSolver>(p_solver);
	const MeshInstance3D *body = Object::cast_to<MeshInstance3D>(p_body);
	if (leg_points.empty()) {
		const Array arrays = Ref<ArrayMesh>(body->get_mesh())->surface_get_arrays(0);
		const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX], normals = arrays[Mesh::ARRAY_NORMAL];
		for (int64_t i = 0; i < vertices.size(); i++) {
			if (vertices[i].y < 0.55 && vertices[i].y > 0.12) {
				leg_points.push_back(vertices[i]);
				leg_normals.push_back(normals[i]);
			}
		}
	}
	const PackedFloat32Array now = lab_cloth_buffer(solver, solver->peek_positions_buffer());
	const PackedVector3Array rest = solver->peek_welded_positions();
	int inside = 0;
	double worst = 1.0e9;
	Vector3 worst_at;
	for (int64_t i = 0; i < rest.size(); i++) {
		if (rest[i].y > 0.5 || rest[i].y < 0.15) {
			continue;
		}
		const Vector3 p = lab_vec4(now, i);
		size_t best = 0;
		double best_d = 1.0e9;
		for (size_t j = 0; j < leg_points.size(); j++) {
			const double d = leg_points[j].distance_squared_to(p);
			if (d < best_d) {
				best_d = d;
				best = j;
			}
		}
		const double out = (p - leg_points[best]).dot(leg_normals[best]);
		inside += out < 0.0;
		if (out < worst) {
			worst = out;
			worst_at = rest[i];
		}
	}
	leg_worst = MIN(leg_worst, worst);
	leg_most = MAX(leg_most, inside);
	UtilityFunctions::print(vformat("CLOTH_LEGS frame %d inside %d closest %+.4f at %s   (run: most inside %d, closest %+.4f)", Engine::get_singleton()->get_process_frames(), inside, worst, worst_at, leg_most, leg_worst));
}

} // namespace lab_cloth_overlap

} // namespace godot
