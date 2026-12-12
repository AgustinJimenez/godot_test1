class_name ClimbRopeSwing
extends Node3D
## A rope to swing on (task 109): hangs `length` below this node (the anchor, in the group `rope_swing`), a rope with physics (`ClimbRopeSimNative`: a verlet chain that keeps its length, lies on the floor and is pushed out
## of the player's body). The climb takes hold of it with the action key when the hands are near any point of it; the body then swings on it like a pendulum (`ClimbStatesNative.swing_*`): the forward / back keys
## pump it, the action key lets go with the swing's speed (up and out), crouch drops. While it swings the rope is pinned to the hands and the part below them hangs free, pushed aside by the body.

@export var length := 3.0
@export var thickness := 0.03
@export var color := Color(0.9, 0.76, 0.3) ## the rope's colour (a yellowish hemp)
@export var floor_y := 0.0 ## the floor it lies on (its end hangs down to here when the rope is long enough)
@export var body_radius := 0.38 ## m the player's body pushes the rope out to

var sim: Object = ClassDB.instantiate(&"ClimbRopeSimNative") if ClassDB.class_exists(&"ClimbRopeSimNative") else null
var _mesh := ArrayMesh.new()
var _instance := MeshInstance3D.new()
var _pin := -1
var _ready_sim := false
var _pin_position := Vector3.ZERO


func _ready() -> void:
	add_to_group(&"rope_swing") # (the simulation starts on first use: a level sets the position after adding the node)


## The simulation starts where the node is on first use (a level sets the position after adding the node).
func _ensure() -> void:
	if sim == null or _ready_sim:
		return
	_ready_sim = true
	sim.setup(global_position, length, maxi(int(length / 0.25), 6))
	_instance.mesh = _mesh
	_instance.top_level = true # (the tube's vertices are in world space)
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.roughness = 0.9
	_instance.material_override = material
	add_child(_instance)
	_instance.global_transform = Transform3D.IDENTITY
	_rebuild()


## {index, position, distance}: the point of the rope nearest to `point`.
func nearest_point(point: Vector3) -> Dictionary:
	_ensure()
	return sim.nearest(point) if sim != null else {"index": 0, "position": global_position, "distance": 1e9}


## Holds node `index` of the rope at `position` (the hands of the body that swings on it).
func pin(index: int, position: Vector3) -> void:
	_pin = index
	_pin_position = position


## The rope's node `distance` m from the anchor (the hands' place when the body has climbed there).
func index_for(distance: float) -> int:
	var count := maxi(int(length / 0.25), 6)
	return clampi(roundi(distance / (length / float(count - 1))), 1, count - 2)


func unpin() -> void:
	_pin = -1


func _physics_process(delta: float) -> void:
	if sim == null:
		return
	_ensure()
	var player := get_tree().get_first_node_in_group(&"player") as Node3D
	var feet := player.global_position if player != null else Vector3.ZERO
	sim.step(delta, _pin, _pin_position, player != null, feet + Vector3.UP * 0.4, feet + Vector3.UP * 1.4, body_radius, floor_y, 9.8)
	_rebuild()


func _rebuild() -> void:
	var tube: Dictionary = sim.tube(thickness, 6)
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = tube["vertices"]
	arrays[Mesh.ARRAY_NORMAL] = tube["normals"]
	arrays[Mesh.ARRAY_INDEX] = tube["indices"]
	_mesh.clear_surfaces()
	_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
