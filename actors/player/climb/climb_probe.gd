class_name ClimbProbe
extends RefCounted
## Finds a climbable ledge in front of the body with ray casts only (no scene knowledge): a wall
## face ahead of the chest and a flat top above it. A "ledge" is {point, normal, top}: `point` is
## where the wall face meets the top edge, `normal` the wall's horizontal normal (pointing away
## from the wall, toward the player), `top` the height of the top surface.

const WALL_HEIGHTS := [2.5, 2.0, 1.5, 1.0] # m above the feet where the wall is looked for
const WALL_REACH := 0.75 # m ahead of the capsule centre
const MIN_TOP := 1.4 # m above the feet: lower than this is walked or stepped on
const MAX_TOP := 3.2 # m above the feet: higher than a jump plus the arms can reach
const TOP_INSET := 0.12 # m behind the wall face where the top surface is sampled
const FLAT := 0.8 # normal.y of a surface that counts as a top (0.9 until rounded edges: a pipe's top is only flat near its middle)
const FLAT_TOLERANCE := 0.06 # m the top may fall away over the hand's depth and width
const SAME_TOP := 0.12 # m a ledge may rise or fall along a shimmy step
const EDGE_USUAL_REACH := 2.3 # m over the feet: the height of a catch the body makes most easily (the edge search tries nearest this first)

## The native port (`ClimbProbeNative`, native/planet_crust/src/climb_probe_native.cpp, task 109) does the work when the library is loaded; the script below is the same maths, the fallback
## and the reference the lab compares it with (`use_native = false` makes the script run).
static var use_native := true
static var _native: Object = null


static func _native_probe() -> Object:
	if not use_native:
		return null
	if _native == null and ClassDB.class_exists(&"ClimbProbeNative"):
		_native = ClassDB.instantiate(&"ClimbProbeNative")
	return _native


## From `feet` looking along `forward` (horizontal). {} when there is no ledge in reach.
static func find(world: World3D, feet: Vector3, forward: Vector3, mask: int,
		exclude: Array[RID]) -> Dictionary:
	var native := _native_probe()
	if native != null:
		return native.call(&"find", world, feet, forward, mask, exclude)
	var space := world.direct_space_state
	for height: float in WALL_HEIGHTS:
		var from := feet + Vector3.UP * height
		var wall := _ray(space, from, from + forward * WALL_REACH, mask, exclude)
		if wall.is_empty() or absf((wall["normal"] as Vector3).y) > 0.3:
			continue
		var normal := Vector3((wall["normal"] as Vector3).x, 0.0, (wall["normal"] as Vector3).z)
		if normal.length_squared() < 0.25:
			continue
		normal = normal.normalized()
		var at: Vector3 = wall["position"]
		var top := _top(space, at, normal, feet.y, mask, exclude)
		if top.is_empty():
			continue
		return {"point": Vector3(at.x, (top["position"] as Vector3).y, at.z),
				"normal": normal, "top": (top["position"] as Vector3).y}
	return _find_edge(space, feet, forward, mask, exclude)


## No wall with a flat top ahead: any edge at hand height, the way the hops find the next one (a small ledge, a tile, a prop on a wall that goes on far above): its top between MIN_TOP and
## MAX_TOP over the feet, tried nearest the usual reach first.
static func _find_edge(space: PhysicsDirectSpaceState3D, feet: Vector3, forward: Vector3, mask: int,
		exclude: Array[RID]) -> Dictionary:
	var flat_forward := Vector3(forward.x, 0.0, forward.z)
	if flat_forward.length_squared() < 0.25:
		return {}
	flat_forward = flat_forward.normalized()
	var normal := -flat_forward
	var right := (-normal).cross(Vector3.UP).normalized()
	var heights: Array[float] = []
	var h := MIN_TOP
	while h <= MAX_TOP:
		heights.append(h)
		h += 0.08
	heights.sort_custom(func(a: float, b: float) -> bool: return absf(a - EDGE_USUAL_REACH) < absf(b - EDGE_USUAL_REACH))
	for height: float in heights:
		var spot := feet + flat_forward * 0.45 + Vector3.UP * height
		var found := _edge_at(space, normal, right, spot, mask, exclude)
		if not found.is_empty() and (found["normal"] as Vector3).dot(normal) > 0.7:
			return found
	return {}


## The ledge one shimmy step further: `point` moved sideways, wall and top looked up again.
## {} at the end of the ledge (no wall, no top, or a top that jumped by more than SAME_TOP).
static func follow(world: World3D, ledge: Dictionary, point: Vector3, mask: int,
		exclude: Array[RID]) -> Dictionary:
	var native := _native_probe()
	if native != null:
		return native.call(&"follow", world, ledge, point, mask, exclude)
	var space := world.direct_space_state
	var normal: Vector3 = ledge["normal"]
	var top_y: float = ledge["top"]
	var from := Vector3(point.x, top_y - 0.25, point.z) + normal * 0.5
	var wall := _ray(space, from, from - normal * 1.0, mask, exclude)
	if wall.is_empty():
		return {}
	var at: Vector3 = wall["position"]
	var top := _top(space, at, normal, top_y - 2.5, mask, exclude)
	if top.is_empty() or absf((top["position"] as Vector3).y - top_y) > SAME_TOP:
		return {}
	return {"point": Vector3(at.x, (top["position"] as Vector3).y, at.z),
			"normal": normal, "top": (top["position"] as Vector3).y}


static func _top(space: PhysicsDirectSpaceState3D, wall_at: Vector3, normal: Vector3,
		feet_y: float, mask: int, exclude: Array[RID]) -> Dictionary:
	var above := wall_at - normal * TOP_INSET
	above.y = feet_y + MAX_TOP + 0.3
	var hit := _ray(space, above, above - Vector3.UP * (MAX_TOP - MIN_TOP + 0.6), mask, exclude)
	if hit.is_empty() or (hit["normal"] as Vector3).y < FLAT:
		return {}
	var rise := (hit["position"] as Vector3).y - feet_y
	return hit if rise >= MIN_TOP and rise <= MAX_TOP else {}


static func _ray(space: PhysicsDirectSpaceState3D, from: Vector3, to: Vector3, mask: int,
		exclude: Array[RID]) -> Dictionary:
	var query := PhysicsRayQueryParameters3D.create(from, to, mask, exclude)
	return space.intersect_ray(query)


## Standing at the top of a wall and facing off it: the ledge under the feet, to hang from. {} when
## the ground goes on ahead (a step, not a drop) or there is no wall face under the edge.
static func find_below(world: World3D, feet: Vector3, forward: Vector3, mask: int,
		exclude: Array[RID]) -> Dictionary:
	var native := _native_probe()
	if native != null:
		return native.call(&"find_below", world, feet, forward, mask, exclude)
	var space := world.direct_space_state
	var out := feet + forward * 0.8
	if not _ray(space, out + Vector3.UP * 0.1, out - Vector3.UP * 0.4, mask, exclude).is_empty():
		return {} # ground still ahead
	var from := out - Vector3.UP * 0.25
	var wall := _ray(space, from, from - forward * 1.2, mask, exclude)
	if wall.is_empty() or absf((wall["normal"] as Vector3).y) > 0.3:
		return {}
	var normal := Vector3((wall["normal"] as Vector3).x, 0.0, (wall["normal"] as Vector3).z)
	if normal.length_squared() < 0.25:
		return {}
	var at: Vector3 = wall["position"]
	return {"point": Vector3(at.x, feet.y, at.z), "normal": normal.normalized(), "top": feet.y}


## True when something solid is within `distance` below `at`.
static func ground_within(world: World3D, at: Vector3, distance: float, mask: int,
		exclude: Array[RID]) -> bool:
	var native := _native_probe()
	if native != null:
		return native.call(&"ground_within", world, at, distance, mask, exclude)
	return not _ray(world.direct_space_state, at + Vector3.UP * 0.1, at - Vector3.UP * distance,
			mask, exclude).is_empty()


# ---- the next edge: any edge with room for the hands, in a direction (free climbing on a wall full of ledges)

static var debug_reason := ""
const NEXT_DEPTH := 0.08 ## m the top must run behind the lip (the hands' depth)
const NEXT_HALF_WIDTH := 0.14 ## m the top must run to each side of the point (two hands, a hold at least 0.28 m wide)
const NEXT_MIN_DISTANCE := 0.4 ## m from the ledge held: nearer is the same edge
const NEXT_REACH_UP := 1.65 ## m a hop may go up (the arms and a jump)
const NEXT_REACH_DOWN := 2.1 ## down (a drop onto the hands)
const NEXT_REACH_SIDE := 2.0 ## along the wall
const NEXT_MIN_OFFSET := 0.3 ## m a candidate must be off to a side / above / below for a direction that has that part
const NEXT_FAN_ANGLE := 0.85 ## rad off the wanted direction a candidate may be (nearer the direction costs less)
const NEXT_GRID_U := 0.08 ## m between two candidate places along the wall
const NEXT_GRID_V := 0.08 ## and up / down it
const NEXT_HAND_CLEAR := 0.3 ## m of free space above the top for the hands to wrap


## The edge to hop to from `ledge` (the one held) in `direction` (x: along the wall to the player's right, y: up), looked for by ray casts only, on whatever geometry is there: a flat top with
## a vertical face under its lip, a hand-deep and two-hands-wide, with room above for the hands. The nearest in that direction (within a fan of it), {} when there is none.
static func find_next(world: World3D, ledge: Dictionary, direction: Vector2, mask: int,
		exclude: Array[RID], reach_scale := 1.0) -> Dictionary:
	if direction.length_squared() < 0.01:
		return {}
	var native := _native_probe()
	if native != null:
		return native.call(&"find_next", world, ledge, direction, mask, exclude, reach_scale)
	var space := world.direct_space_state
	var normal: Vector3 = ledge["normal"]
	var right := (-normal).cross(Vector3.UP).normalized()
	var point: Vector3 = ledge["point"]
	var wanted := direction.normalized()
	var candidates: Array = [] # [cost, du, dv]
	# a grid of places across the wall (finer than an edge is narrow: a polar fan missed edges that fell between its rays), kept when it lies in a fan off the wanted direction and in reach
	var du := -NEXT_REACH_SIDE * reach_scale
	while du <= NEXT_REACH_SIDE * reach_scale:
		var dv := -NEXT_REACH_DOWN * reach_scale
		while dv <= NEXT_REACH_UP * reach_scale:
			var offset := Vector2(du, dv)
			var distance := offset.length()
			dv += NEXT_GRID_V
			if distance < NEXT_MIN_DISTANCE:
				continue
			var way := offset / distance
			var angle := absf(wanted.angle_to(way))
			if angle > NEXT_FAN_ANGLE or distance > _next_reach(way) * reach_scale:
				continue
			# a direction held has to be honoured: up means above (not level), down below, left / right to that side
			if (wanted.y > 0.35 and offset.y < NEXT_MIN_OFFSET) or (wanted.y < -0.35 and offset.y > -NEXT_MIN_OFFSET):
				continue
			if (wanted.x > 0.35 and offset.x < NEXT_MIN_OFFSET) or (wanted.x < -0.35 and offset.x > -NEXT_MIN_OFFSET):
				continue
			candidates.append([distance + angle * 0.55, offset.x, offset.y])
		du += NEXT_GRID_U
	candidates.sort_custom(func(a: Array, b: Array) -> bool: return a[0] < b[0])
	for candidate: Array in candidates:
		var spot := point + right * (candidate[1] as float) + Vector3.UP * (candidate[2] as float)
		var found := _edge_at(space, normal, right, spot, mask, exclude)
		if found.is_empty():
			continue
		var lip: Vector3 = found["point"]
		if lip.distance_to(point) < NEXT_MIN_DISTANCE * 0.8 or (found["normal"] as Vector3).dot(normal) < 0.7:
			continue
		return found
	return {}


## The ledge round a corner (side +1 right, -1 left of the one held): an outside corner the ledge goes on round, or an inside one it ends at. Native only (`ClimbProbeNative.find_corner`); {} without it.
static func find_corner(world: World3D, ledge: Dictionary, side: int, mask: int, exclude: Array[RID]) -> Dictionary:
	var native := _native_probe()
	if native == null:
		return {}
	return native.call(&"find_corner", world, ledge, side, mask, exclude)


## An obstacle to vault running at it (a face ahead, a flat top 0.45-1.3 m over the feet and at most 1.2 m deep, ground to land on beyond): {point, normal, top, depth, land}. Native only.
static func find_vault(world: World3D, feet: Vector3, forward: Vector3, mask: int, exclude: Array[RID]) -> Dictionary:
	var native := _native_probe()
	if native == null:
		return {}
	return native.call(&"find_vault", world, feet, forward, mask, exclude)


## A wall to run along, beside the body moving along `forward`: {normal, point, side (+1 right, -1 left), distance, ahead}. Native only.
static func find_run_wall(world: World3D, at: Vector3, forward: Vector3, mask: int, exclude: Array[RID]) -> Dictionary:
	var native := _native_probe()
	if native == null:
		return {}
	return native.call(&"find_run_wall", world, at, forward, mask, exclude)


## A pole, pipe or post ahead to climb (thin, vertical, both up and down from the chest): {axis, normal (from the pole toward the body), radius, top, bottom}. Native only.
static func find_pole(world: World3D, at: Vector3, forward: Vector3, mask: int, exclude: Array[RID]) -> Dictionary:
	var native := _native_probe()
	if native == null:
		return {}
	return native.call(&"find_pole", world, at, forward, mask, exclude)


## A low wall to take cover behind, ahead (`toward`): {point, normal (from the wall toward the body), top, distance}. Native only.
static func find_cover(world: World3D, at: Vector3, toward: Vector3, mask: int, exclude: Array[RID]) -> Dictionary:
	var native := _native_probe()
	if native == null:
		return {}
	return native.call(&"find_cover", world, at, toward, mask, exclude)


static func _next_reach(way: Vector2) -> float:
	if way.y > 0.35:
		return NEXT_REACH_UP
	if way.y < -0.35:
		return NEXT_REACH_DOWN
	return NEXT_REACH_SIDE


## The edge near `spot` (its place across the wall and about its height), or {}. The face is found by a horizontal ray, the top by a ray down just behind the lip, and the room for the hands
## (depth, width, free space above) by more of them.
static func _edge_at(space: PhysicsDirectSpaceState3D, normal: Vector3, right: Vector3, spot: Vector3,
		mask: int, exclude: Array[RID]) -> Dictionary:
	var start := Vector3(spot.x, spot.y - 0.04, spot.z) + normal * 0.7
	var face := _ray(space, start, start - normal * 1.4, mask, exclude)
	if face.is_empty() or absf((face["normal"] as Vector3).y) > 0.3:
		debug_reason = "edge_at #1"
		return {}
	var face_n := Vector3((face["normal"] as Vector3).x, 0.0, (face["normal"] as Vector3).z)
	if face_n.length_squared() < 0.25:
		debug_reason = "edge_at #2"
		return {}
	face_n = face_n.normalized()
	var at: Vector3 = face["position"]
	var above := at - face_n * 0.05 + Vector3.UP * 0.32
	var top := _ray(space, above, above - Vector3.UP * 0.45, mask, exclude)
	if top.is_empty() or (top["normal"] as Vector3).y < FLAT:
		debug_reason = "edge_at #3"
		return {}
	var top_y: float = (top["position"] as Vector3).y
	if absf(top_y - spot.y) > 0.2:
		debug_reason = "edge_at #4"
		return {}
	var lip := Vector3(at.x, top_y, at.z)
	var deep := lip - face_n * NEXT_DEPTH
	if not _flat_at(space, deep, top_y, mask, exclude):
		debug_reason = "edge_at #5"
		return {}
	for side: float in [-1.0, 1.0]: # (wide enough: the top and the face go on to either side)
		var beside := deep + right * side * NEXT_HALF_WIDTH
		if not _flat_at(space, beside, top_y, mask, exclude):
			debug_reason = "edge_at #6"
			return {}
		var from := beside + face_n * 0.5 - Vector3.UP * 0.05
		if _ray(space, from, from - face_n * 0.8, mask, exclude).is_empty():
			debug_reason = "edge_at #7"
			return {}
	var hands_from := lip - face_n * 0.05 + Vector3.UP * 0.02 # (room above for the hands)
	if not _ray(space, hands_from, hands_from + Vector3.UP * NEXT_HAND_CLEAR, mask, exclude).is_empty():
		debug_reason = "edge_at #8"
		return {}
	return {"point": lip, "normal": face_n, "top": top_y}


static func _flat_at(space: PhysicsDirectSpaceState3D, at: Vector3, top_y: float, mask: int,
		exclude: Array[RID]) -> bool:
	var from := Vector3(at.x, top_y + 0.2, at.z)
	var hit := _ray(space, from, from - Vector3.UP * 0.4, mask, exclude)
	return not hit.is_empty() and (hit["normal"] as Vector3).y >= FLAT and absf((hit["position"] as Vector3).y - top_y) < FLAT_TOLERANCE
