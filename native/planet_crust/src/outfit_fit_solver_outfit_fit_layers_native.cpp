#include "outfit_fit_solver_native_internal.h"

namespace {
const double COMPONENT_DEPTH_CELL_SIZE = 0.03;
const int AUTO_FIT_PASSES = 3;
const double AUTO_MAX_STEP = 0.03;
const int AUTO_SMOOTH_PASSES = 2;
const double AUTO_SMOOTH_BLEND = 0.4;
const double CLOTH_LAYER_STEP = 0.003;
const int CLOTH_LAYER_MAX_PASSES = 12;
const double COLLISION_STEP = 0.002;
const int COLLISION_PASSES = 16;
const double LAYER_CLEARANCE = 0.002;
const double RIGID_CLEARANCE_MARGIN = 0.005;

bool nearer_sample(const Variant &p_first, const Variant &p_second) {
	return ((Vector2)p_first).x < ((Vector2)p_second).x;
}

Dictionary collision_mesh(const Dictionary &p_descriptor, const Dictionary &p_context) {
	const Dictionary surface = p_descriptor["surface"];
	const PackedVector3Array vertices = OutfitFitGeometry::skin_vertices_world(mesh_of(p_descriptor["mesh_instance"]), surface["arrays"]);
	const PackedInt32Array indices = p_descriptor["indices"];
	AABB bounds;
	bool has_bounds = false;
	TypedArray<Dictionary> triangles;
	Dictionary projections;
	Dictionary depth_samples;
	const PackedInt32Array own = p_descriptor["vertex_indices"];
	const Array body_triangles = p_context["body_triangles"];
	const Dictionary body_grid = p_context["body_grid"];
	const double cell_size = p_context["body_cell_size"];
	const double search_radius = p_context["search_radius"];
	const double normal_sign = p_context["body_normal_sign"];
	for (int64_t i = 0; i < own.size(); i++) {
		const int64_t vertex = own[i];
		const Vector3 point = vertices[vertex];
		const AABB point_bounds(point, Vector3());
		bounds = has_bounds ? bounds.merge(point_bounds) : point_bounds;
		has_bounds = true;
		const Dictionary projection = OutfitFitGeometry::closest_body_projection(point, body_triangles, body_grid, cell_size, search_radius, normal_sign);
		if (projection.is_empty()) {
			continue;
		}
		const Vector3 normal = projection["normal"];
		const double depth = (point - (Vector3)projection["position"]).dot(normal);
		const Vector3i cell = OutfitFitGeometry::grid_cell(projection["position"], COMPONENT_DEPTH_CELL_SIZE);
		Dictionary entry;
		entry["cell"] = cell;
		entry["depth"] = depth;
		entry["normal"] = normal;
		entry["position"] = projection["position"];
		projections[vertex] = entry;
		Array samples = depth_samples.get(cell, Array());
		const Vector3 body = projection["position"];
		samples.append(Vector4(body.x, body.y, body.z, (real_t)depth));
		depth_samples[cell] = samples;
	}
	std::map<Key3, size_t> cell_at;
	std::vector<Vector3i> cells;
	std::vector<PackedInt32Array> buckets;
	for (int64_t start = 0; start + 2 < indices.size(); start += 3) {
		const Vector3 a = vertices[indices[start]];
		const Vector3 b = vertices[indices[start + 1]];
		const Vector3 c = vertices[indices[start + 2]];
		AABB triangle_bounds(a, Vector3());
		triangle_bounds.expand_to(b);
		triangle_bounds.expand_to(c);
		const int64_t stored = triangles.size();
		Dictionary triangle;
		triangle["a"] = a;
		triangle["b"] = b;
		triangle["c"] = c;
		triangle["normal"] = (b - a).cross(c - a).normalized();
		triangles.append(triangle);
		const Vector3i low = OutfitFitGeometry::grid_cell(triangle_bounds.position, cell_size);
		const Vector3i high = OutfitFitGeometry::grid_cell(triangle_bounds.position + triangle_bounds.size, cell_size);
		for (int x = low.x; x <= high.x; x++) {
			for (int y = low.y; y <= high.y; y++) {
				for (int z = low.z; z <= high.z; z++) {
					const auto added = cell_at.emplace(Key3{ x, y, z }, cells.size());
					if (added.second) {
						cells.push_back(Vector3i(x, y, z));
						buckets.push_back(PackedInt32Array());
					}
					buckets[added.first->second].push_back((int32_t)stored);
				}
			}
		}
	}
	Dictionary grid;
	for (size_t i = 0; i < cells.size(); i++) {
		grid[cells[i]] = buckets[i];
	}
	Dictionary out;
	out["mesh_key"] = p_descriptor["mesh_key"];
	out["surface_index"] = p_descriptor["surface_index"];
	out["vertices"] = vertices;
	out["indices"] = indices;
	out["bounds"] = bounds;
	out["triangles"] = triangles;
	out["grid"] = grid;
	out["projections"] = projections;
	out["depth_samples"] = depth_samples;
	return out;
}

bool is_selected(const Dictionary &p_descriptor, const String &p_mesh_key, int64_t p_surface, int64_t p_component) {
	return (String)p_descriptor["mesh_key"] == p_mesh_key && (int64_t)p_descriptor["surface_index"] == p_surface && (p_component < 0 || (int64_t)p_descriptor["component_index"] == p_component);
}

Variant neighbor_depth(const Dictionary &p_samples, const Vector3i &p_center, const Vector3 &p_position) {
	Array nearest;
	for (int x = -1; x < 2; x++) {
		for (int y = -1; y < 2; y++) {
			for (int z = -1; z < 2; z++) {
				const Vector3i cell = p_center + Vector3i(x, y, z);
				if (!p_samples.has(cell)) {
					continue;
				}
				const Array samples = p_samples[cell];
				for (int64_t i = 0; i < samples.size(); i++) {
					const Vector4 sample = samples[i];
					const double distance = p_position.distance_to(Vector3(sample.x, sample.y, sample.z));
					if (distance > 0.06) {
						continue;
					}
					nearest.append(Vector2((real_t)distance, sample.w));
				}
			}
		}
	}
	nearest.sort_custom(callable_mp_static(&nearer_sample));
	if (nearest.is_empty()) {
		return Variant();
	}
	double weighted = 0.0;
	double total = 0.0;
	for (int64_t i = 0; i < std::min((int64_t)nearest.size(), (int64_t)4); i++) {
		const Vector2 sample = nearest[i];
		const double weight = 1.0 / std::max((double)sample.x, 0.001);
		weighted += sample.y * weight;
		total += weight;
	}
	return weighted / total;
}

int64_t separate_pair(const Dictionary &p_moving, const Dictionary &p_moving_collision, const Dictionary &p_reference, Dictionary &p_offsets, const Dictionary &p_context, double p_direction) {
	const String mesh_key = p_moving["mesh_key"];
	const int64_t surface = p_moving["surface_index"];
	MeshInstance3D *mesh = mesh_of(p_moving["mesh_instance"]);
	Array mesh_offsets = p_offsets[mesh_key];
	PackedVector3Array offsets = mesh_offsets[surface];
	Vector3 *write = offsets.ptrw();
	const bool same_surface = mesh_key == (String)p_reference["mesh_key"] && surface == (int64_t)p_reference["surface_index"];
	const PackedVector3Array world = p_moving_collision["vertices"];
	const double maximum = p_context["maximum_offset"];
	const double layer_step = p_context["layer_step"];
	const double body_clearance = p_context["body_clearance"];
	int64_t pushed = 0;
	auto push = [&](int64_t vertex, const Vector3 &pushed_world) {
		const Vector3 current = world[vertex];
		const Vector3 delta = mesh->to_local(pushed_world) - mesh->to_local(current);
		write[vertex] = (write[vertex] + delta).limit_length((real_t)maximum);
		pushed++;
	};
	if (same_surface) {
		const Dictionary projections = p_moving_collision["projections"];
		const Dictionary samples = p_reference["depth_samples"];
		const double clearance = p_context["layer_clearance"];
		const PackedInt32Array own = p_moving["vertex_indices"];
		for (int64_t i = 0; i < own.size(); i++) {
			const int64_t vertex = own[i];
			if (!projections.has(vertex)) {
				continue;
			}
			const Dictionary projection = projections[vertex];
			const Variant reference = neighbor_depth(samples, projection["cell"], projection["position"]);
			if (reference.get_type() == Variant::NIL) {
				continue;
			}
			const double depth = projection["depth"];
			double distance = 0.0;
			if (p_direction > 0.0) {
				distance = (double)reference + clearance - depth;
			} else {
				distance = depth - ((double)reference - clearance);
				distance = std::min(distance, depth - body_clearance);
			}
			distance = std::min(distance, layer_step);
			if (distance <= 0.0) {
				continue;
			}
			push(vertex, world[vertex] + (Vector3)projection["normal"] * (real_t)distance * (real_t)p_direction);
		}
	} else {
		const Dictionary intersections = OutfitFitGeometry::find_intersections(world, p_moving_collision["indices"], p_reference["triangles"], p_reference["grid"], p_context["body_cell_size"], 1.0);
		const Array marked = ((Dictionary)intersections["cloth_vertices"]).keys();
		if (marked.is_empty()) {
			return 0;
		}
		const Array body_triangles = p_context["body_triangles"];
		const Dictionary body_grid = p_context["body_grid"];
		for (int64_t i = 0; i < marked.size(); i++) {
			const int64_t vertex = marked[i];
			const Vector3 current = world[vertex];
			const Dictionary projection = OutfitFitGeometry::closest_body_projection(current, body_triangles, body_grid, p_context["body_cell_size"], p_context["search_radius"], p_context["body_normal_sign"]);
			if (projection.is_empty()) {
				continue;
			}
			const Vector3 normal = projection["normal"];
			const double depth = (current - (Vector3)projection["position"]).dot(normal);
			double distance = layer_step;
			if (p_direction < 0.0) {
				distance = std::min(distance, depth - body_clearance);
			}
			if (distance <= 0.0) {
				continue;
			}
			push(vertex, current + normal * (real_t)distance * (real_t)p_direction);
		}
	}
	mesh_offsets[surface] = offsets;
	p_offsets[mesh_key] = mesh_offsets;
	return pushed;
}

double contact_error(double p_signed_distance, double p_clearance, bool p_intersects, bool p_enforce_clearance) {
	if (p_enforce_clearance && !p_intersects) {
		return std::max(p_clearance + RIGID_CLEARANCE_MARGIN - p_signed_distance, 0.0);
	}
	return OutfitFitGeometry::clipping_error(p_signed_distance, p_clearance, p_intersects, COLLISION_STEP);
}

int64_t resolve_body_intersections(const Dictionary &p_context, double p_clearance, const String &p_filter_mesh, int64_t p_filter_surface, int64_t p_filter_component) {
	const Dictionary mesh_states = p_context["mesh_states"];
	Dictionary auto_offsets = p_context["auto_offsets"];
	const Array body_triangles = p_context["body_triangles"];
	const Dictionary body_grid = p_context["body_grid"];
	const double cell_size = p_context["body_cell_size"];
	const double normal_sign = p_context["body_normal_sign"];
	const Callable rebuild = p_context["rebuild_geometry"];
	const Callable project = p_context["closest_body_projection"];
	const bool filtering = !p_filter_mesh.is_empty() && p_filter_surface >= 0;
	int64_t remaining = 0;
	for (int pass = 0; pass < COLLISION_PASSES; pass++) {
		int64_t pushed = 0;
		const Array keys = mesh_states.keys();
		for (int64_t k = 0; k < keys.size(); k++) {
			const String mesh_key = keys[k];
			if (filtering && mesh_key != p_filter_mesh) {
				continue;
			}
			const Dictionary state = mesh_states[keys[k]];
			MeshInstance3D *mesh = mesh_of(state["node"]);
			const Array surfaces = state["surfaces"];
			Array mesh_offsets = auto_offsets[mesh_key];
			for (int64_t s = 0; s < surfaces.size(); s++) {
				if (filtering && s != p_filter_surface) {
					continue;
				}
				const Dictionary surface = surfaces[s];
				if (!(bool)surface["is_clothing"]) {
					continue;
				}
				const Dictionary allowed = OutfitFitComponents::vertex_set(surface, filtering ? p_filter_component : -1);
				const Array arrays = surface["arrays"];
				const PackedVector3Array world = OutfitFitGeometry::skin_vertices_world(mesh, arrays);
				const Dictionary intersections = OutfitFitGeometry::find_intersections(world, arrays[Mesh::ARRAY_INDEX], body_triangles, body_grid, cell_size, normal_sign);
				const Array marked = ((Dictionary)intersections["cloth_vertices"]).keys();
				const Dictionary normals = intersections["cloth_normals"];
				PackedVector3Array offsets = mesh_offsets[s];
				Vector3 *write = offsets.ptrw();
				for (int64_t i = 0; i < marked.size(); i++) {
					const int64_t vertex = marked[i];
					if (!allowed.is_empty() && !allowed.has(vertex)) {
						continue;
					}
					const Vector3 current = world[vertex];
					Vector3 normal = ((Vector3)normals.get(vertex, Vector3())).normalized();
					if (normal.is_zero_approx()) {
						const Dictionary projection = project.call(current, String());
						if (projection.is_empty()) {
							continue;
						}
						normal = projection["normal"];
					}
					const Vector3 moved = current + normal * (real_t)std::max(COLLISION_STEP, p_clearance * 0.5);
					write[vertex] += mesh->to_local(moved) - mesh->to_local(current);
					pushed++;
				}
				mesh_offsets[s] = offsets;
			}
			auto_offsets[mesh_key] = mesh_offsets;
		}
		OutfitFitComponents::synchronize_auto_offset_constraints(mesh_states, auto_offsets, p_filter_mesh, p_filter_surface);
		remaining = pushed;
		if (pushed == 0) {
			break;
		}
		rebuild.call();
	}
	return remaining;
}

} // namespace

int64_t OutfitFitLayers::resolve_pass(const Dictionary &p_mesh_states, Dictionary p_offsets, const Dictionary &p_authored_order, const Dictionary &p_context, const String &p_filter_mesh,
		int64_t p_filter_surface, int64_t p_filter_component, int64_t p_target_level) {
	const TypedArray<Dictionary> descriptors = descriptors_of(p_mesh_states);
	Dictionary by_id;
	for (int64_t i = 0; i < descriptors.size(); i++) {
		by_id[((Dictionary)descriptors[i])["id"]] = descriptors[i];
	}
	Dictionary collision_meshes;
	const bool filtering = !p_filter_mesh.is_empty() && p_filter_surface >= 0;
	int64_t pushed = 0;
	const Array pairs = p_authored_order.get("pairs", Array());
	for (int64_t i = 0; i < pairs.size(); i++) {
		const Dictionary pair = pairs[i];
		if (p_target_level >= 0 && (int64_t)pair["level"] != p_target_level) {
			continue;
		}
		const Dictionary outer = by_id.get(pair["outer_id"], Dictionary());
		const Dictionary inner = by_id.get(pair["inner_id"], Dictionary());
		if (outer.is_empty() || inner.is_empty()) {
			continue;
		}
		Dictionary moving = outer;
		Dictionary reference = inner;
		double direction = 1.0;
		if (filtering) {
			const bool outer_selected = is_selected(outer, p_filter_mesh, p_filter_surface, p_filter_component);
			const bool inner_selected = is_selected(inner, p_filter_mesh, p_filter_surface, p_filter_component);
			if (!outer_selected) {
				if (!inner_selected) {
					continue;
				}
				moving = inner;
				reference = outer;
				direction = -1.0;
			}
		}
		for (const Dictionary &descriptor : { moving, reference }) {
			if (!collision_meshes.has(descriptor["id"])) {
				collision_meshes[descriptor["id"]] = collision_mesh(descriptor, p_context);
			}
		}
		const Dictionary moving_collision = collision_meshes[moving["id"]];
		const Dictionary reference_collision = collision_meshes[reference["id"]];
		if (!((AABB)moving_collision["bounds"]).intersects((AABB)reference_collision["bounds"])) {
			continue;
		}
		pushed += separate_pair(moving, moving_collision, reference_collision, p_offsets, p_context, direction);
	}
	return pushed;
}

void OutfitFitSolver::_bind_methods() {
	ClassDB::bind_static_method("OutfitFitSolver", D_METHOD("run", "context", "clearance", "filter_mesh", "filter_surface", "filter_component"), &OutfitFitSolver::run, DEFVAL(String()), DEFVAL(-1), DEFVAL(-1));
}

Dictionary OutfitFitSolver::run(const Dictionary &p_context, double p_clearance, const String &p_filter_mesh, int64_t p_filter_surface, int64_t p_filter_component) {
	const Dictionary mesh_states = p_context["mesh_states"];
	Dictionary auto_offsets = p_context["auto_offsets"];
	const Array body_triangles = p_context["body_triangles"];
	const Dictionary body_grid = p_context["body_grid"];
	const double cell_size = p_context["body_cell_size"];
	const double normal_sign = p_context["body_normal_sign"];
	const double search_radius = p_context["search_radius"];
	const double maximum_offset = p_context["maximum_offset"];
	const Callable rebuild = p_context["rebuild_geometry"];
	const Callable project = p_context["closest_body_projection"];
	const Dictionary minimum_clearance = p_context.get("minimum_clearance_vertices", Dictionary());
	const bool filtering = !p_filter_mesh.is_empty() && p_filter_surface >= 0;
	const Dictionary authored = OutfitFitLayers::compute_authored_order(mesh_states, body_triangles, body_grid, cell_size, normal_sign, search_radius);
	Dictionary layer_context;
	layer_context["body_triangles"] = body_triangles;
	layer_context["body_grid"] = body_grid;
	layer_context["body_cell_size"] = cell_size;
	layer_context["body_normal_sign"] = normal_sign;
	layer_context["search_radius"] = search_radius;
	layer_context["body_clearance"] = p_clearance;
	layer_context["layer_clearance"] = LAYER_CLEARANCE;
	layer_context["layer_step"] = CLOTH_LAYER_STEP;
	layer_context["maximum_offset"] = maximum_offset;
	rebuild.call();
	int64_t adjusted = 0;
	int64_t skipped = 0;
	// Solve every garment vertex, including the cloth between visible controls.
	for (int iteration = 0; iteration < AUTO_FIT_PASSES; iteration++) {
		int64_t corrected = 0;
		const Array keys = mesh_states.keys();
		for (int64_t k = 0; k < keys.size(); k++) {
			const String mesh_key = keys[k];
			if (filtering && mesh_key != p_filter_mesh) {
				continue;
			}
			const Dictionary state = mesh_states[keys[k]];
			MeshInstance3D *mesh = mesh_of(state["node"]);
			const Array surfaces = state["surfaces"];
			Array mesh_offsets = auto_offsets[mesh_key];
			for (int64_t s = 0; s < surfaces.size(); s++) {
				if (filtering && s != p_filter_surface) {
					continue;
				}
				const Dictionary surface = surfaces[s];
				if (!(bool)surface["is_clothing"]) {
					continue;
				}
				const Dictionary allowed = OutfitFitComponents::vertex_set(surface, filtering ? p_filter_component : -1);
				const PackedVector3Array vertices = surface["vertices"];
				const Array arrays = surface["arrays"];
				const PackedVector3Array world = OutfitFitGeometry::skin_vertices_world(mesh, arrays);
				const PackedStringArray regions = OutfitFitGeometry::vertex_regions(mesh, arrays);
				const bool smooth = OutfitFitGeometry::is_leg_surface(regions);
				const Dictionary intersections = OutfitFitGeometry::find_intersections(world, arrays[Mesh::ARRAY_INDEX], body_triangles, body_grid, cell_size, normal_sign);
				const Dictionary clipping = intersections["cloth_vertices"];
				PackedVector3Array offsets = mesh_offsets[s];
				PackedVector3Array corrections;
				corrections.resize(vertices.size());
				corrections.fill(Vector3());
				Vector3 *correction = corrections.ptrw();
				const Dictionary mesh_sets = minimum_clearance.get(mesh_key, Dictionary());
				const Dictionary surface_vertices = mesh_sets.get(s, Dictionary());
				for (int64_t v = 0; v < vertices.size(); v++) {
					if (!allowed.is_empty() && !allowed.has(v)) {
						continue;
					}
					const Vector3 current = world[v];
					Dictionary projection = project.call(current, regions[v]);
					if (projection.is_empty()) {
						if (iteration == 0) {
							skipped++;
						}
						continue;
					}
					Vector3 normal = projection["normal"];
					double distance = (current - (Vector3)projection["position"]).dot(normal);
					const bool intersects = clipping.has(v);
					const bool enforce = surface_vertices.has(v);
					double error = contact_error(distance, p_clearance, intersects, enforce);
					if (error <= 0.0) {
						continue;
					}
					if (smooth) {
						projection = OutfitFitGeometry::outer_body_projection(current, body_triangles, body_grid, cell_size, search_radius, normal_sign, regions[v]);
						normal = projection["normal"];
						distance = (current - (Vector3)projection["position"]).dot(normal);
						error = contact_error(distance, p_clearance, intersects, enforce);
						if (error <= 0.0) {
							continue;
						}
					}
					const Vector3 moved = current + normal * (real_t)error;
					const Vector3 local = mesh->to_local(moved) - mesh->to_local(current);
					correction[v] = smooth ? local.limit_length((real_t)AUTO_MAX_STEP) : local;
					corrected++;
					if (iteration == 0) {
						adjusted++;
					}
				}
				if (smooth) {
					corrections = OutfitFitGeometry::smooth_offsets(vertices, arrays[Mesh::ARRAY_INDEX], corrections, AUTO_SMOOTH_PASSES, AUTO_SMOOTH_BLEND);
					if (!allowed.is_empty()) {
						Vector3 *write = corrections.ptrw();
						for (int64_t v = 0; v < corrections.size(); v++) {
							if (!allowed.has(v)) {
								write[v] = Vector3();
							}
						}
					}
				}
				Vector3 *out = offsets.ptrw();
				for (int64_t v = 0; v < offsets.size(); v++) {
					out[v] = (out[v] + corrections[v]).limit_length((real_t)maximum_offset);
				}
				mesh_offsets[s] = offsets;
			}
			auto_offsets[mesh_key] = mesh_offsets;
		}
		OutfitFitComponents::synchronize_auto_offset_constraints(mesh_states, auto_offsets, p_filter_mesh, p_filter_surface);
		if (corrected == 0) {
			break;
		}
		rebuild.call();
	}
	const int64_t remaining = resolve_body_intersections(p_context, p_clearance, p_filter_mesh, p_filter_surface, p_filter_component);
	// garment layers, inner to outer
	int64_t layer_pushes = 0;
	int64_t remaining_layers = 0;
	const int64_t layer_levels = authored.get("levels", 0);
	for (int pass = 0; pass < CLOTH_LAYER_MAX_PASSES; pass++) {
		int64_t pass_pushes = 0;
		for (int64_t level = 2; level <= layer_levels; level++) {
			const int64_t pushed = OutfitFitLayers::resolve_pass(mesh_states, auto_offsets, authored, layer_context, p_filter_mesh, p_filter_surface, p_filter_component, level);
			pass_pushes += pushed;
			if (pushed > 0) {
				OutfitFitComponents::synchronize_auto_offset_constraints(mesh_states, auto_offsets, p_filter_mesh, p_filter_surface);
				rebuild.call();
			}
		}
		remaining_layers = pass_pushes;
		if (pass_pushes == 0) {
			break;
		}
		layer_pushes += pass_pushes;
	}
	const String scope = p_filter_component >= 0 ? String(" on selected component") : (filtering ? String(" on selected surface") : String());
	String status = String("Contact-fit ") + String::num_int64(adjusted) + String(" cloth vertices") + scope + String(" at ") + String::num_int64(std::llround(p_clearance * 10000.0) / 10) + String(".") + String::num_int64(std::llround(p_clearance * 10000.0) % 10) + String(" mm");
	if (skipped > 0) {
		status += String(" (") + String::num_int64(skipped) + String(" skipped)");
	}
	if (remaining > 0) {
		status += String(" (") + String::num_int64(remaining) + String(" intersection vertices remain)");
	}
	if (layer_pushes > 0) {
		status += String(" (") + String::num_int64(layer_pushes) + String(" layer pushes") + String(remaining_layers > 0 ? ", limit reached" : "") + String(")");
	}
	if (layer_levels > 0) {
		status += String(" (") + String::num_int64(((Array)authored.get("pairs", Array())).size()) + String(" local layer relations across ") + String::num_int64(layer_levels) + String(" levels)");
	}
	status += String("; inspect, then save or reset");
	Dictionary result;
	result["adjusted"] = adjusted;
	result["status"] = status;
	return result;
}
