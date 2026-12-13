class_name ClimbCourse
extends Node3D
## The climb course (task 109): every traversal the climb has, in a row from west to east with a sign at each, on its own floor with a pool: place the node anywhere (its stations are in its own coordinates; the
## pool's water uses the node's place). `stations` lists them for teleports. Built by the general playground (tests/manual/playground/general_playground.tscn).

var pool: ClimbPlaygroundPool
## Where each station is to be visited from: [label, position in the course (the player stands 6 m south of the station's line, z = 6, looking north)].
var stations: Array = [
	["1  Wall of holds", Vector3(-24.0, 0.05, 6.0)],
	["2  Rope swing", Vector3(-16.0, 0.05, 6.0)],
	["3  Monkey bars", Vector3(-6.0, 0.05, 6.0)],
	["4  Beam", Vector3(0.0, 0.05, 7.0)],
	["5  Ledge walk", Vector3(8.0, 0.05, 6.0)],
	["6  Cover", Vector3(17.0, 0.05, 6.0)],
	["7  Zipline", Vector3(24.0, 0.05, 6.0)],
	["8  Pole and rope", Vector3(46.0, 0.05, 6.0)],
	["9  Tall ledge", Vector3(56.0, 0.05, 6.0)],
	["10 Pool and tower", Vector3(66.0, 0.05, 14.0)],
]


func _ready() -> void:
	_floor_and_pool()
	_stations()


## The player that swims in the pool.
func attach_player(player: Player) -> void:
	pool.target = player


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
	bars.position = Vector3(-10.0, 2.75, 0.0)
	_box(Vector3(-10.0, 1.4, 0.0), Vector3(0.2, 2.8, 0.2))
	_box(Vector3(-2.0, 1.4, 0.0), Vector3(0.2, 2.8, 0.2))
	_sign(Vector3(-6.0, 3.4, 2.0), "3  MONKEY BARS\nStand under the bar, jump to grab\nW / S along it, jump lets go, crouch drops")
	# 4: a beam (x = 0): steps up (jump), a 1 m platform, an 8 m beam 0.3 m wide, a far platform. Push sideways: a short push is caught, a held one falls. Walk back (S) on the beam: it pivots.
	_box(Vector3(0.0, 0.25, 1.1), Vector3(3.0, 0.5, 1.4))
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
	_box(Vector3(17.0, 0.6, -3.0), Vector3(4.0, 1.2, 0.4))
	_sign(Vector3(17.0, 2.4, 1.0), "6  COVER\nStand at the low wall facing it, press crouch\nA / D slide, hold aim to stand up, crouch leaves")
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
	# 10: a pool (x = 62 .. 78): a diving tower to jump from (grab its edge: 2.5 m), a 16 x 16 m basin 3 m deep. In the water: jump rises, crouch dives, the swim clips play.
	_box(Vector3(60.5, 1.25, 0.0), Vector3(3.0, 2.5, 3.0)) # (x 59 .. 62: its edge is the pool's edge)
	for step in 7: # (steps out of the pool, 0.375 m a step (the player steps up 0.4 at most), the top one 0.375 m under the deck, 3 m wide)
		var top := -0.375 * float(step + 1)
		_box(Vector3(62.25 + 0.5 * float(step), (-3.0 + top) * 0.5, 0.0), Vector3(0.5, top + 3.0, 3.0), Color(0.6, 0.66, 0.72))
	_sign(Vector3(70.0, 3.2, 10.0), "10  POOL\nSwim: walk in (over 1 m deep you float), jump rises, crouch dives\nDive: catch the tower's edge (jump at it), walk off it into the water")
	# 9: a tall wall with a ledge (x = 56): jump to grab the top edge, shimmy, hop up (jump + direction), pull up (W)
	_box(Vector3(56.0, 1.5, -3.0), Vector3(8.0, 3.0, 2.0)) # (3 m: the climb catches an edge up to 3.2 m above the feet)
	_sign(Vector3(56.0, 3.0, 1.0), "9  LEDGE\nJump at the edge to catch it, A / D shimmy,\nW pulls up, jump + direction hops")


## The floor, 4 m thick, with a hole 16 x 16 m and 3 m deep at x 62..78 for the pool, and the pool's swimming (the water stands at y = -0.3).
func _floor_and_pool() -> void:
	_box(Vector3(-2.0, -2.0, 25.0), Vector3(128.0, 4.0, 110.0)) # x -66 .. 62, z -30 .. 80 (the ledge course stands at z 19..44)
	_box(Vector3(70.0, -2.0, -19.0), Vector3(16.0, 4.0, 22.0)) # north of the pool
	_box(Vector3(70.0, -2.0, 44.0), Vector3(16.0, 4.0, 72.0)) # south of it, z 8 .. 80
	_box(Vector3(82.0, -2.0, 25.0), Vector3(8.0, 4.0, 110.0)) # east of it
	_box(Vector3(70.0, -3.2, 0.0), Vector3(16.0, 0.4, 16.0), Color(0.55, 0.62, 0.7)) # the pool's floor, its top at y = -3
	var water := MeshInstance3D.new()
	var water_mesh := BoxMesh.new()
	water_mesh.size = Vector3(16.0, 2.7, 16.0)
	water.mesh = water_mesh
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.15, 0.45, 0.75, 0.4)
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	water.material_override = material
	add_child(water)
	water.position = Vector3(70.0, -1.65, 0.0)
	pool = ClimbPlaygroundPool.new()
	add_child(pool)
	pool.surface = global_position.y - 0.3
	pool.area = Rect2(global_position.x + 62.0, global_position.z - 8.0, 16.0, 16.0) # (world coordinates: the course may stand anywhere)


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
