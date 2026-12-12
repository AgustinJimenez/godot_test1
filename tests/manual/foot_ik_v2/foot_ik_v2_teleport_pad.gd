extends Node3D
## A teleport pad of the IK v2 lab: a glowing circle in the ground with a floating label. Step on it and the lab character is moved next to its partner pad (`target`), which
## stands in the ragdoll area or back in the main one. The partner is locked for a moment so the arrival does not send the character straight back.

const RADIUS := 1.6
const LOCK_SECONDS := 1.5
const ARRIVAL_DISTANCE := 4.0 ## m from the partner pad's centre, along its +z

var label_text := "TELEPORT"
var color := Color(0.2, 0.85, 1.0)
var target: Node3D ## the partner pad
var arrival_position := Vector3.INF ## when set (world), the character is put there instead of beside the partner pad (a pad to a place, not to a pad: `target` may then be the pad itself)
var arrival_yaw := PI
var _lock := 0.0


func _ready() -> void:
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.emission_enabled = true
	material.emission = color
	material.emission_energy_multiplier = 1.5
	var disc := MeshInstance3D.new()
	var disc_mesh := CylinderMesh.new()
	disc_mesh.top_radius = RADIUS
	disc_mesh.bottom_radius = RADIUS
	disc_mesh.height = 0.03
	disc.mesh = disc_mesh
	disc.material_override = material
	disc.position.y = 0.016
	add_child(disc)
	var ring := MeshInstance3D.new()
	var ring_mesh := TorusMesh.new()
	ring_mesh.inner_radius = RADIUS * 0.96
	ring_mesh.outer_radius = RADIUS * 1.12
	ring.mesh = ring_mesh
	ring.scale.y = 0.12
	ring.material_override = material
	ring.position.y = 0.04
	add_child(ring)
	var beam := MeshInstance3D.new() # a tall faint beam of light: the pad is seen from far away
	var beam_mesh := CylinderMesh.new()
	beam_mesh.top_radius = RADIUS * 0.85
	beam_mesh.bottom_radius = RADIUS * 0.85
	beam_mesh.height = 12.0
	beam_mesh.cap_top = false
	beam_mesh.cap_bottom = false
	beam.mesh = beam_mesh
	var beam_material := StandardMaterial3D.new()
	beam_material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	beam_material.albedo_color = Color(color.r, color.g, color.b, 0.16)
	beam_material.emission_enabled = true
	beam_material.emission = color
	beam_material.emission_energy_multiplier = 0.8
	beam_material.cull_mode = BaseMaterial3D.CULL_DISABLED
	beam_material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	beam.material_override = beam_material
	beam.position.y = 6.0
	beam.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(beam)
	var text := Label3D.new()
	text.text = label_text
	text.font_size = 96
	text.pixel_size = 0.01
	text.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	text.modulate = color
	text.outline_size = 24
	text.position.y = 3.2
	text.no_depth_test = true
	add_child(text)
	var area := Area3D.new()
	area.collision_layer = 0
	area.collision_mask = 2 # (the player lives on layer 2)
	var shape := CollisionShape3D.new()
	var cylinder := CylinderShape3D.new()
	cylinder.radius = RADIUS
	cylinder.height = 2.0
	shape.shape = cylinder
	shape.position.y = 1.0
	area.add_child(shape)
	add_child(area)
	area.body_entered.connect(_on_body_entered)


func _physics_process(p_delta: float) -> void:
	_lock = maxf(_lock - p_delta, 0.0)


func lock() -> void:
	_lock = LOCK_SECONDS


func _on_body_entered(p_body: Node) -> void:
	if _lock > 0.0 or target == null or not p_body is Player:
		return
	var player := p_body as Player
	if player.is_stunned():
		return
	(target as Node).call(&"lock")
	_lock = LOCK_SECONDS
	if arrival_position != Vector3.INF:
		player.global_position = arrival_position
		player.velocity = Vector3.ZERO
		player.rotation = Vector3(0.0, arrival_yaw, 0.0)
		return
	player.global_position = target.global_position + Vector3(0.0, 0.3, ARRIVAL_DISTANCE)
	player.velocity = Vector3.ZERO
	player.rotation = Vector3(0.0, PI, 0.0) # (faces the pad it arrived beside)
