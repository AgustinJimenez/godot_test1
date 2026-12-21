#include "item_collider_native.h"

#include "item_surface_native.h"

#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/concave_polygon_shape3d.hpp>
#include <godot_cpp/classes/convex_polygon_shape3d.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_point_query_parameters3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/sphere_shape3d.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <map>

using namespace godot;

namespace {

Ref<SphereShape3D> &probe() {
	static Ref<SphereShape3D> *p = new Ref<SphereShape3D>();
	return *p;
}
std::map<StringName, Ref<ConvexPolygonShape3D>> &hulls() { // key -> the hull of the same triangles
	static auto *m = new std::map<StringName, Ref<ConvexPolygonShape3D>>();
	return *m;
}
std::map<StringName, Ref<ConcavePolygonShape3D>> &shapes() { // key -> the concave shape of a model, in the model's frame (rotation and position taken out, scale kept)
	static auto *m = new std::map<StringName, Ref<ConcavePolygonShape3D>>();
	return *m;
}
std::map<String, Ref<ItemSurfaceNative>> &native_surfaces() { // key -> the ItemSurfaceNative of the same triangles
	static auto *m = new std::map<String, Ref<ItemSurfaceNative>>();
	return *m;
}

} // namespace

void ItemCollider::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_layer_bit"), &ItemCollider::get_layer_bit);
	ClassDB::bind_method(D_METHOD("set_layer_bit", "value"), &ItemCollider::set_layer_bit);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "layer_bit", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_layer_bit", "get_layer_bit");
	ClassDB::bind_method(D_METHOD("get_hull_layer_bit"), &ItemCollider::get_hull_layer_bit);
	ClassDB::bind_method(D_METHOD("set_hull_layer_bit", "value"), &ItemCollider::set_hull_layer_bit);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "hull_layer_bit", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_hull_layer_bit", "get_hull_layer_bit");
	ClassDB::bind_method(D_METHOD("get_hull_body"), &ItemCollider::get_hull_body);
	ClassDB::bind_method(D_METHOD("set_hull_body", "value"), &ItemCollider::set_hull_body);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "hull_body", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_hull_body", "get_hull_body");
	ClassDB::bind_method(D_METHOD("get_native"), &ItemCollider::get_native);
	ClassDB::bind_method(D_METHOD("set_native", "value"), &ItemCollider::set_native);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "native", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_native", "get_native");
	ClassDB::bind_static_method("ItemCollider", D_METHOD("build", "model", "key", "with_hull", "in_world"), &ItemCollider::build, DEFVAL(false), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("is_inside", "world_point"), &ItemCollider::is_inside);
	ClassDB::bind_method(D_METHOD("is_inside_mesh", "world_point"), &ItemCollider::is_inside_mesh);
	ClassDB::bind_method(D_METHOD("signed_distance", "world_point"), &ItemCollider::signed_distance);
	ClassDB::bind_method(D_METHOD("place", "model_transform"), &ItemCollider::place);
	ClassDB::bind_method(D_METHOD("distance", "world_point"), &ItemCollider::distance);
	ClassDB::bind_integer_constant("ItemCollider", "", "LAYER_BIT", LAYER_BIT_VALUE);
	ClassDB::bind_integer_constant("ItemCollider", "", "WORLD_LAYER_BIT", WORLD_LAYER_BIT_VALUE);
	ClassDB::bind_integer_constant("ItemCollider", "", "HULL_LAYER_BIT", HULL_LAYER_BIT_VALUE);
	ClassDB::bind_integer_constant("ItemCollider", "", "WORLD_HULL_LAYER_BIT", WORLD_HULL_LAYER_BIT_VALUE);
	ClassDB::bind_integer_constant("ItemCollider", "", "RAY_CROSSINGS", RAY_CROSSINGS_VALUE);
}

ItemCollider::ItemCollider() {
	set_collision_layer(LAYER_BIT_VALUE);
	set_collision_mask(0);
	if (probe().is_null()) {
		probe().instantiate();
		probe()->set_radius((real_t)MARGIN_VALUE);
	}
	_params.instantiate();
	_params->set_shape(probe());
	_params->set_collision_mask(LAYER_BIT_VALUE);
	_params->set_margin(0.0);
}

ItemCollider *ItemCollider::build(Node3D *p_model, const StringName &p_key, bool p_with_hull, bool p_in_world) {
	if (shapes().find(p_key) == shapes().end()) {
		PackedVector3Array faces;
		const Transform3D model_global = p_model->get_global_transform();
		const Transform3D to_model = Transform3D(model_global.basis.orthonormalized(), model_global.origin).affine_inverse();
		TypedArray<Node> nodes = p_model->find_children("*", "MeshInstance3D", true, false);
		nodes.push_front(p_model);
		for (int i = 0; i < nodes.size(); i++) {
			MeshInstance3D *mesh_node = Object::cast_to<MeshInstance3D>((Object *)nodes[i]);
			if (mesh_node == nullptr || mesh_node->get_mesh().is_null()) {
				continue;
			}
			const Transform3D relative = to_model * mesh_node->get_global_transform();
			const PackedVector3Array mesh_faces = mesh_node->get_mesh()->get_faces();
			for (int v = 0; v < mesh_faces.size(); v++) {
				faces.push_back(relative.xform(mesh_faces[v]));
			}
		}
		Ref<ConcavePolygonShape3D> shape;
		shape.instantiate();
		shape->set_faces(faces);
		shape->set_backface_collision_enabled(true);
		shapes()[p_key] = shape;
		Ref<ConvexPolygonShape3D> hull;
		hull.instantiate();
		hull->set_points(faces);
		hulls()[p_key] = hull;
	}
	ItemCollider *collider = memnew(ItemCollider);
	collider->layer_bit = p_in_world ? WORLD_LAYER_BIT_VALUE : LAYER_BIT_VALUE;
	collider->hull_layer_bit = p_in_world ? WORLD_HULL_LAYER_BIT_VALUE : HULL_LAYER_BIT_VALUE;
	collider->set_collision_layer(collider->layer_bit);
	collider->_params->set_collision_mask(collider->layer_bit);
	CollisionShape3D *collision = memnew(CollisionShape3D);
	collision->set_shape(shapes()[p_key]);
	collider->add_child(collision);
	if (p_with_hull) {
		collider->hull_body = memnew(StaticBody3D);
		collider->hull_body->set_collision_layer(collider->hull_layer_bit);
		collider->hull_body->set_collision_mask(0);
		CollisionShape3D *hull_collision = memnew(CollisionShape3D);
		hull_collision->set_shape(hulls()[p_key]);
		collider->hull_body->add_child(hull_collision);
		collider->add_child(collider->hull_body);
	}
	if (OS::get_singleton()->get_environment("NONATIVESURF").is_empty()) { // (the native surface: built once per item, shared)
		const String native_key = String(p_key) + "_" + (p_with_hull ? "true" : "false");
		if (native_surfaces().find(native_key) == native_surfaces().end()) {
			Ref<ItemSurfaceNative> surface;
			surface.instantiate();
			surface->setup(shapes()[p_key]->get_faces(), p_with_hull);
			native_surfaces()[native_key] = surface;
		}
		const Ref<ItemSurfaceNative> built = native_surfaces()[native_key];
		if (!p_with_hull || built->has_convex_hull()) { // (an item that wants a hull and the native one could not build one: the physics bodies answer)
			collider->native = built;
		}
	}
	return collider;
}

// True when `world_point` is inside the item's convex hull (only when the collider was built with one).
bool ItemCollider::is_inside(const Vector3 &p_world_point) const {
	if (hull_body == nullptr || !is_inside_tree()) {
		return false;
	}
	if (native.is_valid()) {
		return Object::cast_to<ItemSurfaceNative>(native.ptr())->is_inside_hull(p_world_point);
	}
	Ref<PhysicsPointQueryParameters3D> query;
	query.instantiate();
	query->set_position(p_world_point);
	query->set_collision_mask(hull_layer_bit);
	return !get_world_3d()->get_direct_space_state()->intersect_point(query, 1).is_empty();
}

// True when `world_point` is inside the item's own triangles (not just its hull: a hollow or a dimple is outside): a ray from the point is cast on through the mesh and the surfaces
// it crosses are counted, an odd count is inside. For a closed mesh; up to RAY_CROSSINGS crossings.
bool ItemCollider::is_inside_mesh(const Vector3 &p_world_point) const {
	if (!is_inside_tree()) {
		return false;
	}
	if (native.is_valid()) {
		return Object::cast_to<ItemSurfaceNative>(native.ptr())->is_inside_mesh(p_world_point, RAY_CROSSINGS_VALUE, RAY_LENGTH_VALUE);
	}
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	Ref<PhysicsRayQueryParameters3D> query;
	query.instantiate();
	query->set_collision_mask(layer_bit);
	query->set_hit_back_faces(true);
	Vector3 from = p_world_point;
	const Vector3 direction = Vector3(0.3f, 1.0f, 0.2f).normalized(); // (not along an axis: a ray along a mesh's edge or seam counts it twice)
	int crossings = 0;
	for (int i = 0; i < RAY_CROSSINGS_VALUE; i++) {
		query->set_from(from);
		query->set_to(from + direction * (real_t)RAY_LENGTH_VALUE);
		const Dictionary hit = space->intersect_ray(query);
		if (hit.is_empty()) {
			break;
		}
		crossings++;
		from = (Vector3)hit["position"] + direction * 0.0002f;
	}
	return crossings % 2 == 1;
}

// `distance()` with a sign when there is a hull to tell inside from outside: negative inside the item.
double ItemCollider::signed_distance(const Vector3 &p_world_point) const {
	const double size = Math::abs(distance(p_world_point));
	return is_inside(p_world_point) ? -size : size;
}

// Puts the collider where the model it was built from is, given the model's transform (its scale is already in the shape).
void ItemCollider::place(const Transform3D &p_model_transform) {
	set_global_transform(Transform3D(p_model_transform.basis.orthonormalized(), p_model_transform.origin));
	if (native.is_valid()) {
		Object::cast_to<ItemSurfaceNative>(native.ptr())->place(get_global_transform());
	}
	force_update_transform(); // (a transform change reaches the physics server at the end of the frame otherwise: the query below would see the old place)
}

// The distance from `world_point` to the item's nearest surface (up to MARGIN; never negative: inside / outside is the caller's, from a hull or a stand-in).
double ItemCollider::distance(const Vector3 &p_world_point) const {
	if (!is_inside_tree()) {
		return MARGIN_VALUE;
	}
	if (native.is_valid()) {
		return Object::cast_to<ItemSurfaceNative>(native.ptr())->distance(p_world_point, MARGIN_VALUE);
	}
	_params->set_transform(Transform3D(Basis(), p_world_point));
	const Dictionary info = get_world_3d()->get_direct_space_state()->get_rest_info(_params);
	if (info.is_empty()) {
		return MARGIN_VALUE;
	}
	const double d = (double)p_world_point.distance_to((Vector3)info["point"]);
	return d < MARGIN_VALUE ? d : MARGIN_VALUE;
}
