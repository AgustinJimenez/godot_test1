#include "cloth_setup_native.h"

#include "human_rig_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

using namespace godot;

namespace {
const char *const GARMENTS_DIR = "res://assets/models/humans/garments/";
const char *const OUTFITS_DIR = "res://assets/models/humans/outfits/";

// How far in a garment is drawn where a higher layer covers it (the layers are built 12 mm apart: in a quick turn the shirt still came
// through the mail and the jerkin at a few points; drawn 1 cm in it cannot show). Covers nothing at the higher garment's edges (its hem mask).
const double COVERED_INSET = 0.01;
const double COVERED_REACH = 0.05;
const int COVERED_TEX_WIDTH = 1024;
const double BUMP_THIN_PIECE = 0.02; // the bump heatmap leaves out a separate piece thinner than this in some direction (a sole slab, a lace)
// How far a character wearing these garments stands above the ground (garments/footwear.py SOLE_DROP)
const double FOOTWEAR_SOLE_DROP = 0.004;

Variant read_json(const String &p_path) {
	const String text = FileAccess::get_file_as_string(p_path);
	if (text.is_empty()) {
		UtilityFunctions::push_error(String("ClothSetup: cannot read ") + p_path);
		return Variant();
	}
	return JSON::parse_string(text);
}

bool is_footwear(const Dictionary &p_garment) {
	const Variant top = p_garment.get("top", Dictionary());
	return top.get_type() == Variant::DICTIONARY && String(Dictionary(top).get("at", "")) == "ankle";
}

struct CellKey {
	int x, y, z;
	bool operator==(const CellKey &o) const { return x == o.x && y == o.y && z == o.z; }
};
struct CellHash {
	size_t operator()(const CellKey &k) const {
		return (size_t)(k.x * 73856093) ^ (size_t)(k.y * 19349663) ^ (size_t)(k.z * 83492791);
	}
};
CellKey cell_of(const Vector3 &p_point, double p_size) {
	return CellKey{ (int)std::floor(p_point.x / p_size), (int)std::floor(p_point.y / p_size), (int)std::floor(p_point.z / p_size) };
}
} // namespace

void ClothSetup::_bind_methods() {
	ClassDB::bind_static_method("ClothSetup", D_METHOD("garments_dir"), &ClothSetup::garments_dir);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("outfits_dir"), &ClothSetup::outfits_dir);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("covered_tex_width"), &ClothSetup::covered_tex_width);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("materials"), &ClothSetup::materials);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("load_recipe", "garment_name"), &ClothSetup::load_recipe);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("load_outfit", "outfit_name"), &ClothSetup::load_outfit);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("is_simulated", "garment"), &ClothSetup::is_simulated);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("shader_path", "garment"), &ClothSetup::shader_path);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("apply_covered", "garments", "meshes", "materials"), &ClothSetup::apply_covered);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("bump_texture", "mesh", "passes"), &ClothSetup::bump_texture, DEFVAL(60));
	ClassDB::bind_static_method("ClothSetup", D_METHOD("footwear_lift", "garments"), &ClothSetup::footwear_lift);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("outfit_names"), &ClothSetup::outfit_names);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("configure", "solver", "garment"), &ClothSetup::configure);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("limb_bend", "root", "middle", "end"), &ClothSetup::limb_bend);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("connect_peers", "solvers"), &ClothSetup::connect_peers);
	ClassDB::bind_static_method("ClothSetup", D_METHOD("sleeve_solver", "solvers"), &ClothSetup::sleeve_solver);
}

String ClothSetup::garments_dir() { return GARMENTS_DIR; }
String ClothSetup::outfits_dir() { return OUTFITS_DIR; }
int ClothSetup::covered_tex_width() { return COVERED_TEX_WIDTH; }

Variant ClothSetup::materials() {
	return read_json(String(GARMENTS_DIR) + "materials.json");
}

Dictionary ClothSetup::load_recipe(const String &p_garment_name) {
	const Variant recipe = read_json(String(GARMENTS_DIR) + p_garment_name + ".json");
	return recipe.get_type() == Variant::DICTIONARY ? Dictionary(recipe) : Dictionary();
}

// An outfit: {"name", "garments": [recipe dictionaries, inside out], "colours": {garment: {gender: [r, g, b]}}}.
Dictionary ClothSetup::load_outfit(const String &p_outfit_name) {
	const Variant parsed = read_json(String(OUTFITS_DIR) + p_outfit_name + ".json");
	if (parsed.get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	const Dictionary data = parsed;
	std::vector<Dictionary> garments;
	int order = 0;
	const Array names = data.get("garments", Array());
	for (int i = 0; i < names.size(); i++) {
		Dictionary recipe = load_recipe(String(names[i]));
		recipe["_order"] = order;
		order++;
		garments.push_back(recipe);
	}
	std::stable_sort(garments.begin(), garments.end(), [](const Dictionary &a, const Dictionary &b) {
		const int la = a["layer"];
		const int lb = b["layer"];
		return la < lb || (la == lb && (int)a["_order"] < (int)b["_order"]);
	});
	Array sorted;
	for (const Dictionary &garment : garments) {
		sorted.push_back(garment);
	}
	Dictionary out;
	out["name"] = data.get("name", p_outfit_name);
	out["garments"] = sorted;
	out["colours"] = data.get("colours", Dictionary());
	return out;
}

// Whether a garment is simulated as cloth (its material: shoes and armour plates follow the skeleton instead).
bool ClothSetup::is_simulated(const Dictionary &p_garment) {
	const Variant all = materials();
	if (all.get_type() != Variant::DICTIONARY) {
		return true;
	}
	const Variant material = Dictionary(all).get(String(p_garment.get("material", "linen")), Dictionary());
	return material.get_type() == Variant::DICTIONARY ? (bool)Dictionary(material).get("simulated", true) : true;
}

// The shader a garment draws with (its material's "shader", else the woven clothes).
String ClothSetup::shader_path(const Dictionary &p_garment) {
	const Variant all = materials();
	if (all.get_type() == Variant::DICTIONARY) {
		const Variant material = Dictionary(all).get(String(p_garment.get("material", "linen")), Dictionary());
		if (material.get_type() == Variant::DICTIONARY) {
			return String(Dictionary(material).get("shader", "res://shaders/human_clothes.gdshader"));
		}
	}
	return "res://shaders/human_clothes.gdshader";
}

// For every garment under a higher layer: which of its vertices that layer covers (1 under the middle of it, down to 0 toward its edges,
// 0 where nothing covers it), as a texture by vertex index, and the inset, onto its material (`covered_tex`, `covered_inset`). Footwear
// neither covers nor is covered. meshes[i] and materials[i] belong to garments[i] (rest shape, all in the same space).
void ClothSetup::apply_covered(const Array &p_garments, const Array &p_meshes, const Array &p_materials) {
	struct Point {
		Vector3 position;
		double weight;
	};
	for (int i = 0; i < p_garments.size(); i++) {
		Ref<ShaderMaterial> material = p_materials[i];
		if (material.is_null()) {
			continue;
		}
		material->set_shader_parameter("covered_inset", 0.0);
		const Dictionary garment = p_garments[i];
		if (is_footwear(garment)) {
			continue;
		}
		const int layer = garment.get("layer", 1);
		std::unordered_map<CellKey, std::vector<Point>, CellHash> grid; // cell -> the higher layers' vertices
		for (int k = 0; k < p_garments.size(); k++) {
			const Dictionary other = p_garments[k];
			if ((int)other.get("layer", 1) <= layer || is_footwear(other)) {
				continue;
			}
			MeshInstance3D *instance = Object::cast_to<MeshInstance3D>((Object *)p_meshes[k]);
			const Array arrays = instance->get_mesh()->surface_get_arrays(0);
			const PackedVector3Array points = arrays[Mesh::ARRAY_VERTEX];
			PackedColorArray colours;
			if (Variant(arrays[Mesh::ARRAY_COLOR]).get_type() == Variant::PACKED_COLOR_ARRAY) {
				colours = arrays[Mesh::ARRAY_COLOR];
			}
			for (int v = 0; v < points.size(); v++) {
				const double weight = 1.0 - (v < colours.size() ? (double)colours[v].g : 0.0); // (G: 1 at the edge)
				grid[cell_of(points[v], COVERED_REACH)].push_back(Point{ points[v], weight });
			}
		}
		if (grid.empty()) {
			continue;
		}
		MeshInstance3D *own_instance = Object::cast_to<MeshInstance3D>((Object *)p_meshes[i]);
		const Array own_arrays = own_instance->get_mesh()->surface_get_arrays(0);
		const PackedVector3Array own = own_arrays[Mesh::ARRAY_VERTEX];
		const int rows = (int)std::ceil((double)own.size() / COVERED_TEX_WIDTH);
		PackedByteArray bytes;
		bytes.resize(COVERED_TEX_WIDTH * std::max(rows, 1));
		bytes.fill(0);
		int covered = 0;
		int found = 0;
		for (int v = 0; v < own.size(); v++) {
			const Vector3 p = own[v];
			const CellKey base = cell_of(p, COVERED_REACH);
			double best = COVERED_REACH * COVERED_REACH * 1.01;
			double weight = 0.0;
			for (int dx = -1; dx <= 1; dx++) {
				for (int dy = -1; dy <= 1; dy++) {
					for (int dz = -1; dz <= 1; dz++) {
						const auto found_cell = grid.find(CellKey{ base.x + dx, base.y + dy, base.z + dz });
						if (found_cell == grid.end()) {
							continue;
						}
						for (const Point &b : found_cell->second) {
							const double d = (double)p.distance_squared_to(b.position);
							if (d < COVERED_REACH * COVERED_REACH) {
								best = std::fmin(best, d);
								// (the most covered point in reach, full to half the reach: the nearest was often the higher garment's rolled lip, turned in toward this one, and at its edge)
								weight = std::fmax(weight, b.weight * CLAMP(2.0 - 2.0 * std::sqrt(d) / COVERED_REACH, 0.0, 1.0));
							}
						}
					}
				}
			}
			bytes[v] = (uint8_t)(int)(CLAMP(weight, 0.0, 1.0) * 255.0);
			found += best < COVERED_REACH * COVERED_REACH ? 1 : 0;
			covered += weight > 0.5 ? 1 : 0;
		}
		Ref<Image> image = Image::create_from_data(COVERED_TEX_WIDTH, std::max(rows, 1), false, Image::FORMAT_R8, bytes);
		material->set_shader_parameter("covered_tex", ImageTexture::create_from_image(image));
		material->set_shader_parameter("covered_tex_width", COVERED_TEX_WIDTH);
		material->set_shader_parameter("covered_inset", COVERED_INSET);
		UtilityFunctions::print(vformat("CLOTH_COVERED %s: %d of %d vertices under a higher layer (%d near one)", String(garment["name"]), covered, (int)own.size(), found));
	}
}

// Debug (the body lab's bump heatmap): each vertex's signed distance (m) along its normal from a heavily smoothed copy of the mesh (Taubin
// smoothing: no shrinking, so only local bumps and dents remain), as a float texture by vertex index (`bump_debug_tex`). The glTF's vertices
// split at UV seams are welded for the smoothing by position.
Ref<ImageTexture> ClothSetup::bump_texture(const Ref<Mesh> &p_mesh, int p_passes) {
	const Array arrays = p_mesh->surface_get_arrays(0);
	const PackedVector3Array points = arrays[Mesh::ARRAY_VERTEX];
	const PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
	const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
	struct IntKey {
		int x, y, z;
		bool operator==(const IntKey &o) const { return x == o.x && y == o.y && z == o.z; }
	};
	struct IntHash {
		size_t operator()(const IntKey &k) const { return (size_t)(k.x * 73856093) ^ (size_t)(k.y * 19349663) ^ (size_t)(k.z * 83492791); }
	};
	std::unordered_map<IntKey, int, IntHash> weld;
	std::vector<int> welded(points.size());
	std::vector<Vector3> spots;
	std::vector<Vector3> spot_normals;
	for (int v = 0; v < points.size(); v++) {
		const Vector3 scaled = points[v] * 100000.0f;
		const IntKey key{ (int)std::round(scaled.x), (int)std::round(scaled.y), (int)std::round(scaled.z) };
		auto it = weld.find(key);
		if (it == weld.end()) {
			it = weld.emplace(key, (int)spots.size()).first;
			spots.push_back(points[v]);
			spot_normals.push_back(Vector3());
		}
		welded[v] = it->second;
		if (v < normals.size()) {
			spot_normals[welded[v]] += normals[v];
		}
	}
	std::vector<std::vector<int>> ring(spots.size());
	{
		std::vector<std::unordered_map<int, bool>> near_sets(spots.size());
		for (int t = 0; t + 2 < indices.size(); t += 3) {
			const int corners[3] = { welded[indices[t]], welded[indices[t + 1]], welded[indices[t + 2]] };
			for (int a : corners) {
				for (int b : corners) {
					if (a != b) {
						near_sets[a][b] = true;
					}
				}
			}
		}
		for (size_t i = 0; i < spots.size(); i++) {
			for (const auto &entry : near_sets[i]) {
				ring[i].push_back(entry.first);
			}
			std::sort(ring[i].begin(), ring[i].end());
		}
	}
	std::vector<Vector3> smooth = spots;
	for (int step = 0; step < p_passes; step++) {
		const real_t weight = step % 2 == 0 ? 0.5f : -0.53f;
		std::vector<Vector3> next = smooth;
		for (size_t i = 0; i < smooth.size(); i++) {
			const std::vector<int> &r = ring[i];
			if (r.empty()) {
				continue;
			}
			Vector3 sum;
			for (int o : r) {
				sum += smooth[o];
			}
			next[i] = smooth[i].lerp(sum / (real_t)r.size(), weight);
		}
		smooth = std::move(next);
	}
	// a piece thin in some direction (a shoe's sole slab, a lace) is not judged: the smoothing collapses a thin, sharp-edged piece and the whole of it read as one big bump
	std::vector<int> piece(spots.size(), -1);
	std::vector<bool> thin;
	int pieces = 0;
	for (size_t start = 0; start < spots.size(); start++) {
		if (piece[start] >= 0) {
			continue;
		}
		std::vector<int> stack = { (int)start };
		piece[start] = pieces;
		AABB box(spots[start], Vector3());
		while (!stack.empty()) {
			const int at = stack.back();
			stack.pop_back();
			box.expand_to(spots[at]);
			for (int o : ring[at]) {
				if (piece[o] < 0) {
					piece[o] = pieces;
					stack.push_back(o);
				}
			}
		}
		thin.push_back(std::fmin((double)box.size.x, std::fmin((double)box.size.y, (double)box.size.z)) < BUMP_THIN_PIECE);
		pieces++;
	}
	const int rows = (int)std::ceil((double)points.size() / COVERED_TEX_WIDTH);
	Ref<Image> image = Image::create_empty(COVERED_TEX_WIDTH, std::max(rows, 1), false, Image::FORMAT_RF);
	for (int v = 0; v < points.size(); v++) {
		const int i = welded[v];
		const double off = thin[piece[i]] ? 0.0 : (double)(spots[i] - smooth[i]).dot(spot_normals[i].normalized());
		image->set_pixel(v % COVERED_TEX_WIDTH, v / COVERED_TEX_WIDTH, Color((float)off, 0.0f, 0.0f));
	}
	return ImageTexture::create_from_image(image);
}

// How far a character wearing these garments stands above the ground: a shoe's floor and sole are under the foot (garments/footwear.py: the
// upper's sole SOLE_DROP under the foot, the outsole under that), and the wearer stands on the outsole.
double ClothSetup::footwear_lift(const Array &p_garments) {
	double lift = 0.0;
	for (int i = 0; i < p_garments.size(); i++) {
		const Dictionary garment = p_garments[i];
		const Variant shoe_variant = garment.get("shoe", Dictionary());
		if (shoe_variant.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary shoe = shoe_variant;
		if (!shoe.is_empty()) {
			lift = std::fmax(lift, FOOTWEAR_SOLE_DROP + (double)shoe.get("outsole", 0.005) + (double)shoe.get("heel", 0.0));
		}
	}
	return lift;
}

// The outfits there are (file names without .json).
PackedStringArray ClothSetup::outfit_names() {
	PackedStringArray names;
	const PackedStringArray files = DirAccess::get_files_at(OUTFITS_DIR);
	for (const String &file : files) {
		if (file.ends_with(".json")) {
			names.push_back(file.get_basename());
		}
	}
	names.sort();
	return names;
}

// The solver's settings for `garment` (a recipe dictionary). The paths (target, skeleton, body) and the peers are set by the caller.
void ClothSetup::configure(Object *p_solver, const Dictionary &p_garment) {
	Dictionary material;
	const Variant all = materials();
	if (all.get_type() == Variant::DICTIONARY) {
		const Variant m = Dictionary(all).get(String(p_garment.get("material", "linen")), Dictionary());
		if (m.get_type() == Variant::DICTIONARY) {
			material = m;
		}
	}
	const Array covers = p_garment.get("covers", Array());
	p_solver->set_meta("garment", p_garment);
	p_solver->set("cloth_weight_channel", 2); // (the builder's vertex colour blue: 0 held, 1 free)
	p_solver->set("flip_normals", true); // (without it the solver's normals for our garments point into the body: a dark garment with bright specks)
	p_solver->set("solver_iterations", 4); // (8 x 4 looked the same and cost 4.5 ms a frame instead of 1.7)
	p_solver->set("substeps", 2);
	p_solver->set("stiffness", (double)material.get("stiffness", 0.9));
	p_solver->set("bend_stiffness", (double)material.get("bend_stiffness", 0.6));
	p_solver->set("damping", 0.985);
	p_solver->set("max_travel_distance", 0.04);
	p_solver->set("cloth_skin_offset", 0.0);
	p_solver->set("collider_friction", 0.5);
	p_solver->set("peer_collider_voxel_resolution", 8);
	// layered contact with the other garments: kept outside the lower layers and inside the higher ones (a quick turn carried the shirt through
	// the mail, and the unsigned push held it outside)
	p_solver->set("peer_layer", (int)p_garment.get("layer", 1));
	// capsules: small on the torso (a capsule is round, a torso oval: full ones pushed the cloth out like a cape), the lopsided pelvis and
	// upper-spine capsules shrunk to nothing (pelvis to the RIGHT thigh pushed trousers out at one hip; spine to the LEFT collarbone lifted the
	// neck band), full ones on the shins (the shins poked through small ones)
	p_solver->set("body_collider_voxel_resolution", 0);
	p_solver->set("auto_collider_lod", 1);
	p_solver->set("auto_collider_radius_percentile", 0.5);
	p_solver->set("auto_collider_radius_scale", 0.8);
	Dictionary overrides;
	overrides["mixamorig_Hips"] = Vector2(0.0f, 0.1f);
	overrides["mixamorig_Spine2"] = Vector2(0.0f, 0.1f);
	if (covers.has("shin")) {
		overrides["mixamorig_LeftLeg"] = Vector2(0.85f, 1.0f);
		overrides["mixamorig_RightLeg"] = Vector2(0.85f, 1.0f);
	}
	p_solver->set("auto_collider_bone_overrides", overrides);
	// drawn 4 mm out along the normal (hides the skin where free cloth sinks onto capsules inside the body)
	p_solver->set("cloth_render_offset", 0.004);
	p_solver->set("body_collider_thickness", 0.006);
	// the cloth's own contact settings (so every scene that shows it behaves the same): the capsules move across the substeps instead of jumping a frame at once, and
	// the cloth's EDGES collide with them (an edge cannot run through an arm between two particles). "--cloth-edges=off" for a comparison.
	const bool edges = !OS::get_singleton()->get_cmdline_user_args().has("--cloth-edges=off");
	p_solver->set("interpolate_colliders", edges);
	p_solver->set("edge_collision", edges);
	if (covers.has("forearm")) {
		// a sleeve hangs loose over the arm: the exact arm surface, weighted like the body, packed in native code (plan 3: near characters only)
		p_solver->set("body_collider_voxel_resolution", 1);
		p_solver->set("body_collider_preparer", callable_mp_static(&HumanRig::prepare_cloth_arms));
		p_solver->set("body_collider_packer", callable_mp_static(&HumanRig::skin_cloth_arms));
		p_solver->set("cloth_render_offset", 0.001);
		p_solver->set("body_collider_thickness", 0.004);
	}
}

// A limb's direction through its middle joint and how bent it is (0 straight .. 1 at 135 degrees), from the three joints (the bend wrinkles).
Array ClothSetup::limb_bend(const Vector3 &p_root, const Vector3 &p_middle, const Vector3 &p_end) {
	const Vector3 upper = (p_middle - p_root).normalized();
	const Vector3 lower = (p_end - p_middle).normalized();
	const Vector3 axis = (upper + lower).normalized();
	Array out;
	out.push_back(axis);
	out.push_back(CLAMP((double)upper.angle_to(lower) / (Math_PI * 0.75), 0.0, 1.0));
	return out;
}

// Every solver collides with every other (all garments of an outfit are each other's peers). The solvers must share a parent.
void ClothSetup::connect_peers(const Array &p_solvers) {
	// three layers (mail over a shirt over trousers): the middle one's proxy at 8 cells across sat up to ~7 mm inside it on the back's curve and
	// the shirt showed through the mail in a quick turn; at 16 it holds. Two layers keep 8 (cheaper, and what the waist checks were tuned on).
	int top_layer = 0;
	for (int i = 0; i < p_solvers.size(); i++) {
		top_layer = std::max(top_layer, (int)Object::cast_to<Object>((Object *)p_solvers[i])->get("peer_layer"));
	}
	const PackedStringArray user_args = OS::get_singleton()->get_cmdline_user_args();
	for (int i = 0; i < p_solvers.size(); i++) {
		Object *solver = p_solvers[i];
		if (top_layer >= 2 && user_args.has("--cloth-layered=off")) {
			solver->set("peer_layer", -1); // (debug: the unsigned contact for every outfit)
		}
		if (top_layer >= 2) {
			solver->set("peer_collider_voxel_resolution", std::max((int)solver->get("peer_collider_voxel_resolution"), 16));
		} else {
			solver->set("peer_layer", -1); // (two layers: the unsigned contact the waist checks were tuned on; one-sided, the shirt sank 13 mm into the trousers at the hip on the most muscular body)
		}
	}
	for (int i = 0; i < p_solvers.size(); i++) {
		Object *solver = p_solvers[i];
		Array peers; // (an Array[NodePath]: the property is typed)
		for (int k = 0; k < p_solvers.size(); k++) {
			if (k != i) {
				Node *other = Object::cast_to<Node>((Object *)p_solvers[k]);
				peers.push_back(NodePath(String("../") + String(other->get_name())));
			}
		}
		Array typed;
		typed.set_typed(Variant::NODE_PATH, StringName(), Variant());
		typed.assign(peers);
		solver->set("peer_cloth_solvers", typed);
	}
}

// The solver of the garment covering the forearms (the sleeves), or null.
Object *ClothSetup::sleeve_solver(const Array &p_solvers) {
	for (int i = 0; i < p_solvers.size(); i++) {
		Object *solver = p_solvers[i];
		if (solver->has_meta("garment")) {
			const Dictionary garment = solver->get_meta("garment");
			const Array covers = garment.get("covers", Array());
			if (covers.has("forearm")) {
				return solver;
			}
		}
	}
	return nullptr;
}
