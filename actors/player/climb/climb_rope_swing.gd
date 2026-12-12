class_name ClimbRopeSwing
extends Node3D
## A rope to swing on (task 109): hangs `length` below this node (the anchor, in the group `rope_swing`). By default it is a chain of Jolt rigid bodies (`use_bodies`): capsule segments joined by ball joints from a fixed
## anchor, so the engine's own solver makes it hang, swing and lie on the floor. It is on its own collision layer (it meets the world, not the player's capsule: the body pushes the segments aside by impulses
## instead, so a rope never blocks or jams the player). While the climb swings on it, a kinematic body at the hands is joined to the segment there, and the hands drag the rope. Without bodies (`use_bodies` false) it
## is the C++ chain (`ClimbRopeSimNative`: a verlet chain). Either way the tube it is drawn as and the nearest point to the hands come from the native class.
## The climb takes hold with the action key near any point of it; the body then swings like a pendulum (`ClimbStatesNative.swing_*`): forward / back climb it, sprint + forward / back pump it, the action key lets go.

const ROPE_LAYER := 1 << 19 ## the physics layer the rope's bodies are on (layer 20): they collide with the world (layer 1), not with the player

@export var length := 3.0
@export var thickness := 0.03
@export var color := Color(0.9, 0.76, 0.3) ## the rope's colour (a yellowish hemp)
@export var floor_y := 0.0 ## the floor the verlet rope lies on (the bodies meet the real floor)
@export var body_radius := 0.48 ## m the player's body pushes the rope out to
@export var use_bodies := true ## Jolt bodies and joints (false: the C++ verlet chain)
@export var segment_length := 0.4 ## m of one body of the chain
@export var segment_mass := 0.15

var sim: Object = ClassDB.instantiate(&"ClimbRopeSimNative") if ClassDB.class_exists(&"ClimbRopeSimNative") else null
var _mesh := ArrayMesh.new()
var _instance := MeshInstance3D.new()
var _pin := -1
var _ready_sim := false
var _pin_position := Vector3.ZERO
var _segments: Array[RigidBody3D] = []
var _anchor_body: StaticBody3D
var _hand_body: AnimatableBody3D = null
var _hand_joint: PinJoint3D = null
var _hand_segment := -1
var _pin_offset := Vector3.ZERO ## from the hands to the rope's own axis at the segment held: the hand body starts on the rope and slides onto the hands
var _pin_age := 0.0


func _ready() -> void:
	add_to_group(&"rope_swing") # (it starts on first use: a level sets the position after adding the node)


## It starts where the node is on first use (a level sets the position after adding the node).
func _ensure() -> void:
	if sim == null or _ready_sim:
		return
	_ready_sim = true
	_instance.mesh = _mesh
	_instance.top_level = true # (the tube's vertices are in world space)
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.roughness = 0.9
	_instance.material_override = material
	add_child(_instance)
	_instance.global_transform = Transform3D.IDENTITY
	if use_bodies:
		_build_chain()
		sim.set_positions(_node_positions())
	else:
		sim.setup(global_position, length, maxi(int(length / 0.25), 6))
	_rebuild()


## The chain: a fixed anchor, `segments` capsule bodies hanging under it, a ball joint at the top of each.
func _build_chain() -> void:
	var count := maxi(int(round(length / segment_length)), 2)
	var seg := length / float(count)
	_anchor_body = StaticBody3D.new()
	_anchor_body.top_level = true
	_anchor_body.collision_layer = 0
	_anchor_body.collision_mask = 0
	add_child(_anchor_body)
	_anchor_body.global_position = global_position
	var above: PhysicsBody3D = _anchor_body
	for i in count:
		var body := RigidBody3D.new()
		body.top_level = true
		body.mass = segment_mass
		body.linear_damp = 0.4
		body.angular_damp = 4.0
		body.collision_layer = ROPE_LAYER
		body.collision_mask = 1
		body.can_sleep = false
		var shape := CollisionShape3D.new()
		var capsule := CapsuleShape3D.new()
		capsule.radius = thickness + 0.01
		capsule.height = maxf(seg, capsule.radius * 2.0 + 0.01)
		shape.shape = capsule
		body.add_child(shape)
		add_child(body)
		body.global_position = global_position - Vector3.UP * (seg * (float(i) + 0.5))
		var joint := PinJoint3D.new()
		add_child(joint)
		joint.global_position = global_position - Vector3.UP * (seg * float(i))
		joint.node_a = joint.get_path_to(above)
		joint.node_b = joint.get_path_to(body)
		_segments.append(body)
		above = body


## The nodes of the rope: the top of each segment, then the bottom of the last.
func _node_positions() -> PackedVector3Array:
	var points := PackedVector3Array()
	var half := segment_half()
	for body in _segments:
		points.append(body.global_position + body.global_basis.y * half)
	var last := _segments[_segments.size() - 1]
	points.append(last.global_position - last.global_basis.y * half)
	return points


func segment_half() -> float:
	return length / float(maxi(_segments.size(), 1)) * 0.5


## The nodes of the rope now (world space), whichever way it is simulated.
func positions() -> PackedVector3Array:
	_ensure()
	return sim.positions() if sim != null else PackedVector3Array()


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
	var count := maxi(_segments.size(), int(round(length / segment_length))) if use_bodies else maxi(int(length / 0.25), 6) - 1
	var seg := length / float(maxi(count, 1))
	return clampi(roundi(distance / seg), 1, maxi(count - 1, 1))


func unpin() -> void:
	_pin = -1


func _physics_process(delta: float) -> void:
	if sim == null:
		return
	_ensure()
	var player := get_tree().get_first_node_in_group(&"player") as Node3D
	if use_bodies:
		_push_by(player)
		_follow_pin()
		sim.set_positions(_node_positions())
	else:
		var feet := player.global_position if player != null else Vector3.ZERO
		sim.step(delta, _pin, _pin_position, player != null, feet + Vector3.UP * 0.4, feet + Vector3.UP * 1.4, body_radius, floor_y, 9.8)
	_rebuild()


## The player's body is not a collider of the rope (it would block and jam the body): segments inside its capsule get an impulse out of it.
func _push_by(player: Node3D) -> void:
	if player == null:
		return
	var a := player.global_position + Vector3.UP * 0.4
	var b := player.global_position + Vector3.UP * 1.4
	var ab := b - a
	for i in _segments.size():
		if _hand_segment >= 0 and absi(i - _hand_segment) <= 1:
			continue # (the segments the hands hold are not pushed)
		var body := _segments[i]
		var t := clampf((body.global_position - a).dot(ab) / ab.length_squared(), 0.0, 1.0)
		var away := body.global_position - (a + ab * t)
		var depth := body_radius - away.length()
		if depth > 0.0:
			# a gentle force out of the capsule, the stronger the deeper (at most 90 m/s^2): an impulse here threw the rope 25 m when the player stood on its line
			var dir := away.normalized() if away.length() > 0.05 else Vector3(1.0, 0.0, 0.0).rotated(Vector3.UP, float(i) * 0.7)
			body.apply_central_force(dir * body.mass * 90.0 * clampf(depth / body_radius, 0.0, 1.0))


## While the climb holds the rope: a kinematic body at the hands, joined to the segment there; it goes with the hands, the joint drags the chain.
func _follow_pin() -> void:
	if _pin < 0:
		if _hand_joint != null:
			_hand_joint.queue_free()
			_hand_body.queue_free()
			_hand_joint = null
			_hand_body = null
			_hand_segment = -1
		return
	var segment := clampi(_pin, 0, _segments.size() - 1)
	if _hand_joint == null or segment != _hand_segment:
		if _hand_joint != null:
			_hand_joint.queue_free()
		var body := _segments[segment]
		var half := segment_half()
		var on_axis := Geometry3D.get_closest_point_to_segment(_pin_position, body.global_position - body.global_basis.y * half, body.global_position + body.global_basis.y * half)
		_pin_offset = on_axis - _pin_position # (the hands first touched the rope up to a metre from where its segment is now: the joint holds the rope's own axis there, the hand body slides onto the hands)
		_pin_age = 0.0
		if _hand_body == null:
			_hand_body = AnimatableBody3D.new()
			_hand_body.top_level = true
			_hand_body.collision_layer = 0
			_hand_body.collision_mask = 0
			_hand_body.sync_to_physics = true
			_hand_body.position = on_axis # (top level: the position is the world one; set BEFORE it enters the scene, or the physics still has the body at the origin when the joint takes its anchor from it)
			add_child(_hand_body)
		else:
			_hand_body.global_position = on_axis
		_hand_joint = PinJoint3D.new()
		add_child(_hand_joint)
		_hand_joint.global_position = on_axis
		_hand_joint.node_a = _hand_joint.get_path_to(_hand_body)
		_hand_joint.node_b = _hand_joint.get_path_to(_segments[segment])
		_hand_segment = segment
	_pin_age += get_physics_process_delta_time()
	_hand_body.global_position = _pin_position + _pin_offset * clampf(1.0 - _pin_age / 0.35, 0.0, 1.0)


func _rebuild() -> void:
	var tube: Dictionary = sim.tube(thickness, 6)
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = tube["vertices"]
	arrays[Mesh.ARRAY_NORMAL] = tube["normals"]
	arrays[Mesh.ARRAY_INDEX] = tube["indices"]
	_mesh.clear_surfaces()
	_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
