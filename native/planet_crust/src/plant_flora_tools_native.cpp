#include "plant_flora_tools_native.h"

#include <godot_cpp/core/class_db.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace godot;

namespace {

const int SMOOTH_STEPS = 3;       // points added between two outline corners (the realistic look)
const int SMOOTH_RINGS = 3;       // rings from the midrib to the rim: the blade bends between them
const double VEIN_SLOPE = 0.45;   // how far up the leaf a rim point is from where its vein leaves the midrib, per unit across

double sign_of(double p_value) {
	return p_value > 0.0 ? 1.0 : (p_value < 0.0 ? -1.0 : 0.0);
}

// The width factor of point p_index on a toothed edge: full on the points, p_edge in the notches.
double tooth(int p_index, double p_edge) {
	return p_edge >= 1.0 || p_index % 2 == 1 ? 1.0 : p_edge;
}

// How wide the leaf is at p_along (0 stalk .. 1 tip), as a share of its widest point.
double width_at(int p_shape, double p_along, int p_per_side) {
	switch (p_shape) {
		case PlantSpecies::LOBED: {
			const double lobe = 0.5 + 0.5 * std::cos(Math_PI * (double)(p_per_side + 1) * p_along);
			return std::sin(Math_PI * std::pow(p_along, 0.85)) * Math::lerp(0.5, 1.0, lobe);
		}
		case PlantSpecies::HEART:
			return std::sin(Math_PI * std::pow(p_along, 0.55)) * (1.0 + 0.2 * (1.0 - p_along));
		case PlantSpecies::DIAMOND:
			return p_along < 0.42 ? p_along / 0.42 : (1.0 - p_along) / 0.58;
		case PlantSpecies::LANCEOLATE:
			return std::pow(std::sin(Math_PI * std::pow(p_along, 0.85)), 0.8);
		default:
			return std::sin(Math_PI * std::pow(p_along, 0.78));
	}
}

Vector2 polar(const Vector2 &p_centre, const Vector2 &p_spot, double p_squeeze) {
	const double angle = Math::deg_to_rad((double)p_spot.x);
	return Vector2((real_t)((double)p_centre.x + std::sin(angle) * (double)p_spot.y * p_squeeze), (real_t)((double)p_centre.y + std::cos(angle) * (double)p_spot.y));
}

// A maple-like leaf: five lobes fanning out from one point.
PackedVector2Array palmate(double p_aspect) {
	const Vector2 centre(0.0, 0.5);
	const double squeeze = 1.0 / p_aspect;
	// [angle from straight up in degrees, distance from the centre]: notch, lobe, notch, lobe...
	const Vector2 right[5] = { Vector2(112.0, 0.26), Vector2(74.0, 0.4), Vector2(55.0, 0.3), Vector2(36.0, 0.47), Vector2(18.0, 0.3) };
	PackedVector2Array points;
	points.push_back(Vector2());
	for (const Vector2 &spot : right) {
		points.push_back(polar(centre, spot, squeeze));
	}
	points.push_back(Vector2(0, 1));
	for (int i = 4; i >= 0; i--) {
		points.push_back(polar(centre, Vector2(-right[i].x, right[i].y), squeeze));
	}
	return points;
}

// An oak / maple style leaf: an oval envelope with p_lobes rounded lobes a side, swept forward toward the tip.
PackedVector2Array lobed_dense(double p_aspect, int p_lobes) {
	const double half = 0.5 / p_aspect;
	const int samples = 7 * p_lobes + 6;
	PackedVector2Array right;
	const double cycles = (double)p_lobes + 0.5;
	for (int index = 1; index < samples; index++) {
		const double along = (double)index / (double)samples;
		const double envelope = std::sin(Math_PI * std::pow(along, 0.8)) * (1.0 + 0.15 * (1.0 - along));
		const double phase = 0.5 + 0.5 * std::cos(Math_TAU * cycles * (along - 0.12) / 0.88);
		const double depth = Math::lerp(0.42, 0.25, along);
		double hump = 1.0 - depth * (1.0 - Math::smoothstep(0.0, 1.0, phase));
		hump = Math::lerp(1.0, hump, Math::smoothstep(0.08, 0.3, along) * (1.0 - Math::smoothstep(0.88, 1.0, along)));
		const double forward = 0.06 * Math::smoothstep(0.0, 1.0, phase) * (1.0 - along);
		right.push_back(Vector2((real_t)(half * envelope * hump), (real_t)MIN(along + forward, 0.995)));
	}
	PackedVector2Array points;
	points.push_back(Vector2());
	points.append_array(right);
	points.push_back(Vector2(0, 1));
	for (int64_t i = right.size() - 1; i >= 0; i--) {
		points.push_back(Vector2(-right[i].x, right[i].y));
	}
	return points;
}

PackedVector2Array spline(const PackedVector2Array &p_points, double p_sharp) {
	PackedVector2Array out;
	const int64_t count = p_points.size();
	for (int64_t index = 0; index + 1 < count; index++) {
		const Vector2 p0 = p_points[MAX(index - 1, (int64_t)0)];
		const Vector2 p1 = p_points[index];
		const Vector2 p2 = p_points[index + 1];
		const Vector2 p3 = p_points[MIN(index + 2, count - 1)];
		for (int step = 0; step < SMOOTH_STEPS; step++) {
			const double t = (double)step / (double)SMOOTH_STEPS;
			const real_t s = (real_t)t;
			const Vector2 round_point = (real_t)0.5 *
					(((real_t)2.0 * p1) + (-p0 + p2) * s + ((real_t)2.0 * p0 - (real_t)5.0 * p1 + (real_t)4.0 * p2 - p3) * s * s + (-p0 + (real_t)3.0 * p1 - (real_t)3.0 * p2 + p3) * s * s * s);
			out.push_back(round_point.lerp(p1.lerp(p2, s), (real_t)p_sharp));
		}
	}
	out.push_back(p_points[count - 1]);
	return out;
}

struct Corner {
	Vector3 spot;
	Color color;
	Vector2 uv;
};

// A leaf as a grid: rings from the midrib out to the rim, so the blade can cup across and ripple between the veins. The grid lines follow the veins.
void add_leaf_smooth(MeshBuilder *p_builder, const PackedVector2Array &p_outline, const Vector3 &p_base, const Vector3 &p_axis, const Vector3 &p_normal, double p_length, double p_fold,
		double p_curl, const Color &p_base_color, const Color &p_tip_color, double p_asym, double p_skew, double p_width, const Vector2 &p_dice) {
	int turns = 0; // how often the width stops growing and starts shrinking along the right side: lobes and teeth many times
	bool rising = true;
	for (int64_t index = 2; index < p_outline.size(); index++) {
		if (p_outline[index].x <= 0.0 && p_outline[index].y >= 0.999) {
			break;
		}
		const double step = (double)p_outline[index].x - (double)p_outline[index - 1].x;
		if (std::abs(step) > 0.0005 && (step > 0.0) != rising) {
			rising = step > 0.0;
			turns++;
		}
	}
	const PackedVector2Array rim = PlantLeafShapes::smooth_outline(p_outline, turns > 2 ? 0.55 : 0.15);
	const Vector3 right = p_axis.cross(p_normal).normalized();
	double widest = 0.001;
	for (int64_t i = 0; i < rim.size(); i++) {
		widest = MAX(widest, std::abs((double)rim[i].x));
	}
	const int64_t count = rim.size();
	std::vector<std::vector<Corner>> grid;
	for (int ring = 0; ring <= SMOOTH_RINGS; ring++) {
		const double share = (double)ring / (double)SMOOTH_RINGS;
		std::vector<Corner> row;
		for (int64_t i = 0; i < count; i++) {
			const Vector2 point = rim[i];
			double spine_y = CLAMP((double)point.y - VEIN_SLOPE * std::abs((double)point.x) / widest * 0.5, 0.0, 1.0);
			if (point.x == 0.0) {
				spine_y = point.y;
			}
			const Vector2 here((real_t)((double)point.x * share), (real_t)Math::lerp(spine_y, (double)point.y, share));
			const double x = here.x, y = here.y;
			const double across = x * p_width * (1.0 + p_asym * sign_of(x)) + p_skew * y * y;
			// cupped: the midrib rides high, the blade falls away to the rim, rippled between the veins
			const double ripple = std::sin(y * 17.0 + sign_of(x) * 1.7) * 0.012 * share;
			// (the fold fades out toward the stalk: at the base a full cupping made a hard crease)
			const double lift = p_fold * (1.0 - share) * 0.4 * Math::smoothstep(0.0, 0.3, y) + ripple - 0.015 * share * share;
			const Vector3 spot = p_base + p_axis * (real_t)(y * p_length) + right * (real_t)(across * p_length) + p_normal * (real_t)((lift + p_curl * y * y) * p_length);
			Color color = p_base_color.lerp(p_tip_color, (float)y);
			if (ring == 0) {
				color = color.lightened(0.18f);
			} else if (share < 1.0) {
				color = color.lightened((float)(0.05 * (1.0 - share)));
			}
			row.push_back({ spot, color, Vector2((real_t)(0.5 + 0.5 * x / widest), here.y) });
		}
		grid.push_back(row);
	}
	for (int ring = 0; ring < SMOOTH_RINGS; ring++) {
		for (int64_t index = 0; index < count; index++) {
			const int64_t next = (index + 1) % count;
			const Corner &a = grid[ring][index], &b = grid[ring + 1][index], &c = grid[ring + 1][next], &d = grid[ring][next];
			p_builder->add_tri_uv(a.spot, b.spot, c.spot, a.color, b.color, c.color, a.uv, b.uv, c.uv, p_dice);
			if (ring > 0 || a.spot.distance_squared_to(d.spot) > (real_t)0.0000001) {
				p_builder->add_tri_uv(a.spot, c.spot, d.spot, a.color, c.color, d.color, a.uv, c.uv, d.uv, p_dice);
			}
		}
	}
}

Color still(const Color &p_color) {
	return Color(p_color.r, p_color.g, p_color.b, 0.0);
}

} // namespace

void PlantLeafShapes::_bind_methods() {
	const StringName cls = get_class_static();
	ClassDB::bind_static_method(cls, D_METHOD("outline", "species", "detailed"), &PlantLeafShapes::outline);
	ClassDB::bind_static_method(cls, D_METHOD("outline_for", "shape", "aspect", "lobes", "edge_kind", "detailed"), &PlantLeafShapes::outline_for);
	ClassDB::bind_static_method(cls, D_METHOD("add_leaf_card", "builder", "base", "axis", "normal", "length", "base_color", "tip_color", "dice", "look"), &PlantLeafShapes::add_leaf_card,
			DEFVAL(0.0));
	ClassDB::bind_static_method(cls, D_METHOD("add_leaf", "builder", "outline", "base", "axis", "normal", "length", "fold", "curl", "base_color", "tip_color", "asym", "skew", "width", "leaf_dice"),
			&PlantLeafShapes::add_leaf, DEFVAL(0.0), DEFVAL(0.0), DEFVAL(1.0), DEFVAL(Vector2()));
	ClassDB::bind_static_method(cls, D_METHOD("smooth_outline", "outline", "sharp"), &PlantLeafShapes::smooth_outline);
	ClassDB::bind_static_method(cls, D_METHOD("card_look", "shape", "aspect", "lobes", "edge"), &PlantLeafShapes::card_look);
}

PackedVector2Array PlantLeafShapes::outline(const Ref<PlantSpecies> &p_species, bool p_detailed) {
	ERR_FAIL_COND_V(p_species.is_null(), PackedVector2Array());
	return outline_for((int)(int64_t)p_species->get("leaf_shape"), p_species->get("leaf_aspect"), (int)(int64_t)p_species->get("leaf_lobes"), (int)(int64_t)p_species->get("leaf_edge"),
			p_detailed);
}

// [stalk end, right side..., tip, left side...]. More points = rounder; a lobed or palmate leaf has a point for every lobe tip and notch.
PackedVector2Array PlantLeafShapes::outline_for(int p_shape, double p_aspect, int p_lobes, int p_edge, bool p_detailed) {
	if (p_shape == PlantSpecies::PALMATE) {
		return palmate(p_aspect);
	}
	if (p_shape == PlantSpecies::LOBED && p_detailed) {
		return lobed_dense(p_aspect, MAX(p_lobes, 1));
	}
	const bool simple = p_shape == PlantSpecies::OVAL || p_shape == PlantSpecies::DIAMOND;
	int per_side = simple ? 2 : 3;
	if (p_detailed) {
		per_side += 1;
		if (p_shape != PlantSpecies::LOBED) {
			per_side = 11; // (sampled finely: the width curve itself is the leaf's shape)
		}
	}
	if (p_shape == PlantSpecies::LOBED) {
		per_side = 2 * MAX(p_lobes, 1) + 1; // a notch, a lobe, a notch, a lobe...
	}
	// a serrated or wavy edge (realistic look): more points, every other one pulled in
	double edge = 1.0;
	if (p_detailed && p_edge != PlantSpecies::SMOOTH && p_shape != PlantSpecies::LOBED) {
		per_side += per_side > 8 ? 6 : 2; // the teeth replace the extra roundness of the realistic look
		edge = p_edge == PlantSpecies::SERRATED ? 0.8 : 0.92;
	}
	const double half = 0.5 / p_aspect;
	PackedVector2Array points;
	points.push_back(Vector2());
	for (int index = 0; index < per_side; index++) {
		const double along = (double)(index + 1) / (double)(per_side + 1);
		points.push_back(Vector2((real_t)(half * width_at(p_shape, along, per_side) * tooth(index, edge)), (real_t)along));
	}
	points.push_back(Vector2(0, 1));
	for (int index = 0; index < per_side; index++) {
		const double along = (double)(per_side - index) / (double)(per_side + 1);
		const double notch = tooth(per_side - 1 - index, edge);
		points.push_back(Vector2((real_t)(-half * width_at(p_shape, along, per_side) * notch), (real_t)along));
	}
	return points;
}

// A cluster of leaves as one card (two triangles); the shader draws a dozen small veined leaves on it. UV2.y above 1.5 marks a card; UV2.x is its own dice.
void PlantLeafShapes::add_leaf_card(const Ref<MeshBuilder> &p_builder, const Vector3 &p_base, const Vector3 &p_axis, const Vector3 &p_normal, double p_length, const Color &p_base_color,
		const Color &p_tip_color, double p_dice, double p_look) {
	ERR_FAIL_COND(p_builder.is_null());
	const Vector3 right = p_axis.cross(p_normal).normalized();
	const double half = p_length * 0.5;
	const Vector3 a = p_base - right * (real_t)half * (real_t)0.8;
	const Vector3 b = p_base + right * (real_t)half * (real_t)0.8;
	const Vector3 c = p_base + p_axis * (real_t)p_length + right * (real_t)half;
	const Vector3 d = p_base + p_axis * (real_t)p_length - right * (real_t)half;
	const Vector2 mark((real_t)p_dice, (real_t)(2.0 + p_look));
	Ref<MeshBuilder> builder = p_builder;
	builder->add_tri_uv(a, b, c, p_base_color, p_base_color, p_tip_color, Vector2(0.1, 0.0), Vector2(0.9, 0.0), Vector2(1.0, 1.0), mark);
	builder->add_tri_uv(a, c, d, p_base_color, p_tip_color, p_tip_color, Vector2(0.1, 0.0), Vector2(1.0, 1.0), Vector2(0.0, 1.0), mark);
}

// One leaf: in the realistic look a bent grid, otherwise a fan of triangles round a centre point a little above it (folded along the midrib), the tip bent by p_curl.
void PlantLeafShapes::add_leaf(const Ref<MeshBuilder> &p_builder, const PackedVector2Array &p_outline, const Vector3 &p_base, const Vector3 &p_axis, const Vector3 &p_normal, double p_length,
		double p_fold, double p_curl, const Color &p_base_color, const Color &p_tip_color, double p_asym, double p_skew, double p_width, const Vector2 &p_dice) {
	ERR_FAIL_COND(p_builder.is_null());
	Ref<MeshBuilder> builder = p_builder;
	if (builder->get_detailed()) {
		add_leaf_smooth(builder.ptr(), p_outline, p_base, p_axis, p_normal, p_length, p_fold, p_curl, p_base_color, p_tip_color, p_asym, p_skew, p_width, p_dice);
		return;
	}
	const Vector3 right = p_axis.cross(p_normal).normalized();
	const int64_t count = p_outline.size();
	std::vector<Vector3> corners;
	std::vector<Color> colors;
	for (int64_t i = 0; i < count; i++) {
		// this leaf's own look: one side a little wider (p_asym) and the tip bent to a side (p_skew)
		const double x = p_outline[i].x, y = p_outline[i].y;
		const double across = x * p_width * (1.0 + p_asym * sign_of(x)) + p_skew * y * y;
		corners.push_back(p_base + p_axis * (real_t)(y * p_length) + right * (real_t)(across * p_length) + p_normal * (real_t)(p_curl * y * y * p_length));
		colors.push_back(p_base_color.lerp(p_tip_color, (float)y));
	}
	// veins, drawn with the vertex colours: the midrib light, and the points along the edge alternately light and dark
	for (int64_t i = 0; i < count; i++) {
		if (p_outline[i].x == 0.0) {
			colors[i] = colors[i].lightened(0.22f);
		} else if (i % 2 == 1) {
			colors[i] = colors[i].lightened(0.14f);
		} else {
			colors[i] = colors[i].darkened(0.16f);
		}
	}
	const Vector3 centre = p_base + p_axis * (real_t)(0.45 * p_length) + p_normal * (real_t)(p_fold * p_length);
	const Color centre_color = p_base_color.lerp(p_tip_color, 0.35f).lightened(0.2f);
	// where each corner is on the leaf, for the shader's veins
	double widest = 0.001;
	for (int64_t i = 0; i < count; i++) {
		widest = MAX(widest, std::abs((double)p_outline[i].x));
	}
	std::vector<Vector2> uvs;
	for (int64_t i = 0; i < count; i++) {
		uvs.push_back(Vector2((real_t)(0.5 + 0.5 * (double)p_outline[i].x / widest), p_outline[i].y));
	}
	const Vector2 centre_uv(0.5, 0.45);
	for (int64_t i = 0; i < count; i++) {
		const int64_t next = (i + 1) % count;
		builder->add_tri_uv(centre, corners[i], corners[next], centre_color, colors[i], colors[next], centre_uv, uvs[i], uvs[next], p_dice);
	}
}

// The outline as a smooth curve: each side is run through a Catmull-Rom spline, p_sharp 0 fully round .. 1 the straight corners. Stalk and tip stay corners.
PackedVector2Array PlantLeafShapes::smooth_outline(const PackedVector2Array &p_outline, double p_sharp) {
	int64_t tip = 0;
	for (int64_t i = 0; i < p_outline.size(); i++) {
		if (p_outline[i].x == 0.0 && p_outline[i].y >= 0.999) {
			tip = i;
		}
	}
	if (tip < 2) {
		return p_outline;
	}
	PackedVector2Array right, left;
	for (int64_t i = 0; i <= tip; i++) {
		right.push_back(p_outline[i]);
	}
	left.push_back(p_outline[tip]);
	for (int64_t i = tip + 1; i < p_outline.size(); i++) {
		left.push_back(p_outline[i]);
	}
	left.push_back(p_outline[0]);
	PackedVector2Array result = spline(right, p_sharp);
	const PackedVector2Array back = spline(left, p_sharp);
	for (int64_t i = 1; i + 1 < back.size(); i++) {
		result.push_back(back[i]);
	}
	return result;
}

// The species' leaf as one number for the card shader: aspect, edge, shape and lobes packed in a mixed radix, over 2048; 0 means the generic leaf.
double PlantLeafShapes::card_look(int p_shape, double p_aspect, int p_lobes, int p_edge) {
	const int64_t aspect_step = CLAMP((int64_t)Math::round((p_aspect - 1.0) / 0.2), (int64_t)0, (int64_t)15);
	const int64_t index = aspect_step + 16 * p_edge + 48 * p_shape + 288 * CLAMP(p_lobes, 0, 4);
	return (double)MAX(index, (int64_t)1) / 2048.0;
}

void PlantGroundBuilders::_bind_methods() {
	const StringName cls = get_class_static();
	ClassDB::bind_static_method(cls, D_METHOD("mushroom_layout", "s", "rng"), &PlantGroundBuilders::mushroom_layout);
	ClassDB::bind_static_method(cls, D_METHOD("mushroom", "builder", "s", "rng"), &PlantGroundBuilders::mushroom);
}

// A clump grows round the first mushroom, each next one beside an earlier one at least as far as the two caps are wide, so no caps cut into each other (a clump
// with no free spot for a mushroom just has one less). Each entry: at, height, radius (the cap's).
TypedArray<Dictionary> PlantGroundBuilders::mushroom_layout(const Ref<PlantSpecies> &p_species, const Ref<RandomNumberGenerator> &p_rng) {
	TypedArray<Dictionary> spots;
	ERR_FAIL_COND_V(p_species.is_null() || p_rng.is_null(), spots);
	Ref<RandomNumberGenerator> rng = p_rng;
	const int64_t count = p_species->get("count");
	const double base_height = p_species->get("height");
	const double crown = p_species->get("crown");
	for (int64_t index = 0; index < count; index++) {
		const double height = base_height * rng->randf_range(0.7, 1.2);
		const double radius = height * crown;
		Vector3 at;
		if (index > 0) {
			bool found = false;
			for (int attempt = 0; attempt < 24; attempt++) {
				const Dictionary beside = spots[rng->randi() % spots.size()];
				const double angle = rng->randf() * Math_TAU;
				const double apart_step = rng->randf_range(0.04, 0.1);
				const double distance = radius + (double)beside["radius"] + apart_step;
				at = (Vector3)beside["at"] + Vector3((real_t)std::cos(angle), 0.0, (real_t)std::sin(angle)) * (real_t)distance;
				found = true;
				for (int64_t o = 0; o < spots.size(); o++) {
					const Dictionary other = spots[o];
					const Vector3 other_at = other["at"];
					const double apart = Vector2(at.x - other_at.x, at.z - other_at.z).length();
					if (apart < radius + (double)other["radius"] + 0.03) {
						found = false;
						break;
					}
				}
				if (found) {
					break;
				}
			}
			if (!found) {
				continue;
			}
		}
		Dictionary spot;
		spot["at"] = at;
		spot["height"] = height;
		spot["radius"] = radius;
		spots.append(spot);
	}
	return spots;
}

void PlantGroundBuilders::mushroom(const Ref<MeshBuilder> &p_builder, const Ref<PlantSpecies> &p_species, const Ref<RandomNumberGenerator> &p_rng) {
	ERR_FAIL_COND(p_builder.is_null() || p_species.is_null() || p_rng.is_null());
	Ref<MeshBuilder> builder = p_builder;
	const double droop = p_species->get("droop");
	const double crown = p_species->get("crown");
	const Color accent = p_species->get("accent");
	const TypedArray<Dictionary> spots = mushroom_layout(p_species, p_rng);
	for (int64_t i = 0; i < spots.size(); i++) {
		const Dictionary spot = spots[i];
		const Vector3 at = spot["at"];
		const double height = spot["height"];
		builder->add_frustum(at, height, 0.035, 0.03, 5, still(Color(0.9, 0.88, 0.8)), still(Color(0.92, 0.9, 0.84)));
		builder->add_frustum(at + Vector3(0.0, (real_t)height, 0.0), height * Math::lerp(0.3, 0.9, droop), height * crown, 0.02, 7, still(accent.darkened(0.15f)), still(accent), p_rng, 0.05);
	}
}
