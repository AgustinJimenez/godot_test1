extends Node3D
## The climb playground (task 109): one scene with every traversal the climb has, to play by hand (the labs are scripted). Open it and Play Scene (F6): the mouse is captured as in the game, the player stands at the
## start (south, looking north). Stations in a row from west to east, each with a sign; see `_stations`. `-- --smoke` builds it, runs 90 frames and prints PLAYGROUND_OK.
## godot --path . res://tests/manual/climb/climb_playground.tscn

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const INSTALL_V2 := preload("res://actors/player/foot_ik_v2/foot_ik_v2_install.gd")
const INSTALL_CLIMB := preload("res://actors/player/climb/player_climb_install.gd")

var player: Player
var climb: PlayerClimb
var _frames := 0
var _smoke := false


func _ready() -> void:
	_smoke = "--smoke" in OS.get_cmdline_user_args()
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 35.0, 0.0)
	add_child(light)
	var environment := WorldEnvironment.new()
	environment.environment = Environment.new()
	environment.environment.background_mode = Environment.BG_COLOR
	environment.environment.background_color = Color(0.45, 0.55, 0.65)
	environment.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.environment.ambient_light_color = Color(0.7, 0.7, 0.75)
	add_child(environment)
	_box(Vector3(4.0, -0.2, 0.0), Vector3(140.0, 0.4, 60.0)) # the floor, its top at y = 0
	_stations()
	player = PLAYER_SCENE.instantiate() as Player
	add_child(player)
	player.global_position = Vector3(0.0, 0.05, 6.0)
	INSTALL_V2.install(player.body, player.skeleton)
	climb = INSTALL_CLIMB.install(player)
	_hud()


func _physics_process(_delta: float) -> void:
	_frames += 1
	if _smoke and _frames == 90:
		print("PLAYGROUND_OK state=%d y=%.2f" % [climb.state, player.global_position.y])
		get_tree().quit()


func _stations() -> void:
	# 1: a wall of holds (x = -24): walk up to it and jump, then up / down / sideways with the move keys, up past the top to mantle
	_box(Vector3(-24.0, 3.0, -3.0), Vector3(8.0, 6.0, 0.4))
	var holds := ClimbHoldWall.new()
	add_child(holds)
	holds.position = Vector3(-24.0, 0.6, -2.8)
	_sign(Vector3(-24.0, 2.2, 1.0), "1  WALL OF HOLDS\nJump at the wall, then move keys\n(up past the top to pull up)")
	# 2: a rope swing (x = -16): stand under the rope's end and press jump, forward / back pump, jump lets go
	var swing := ClimbRopeSwing.new()
	swing.length = 10.0 # (it hangs down to the floor: the hands take it anywhere along it)
	add_child(swing)
	swing.position = Vector3(-16.0, 10.2, 0.0)
	_box(Vector3(-16.0, 10.5, 0.0), Vector3(0.9, 0.6, 0.9), Color(0.62, 0.27, 0.2)) # (the brick block the rope hangs from)
	_sign(Vector3(-16.0, 3.4, 2.0), "2  ROPE SWING\nJump at the rope anywhere along it to grab\nW / S climb up / down the rope\nsprint + W / S pump the swing, jump lets go, crouch drops")
	# 3: monkey bars (x = -8): stand under the bar and press jump, W / S along it, jump lets go forward, crouch drops
	var bars := ClimbMonkeyBars.new()
	bars.end = Vector3(8.0, 0.0, 0.0)
	add_child(bars)
	bars.position = Vector3(-12.0, 2.75, 0.0)
	_box(Vector3(-12.0, 1.4, 0.0), Vector3(0.2, 2.8, 0.2))
	_box(Vector3(-4.0, 1.4, 0.0), Vector3(0.2, 2.8, 0.2))
	_sign(Vector3(-8.0, 3.4, 2.0), "3  MONKEY BARS\nStand under the bar, jump to grab\nW / S along it, jump lets go, crouch drops")
	# 4: a beam (x = 0): steps up (jump), a 1 m platform, an 8 m beam 0.3 m wide, a far platform. Push sideways: a short push is caught, a held one falls. Walk back (S) on the beam: it pivots.
	_box(Vector3(0.0, 0.25, 1.2), Vector3(3.0, 0.5, 1.2))
	_box(Vector3(0.0, 0.5, -1.0), Vector3(3.0, 1.0, 3.0))
	_box(Vector3(0.0, 0.5, -6.5), Vector3(0.3, 1.0, 8.0))
	_box(Vector3(0.0, 0.5, -12.5), Vector3(3.0, 1.0, 4.0))
	_sign(Vector3(0.0, 2.6, 3.2), "4  BEAM\nSteps up to a platform, then the beam north\nA / D at the edge: caught if short, falls if held\nS on the beam: it pivots round")
	# 5: a ledge beside a wall (x = 8): walk onto the 0.7 m ledge from the west end, face the wall and press crouch: it shuffles along it (A / D)
	_box(Vector3(8.0, 1.2, -3.0), Vector3(12.0, 2.4, 0.4))
	_box(Vector3(8.0, 0.5, -2.45), Vector3(8.0, 1.0, 0.7))
	_box(Vector3(2.8, 0.25, -2.45), Vector3(2.0, 0.5, 0.7))
	_sign(Vector3(8.0, 3.0, 1.0), "5  LEDGE WALK\nOnto the ledge by the wall (jump up the steps),\nface the wall, crouch: A / D shuffle, crouch lets go")
	# 6: cover (x = 16): crouch beside the low wall, A / D slide, hold aim to stand up over it
	_box(Vector3(16.0, 0.6, -3.0), Vector3(6.0, 1.2, 0.4))
	_sign(Vector3(16.0, 2.4, 1.0), "6  COVER\nStand at the low wall facing it, press crouch\nA / D slide, hold aim to stand up, crouch leaves")
	# 7: a zipline (x = 24): stand under the line near its start and press jump; jump lets go
	var line := ClimbZipline.new()
	line.end = Vector3(16.0, -0.4, 0.0)
	add_child(line)
	line.position = Vector3(24.0, 2.8, 0.0)
	_box(Vector3(24.0, 1.4, 0.0), Vector3(0.2, 2.8, 0.2))
	_sign(Vector3(24.0, 3.8, 2.0), "7  ZIPLINE\nStand under the line, jump to grab it\nJump lets go early")
	# 8: a pole (x = 44) and a rope (x = 48): hug them with jump, W / S climb, A / D round, jump kicks off
	_pole(Vector3(44.0, 0.0, 0.0), 0.1, 5.0)
	_pole(Vector3(48.0, 0.0, 0.0), 0.03, 5.0)
	_sign(Vector3(46.0, 3.0, 2.0), "8  POLE and ROPE\nJump at them, W / S climb, A / D go round\nJump kicks off")
	# 9: a tall wall with a ledge (x = 56): jump to grab the top edge, shimmy, hop up (jump + direction), pull up (W)
	_box(Vector3(56.0, 2.5, -3.0), Vector3(8.0, 5.0, 2.0))
	_sign(Vector3(56.0, 3.0, 1.0), "9  LEDGE\nJump at the edge to catch it, A / D shimmy,\nW pulls up, jump + direction hops")


func _pole(at: Vector3, radius: float, height: float) -> void:
	var body := StaticBody3D.new()
	body.collision_layer = 1
	var shape := CollisionShape3D.new()
	var cylinder := CylinderShape3D.new()
	cylinder.radius = radius
	cylinder.height = height
	shape.shape = cylinder
	body.add_child(shape)
	var mesh := MeshInstance3D.new()
	var cylinder_mesh := CylinderMesh.new()
	cylinder_mesh.top_radius = radius
	cylinder_mesh.bottom_radius = radius
	cylinder_mesh.height = height
	mesh.mesh = cylinder_mesh
	body.add_child(mesh)
	add_child(body)
	body.position = at + Vector3(0.0, height * 0.5, 0.0)


func _box(at: Vector3, size: Vector3, color := Color(-1.0, 0.0, 0.0)) -> void:
	var body := StaticBody3D.new()
	body.collision_layer = 1
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = size
	shape.shape = box
	body.add_child(shape)
	var mesh := MeshInstance3D.new()
	var box_mesh := BoxMesh.new()
	box_mesh.size = size
	mesh.mesh = box_mesh
	if color.r >= 0.0:
		var material := StandardMaterial3D.new()
		material.albedo_color = color
		material.roughness = 0.95
		mesh.material_override = material
	body.add_child(mesh)
	add_child(body)
	body.position = at


func _sign(at: Vector3, text: String) -> void:
	var label := Label3D.new()
	label.text = text
	label.font_size = 28
	label.pixel_size = 0.008
	label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	label.no_depth_test = true
	label.modulate = Color(1.0, 0.95, 0.6)
	add_child(label)
	label.position = at


func _hud() -> void:
	var layer := CanvasLayer.new()
	add_child(layer)
	var label := Label.new()
	label.text = "CLIMB PLAYGROUND  -  stations west to east: 1 hold wall, 2 rope swing, 3 monkey bars, 4 beam, 5 ledge walk, 6 cover, 7 zipline, 8 pole / rope, 9 ledge.  Esc frees the mouse."
	label.position = Vector2(12.0, 8.0)
	layer.add_child(label)
