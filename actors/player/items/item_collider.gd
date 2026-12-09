class_name ItemCollider
extends StaticBody3D
## The real surface of an item for the grip: a static body made of the item's own triangles (a concave shape, so a medikit's handle stays a hole the fingers can go through), on its own physics layer
## that nothing else collides with. `distance()` is the distance from a point in the world to that surface, from one shape query: a sphere of `MARGIN` round the point, whose rest info is the nearest point
## of the triangles inside it (exact to a few tenths of a mm; the margin-inflated contact pairs used before were wrong by up to several cm outside the item). The size of the distance only: inside or
## outside comes from a hull or a stand-in.

const LAYER_BIT := 128 ## physics layer 8: the grip surfaces of the item in the hand
const WORLD_LAYER_BIT := 512 ## physics layer 10: the grip surfaces of items lying in the world (a separate layer: the hand's own item must not be the one a reach measures against)
const MARGIN := 0.08 ## m: the farthest the distance is measured; beyond it `distance()` returns this
const HULL_LAYER_BIT := 256 ## physics layer 9: the convex hulls the inside / outside test uses (of the item in the hand)
const RAY_CROSSINGS := 16 ## the most surfaces `is_inside_mesh` counts
const RAY_LENGTH := 1.0 ## m: past the largest item
const WORLD_HULL_LAYER_BIT := 1024 ## physics layer 11: the same for items in the world

static var _probe: SphereShape3D
static var _hulls: Dictionary = {} ## key -> the ConvexPolygonShape3D hull of the same triangles
static var _shapes: Dictionary = {} ## key -> the ConcavePolygonShape3D of a model, in the model's frame (rotation and position taken out, scale kept)
static var _native_surfaces: Dictionary = {} ## key -> the ItemSurfaceNative of the same triangles (when the native library is built)

var _params := PhysicsShapeQueryParameters3D.new()
var layer_bit := LAYER_BIT
var hull_layer_bit := HULL_LAYER_BIT
var hull_body: StaticBody3D ## a convex hull of the whole item, on its own layer, to tell inside from outside (null: not wanted, the item is not convex)
var native: RefCounted ## the item's triangles in C++ (`ItemSurfaceNative`: the distance, the hull test and the ray parity without physics queries); null: the physics bodies answer, as the script always did


## A collider for `model` (a drawn item): its triangles in the model's own frame, cached under `key` (the same item drawn at the same scale is the same shape). Not in the tree yet.
static func build(model: Node3D, key: StringName, with_hull: bool = false, in_world: bool = false) -> ItemCollider:
	if not _shapes.has(key):
		var faces := PackedVector3Array()
		var to_model := Transform3D(model.global_transform.basis.orthonormalized(), model.global_transform.origin).affine_inverse()
		var nodes: Array = [model]
		nodes.append_array(model.find_children("*", "MeshInstance3D", true, false))
		for node in nodes:
			var mesh_node := node as MeshInstance3D
			if mesh_node == null or mesh_node.mesh == null:
				continue
			var relative := to_model * mesh_node.global_transform
			for vertex in mesh_node.mesh.get_faces():
				faces.append(relative * vertex)
		var shape := ConcavePolygonShape3D.new()
		shape.set_faces(faces)
		shape.backface_collision = true
		_shapes[key] = shape
		var hull := ConvexPolygonShape3D.new()
		hull.points = faces
		_hulls[key] = hull
	var collider := ItemCollider.new()
	collider.layer_bit = WORLD_LAYER_BIT if in_world else LAYER_BIT
	collider.hull_layer_bit = WORLD_HULL_LAYER_BIT if in_world else HULL_LAYER_BIT
	collider.collision_layer = collider.layer_bit
	collider._params.collision_mask = collider.layer_bit
	var collision := CollisionShape3D.new()
	collision.shape = _shapes[key]
	collider.add_child(collision)
	if with_hull:
		collider.hull_body = StaticBody3D.new()
		collider.hull_body.collision_layer = collider.hull_layer_bit
		collider.hull_body.collision_mask = 0
		var hull_collision := CollisionShape3D.new()
		hull_collision.shape = _hulls[key]
		collider.hull_body.add_child(hull_collision)
		collider.add_child(collider.hull_body)
	if ClassDB.class_exists(&"ItemSurfaceNative") and OS.get_environment("NONATIVESURF") == "": # (the native surface: built once per item, shared)
		var native_key := "%s_%s" % [key, with_hull]
		if not _native_surfaces.has(native_key):
			var surface: RefCounted = ClassDB.instantiate(&"ItemSurfaceNative")
			surface.call("setup", (_shapes[key] as ConcavePolygonShape3D).get_faces(), with_hull)
			_native_surfaces[native_key] = surface
		var built: RefCounted = _native_surfaces[native_key]
		if not with_hull or built.call("has_convex_hull"): # (an item that wants a hull and the native one could not build one: the physics bodies answer)
			collider.native = built
	return collider


## True when `world_point` is inside the item's convex hull (only when the collider was built with one).
func is_inside(world_point: Vector3) -> bool:
	if hull_body == null or not is_inside_tree():
		return false
	if native != null:
		return native.call("is_inside_hull", world_point)
	var query := PhysicsPointQueryParameters3D.new()
	query.position = world_point
	query.collision_mask = hull_layer_bit
	return not get_world_3d().direct_space_state.intersect_point(query, 1).is_empty()


## True when `world_point` is inside the item's own triangles (not just its hull: a hollow or a dimple, the apple's round its stalk, is outside): a ray from the point is cast on through the mesh and the
## surfaces it crosses are counted, an odd count is inside. For a closed mesh; up to `RAY_CROSSINGS` crossings.
func is_inside_mesh(world_point: Vector3) -> bool:
	if not is_inside_tree():
		return false
	if native != null:
		return native.call("is_inside_mesh", world_point, RAY_CROSSINGS, RAY_LENGTH)
	var space := get_world_3d().direct_space_state
	var query := PhysicsRayQueryParameters3D.new()
	query.collision_mask = layer_bit
	query.hit_back_faces = true
	var from := world_point
	var direction := Vector3(0.3, 1.0, 0.2).normalized() # (not along an axis: a ray along a mesh's edge or seam counts it twice)
	var crossings := 0
	for i in RAY_CROSSINGS:
		query.from = from
		query.to = from + direction * RAY_LENGTH
		var hit := space.intersect_ray(query)
		if hit.is_empty():
			break
		crossings += 1
		from = (hit["position"] as Vector3) + direction * 0.0002
	return crossings % 2 == 1


## `distance()` with a sign when there is a hull to tell inside from outside: negative inside the item.
func signed_distance(world_point: Vector3) -> float:
	var size := absf(distance(world_point))
	return -size if is_inside(world_point) else size


func _init() -> void:
	collision_layer = LAYER_BIT
	collision_mask = 0
	if _probe == null:
		_probe = SphereShape3D.new()
		_probe.radius = MARGIN
	_params.shape = _probe
	_params.collision_mask = LAYER_BIT
	_params.margin = 0.0


## Puts the collider where the model it was built from is, given the model's transform (its scale is already in the shape).
func place(model_transform: Transform3D) -> void:
	global_transform = Transform3D(model_transform.basis.orthonormalized(), model_transform.origin)
	if native != null:
		native.call("place", global_transform)
	force_update_transform() # (a transform change reaches the physics server at the end of the frame otherwise: the query below would see the old place)


## The distance from `world_point` to the item's nearest surface (up to `MARGIN`; never negative: inside / outside is the caller's, from a hull or a stand-in).
func distance(world_point: Vector3) -> float:
	if not is_inside_tree():
		return MARGIN
	if native != null:
		return native.call("distance", world_point, MARGIN)
	_params.transform = Transform3D(Basis.IDENTITY, world_point)
	var info := get_world_3d().direct_space_state.get_rest_info(_params)
	if info.is_empty():
		return MARGIN
	return minf(world_point.distance_to(info["point"] as Vector3), MARGIN)
