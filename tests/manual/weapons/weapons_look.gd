extends Node3D
## Weapons look (`res://tests/manual/weapons/weapons_look.tscn`): equips the stick, the pistol and the machine gun one after the other and saves screenshots to $WEAPONS_SHOTS (default E:/Temp/claude/ikvideo):
## the pickups on the floor, the model in the character's hand (third person, close, from the right) and the first-person view at the hip and aiming. Run it windowed (not headless).

const PLAYER := preload("res://actors/player/player.tscn")
const PICKUP := preload("res://levels/props/item_pickup.tscn")
const STICK := preload("res://items/stick.tres")
const PISTOL := preload("res://items/pistol_9mm.tres")
const MACHINE_GUN := preload("res://items/machine_gun.tres")
const AMMO := preload("res://items/ammo_9mm.tres")

var player: Node
var _frame := 0
var _step := 0
var _wait := 0
var _out := ""
var _pickup_camera: Camera3D


func _ready() -> void:
	_out = OS.get_environment("WEAPONS_SHOTS") if OS.get_environment("WEAPONS_SHOTS") != "" else "E:/Temp/claude/ikvideo"
	var ground := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(60.0, 1.0, 60.0)
	shape.shape = box
	shape.position = Vector3(0.0, -0.5, 0.0)
	ground.add_child(shape)
	add_child(ground)
	var floor_mesh := MeshInstance3D.new()
	var floor_box := BoxMesh.new()
	floor_box.size = Vector3(60.0, 1.0, 60.0)
	floor_mesh.mesh = floor_box
	var floor_material := StandardMaterial3D.new()
	floor_material.albedo_color = Color(0.3, 0.32, 0.3)
	floor_mesh.material_override = floor_material
	floor_mesh.position = Vector3(0.0, -0.5, 0.0)
	add_child(floor_mesh)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-55.0, 35.0, 0.0)
	sun.light_energy = 0.9
	add_child(sun)
	var environment := WorldEnvironment.new()
	environment.environment = Environment.new()
	environment.environment.background_mode = Environment.BG_COLOR
	environment.environment.background_color = Color(0.12, 0.14, 0.18)
	environment.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.environment.ambient_light_color = Color(0.6, 0.62, 0.68)
	environment.environment.ambient_light_energy = 0.6
	add_child(environment)
	var items := [STICK, PISTOL, MACHINE_GUN, AMMO]
	for index in items.size(): # the pickups, in a row at z = -3.2
		var pickup := PICKUP.instantiate()
		pickup.item = items[index]
		pickup.position = Vector3(-0.9 + index * 0.6, 0.03, -3.2)
		add_child(pickup)
	player = PLAYER.instantiate()
	add_child(player)
	player.global_position = Vector3(0.0, 0.05, 0.0)
	_pickup_camera = Camera3D.new()
	_pickup_camera.fov = 45.0
	add_child(_pickup_camera)
	_pickup_camera.position = Vector3(0.0, 0.55, -2.55)
	_pickup_camera.look_at(Vector3(0.0, 0.0, -3.2))


func _shot(p_name: String) -> void:
	var image := get_viewport().get_texture().get_image()
	image.save_png("%s/weapons_%s.png" % [_out, p_name])
	print("WEAPONS_SHOT ", p_name)


func _equip(p_item: Item) -> void:
	if not player.is_item_equipped(p_item):
		player.toggle_equip_item(p_item)


func _toggle_camera() -> void:
	for pressed: bool in [true, false]:
		var event := InputEventAction.new()
		event.action = &"debug_camera"
		event.pressed = pressed
		Input.parse_input_event(event)


func _physics_process(_delta: float) -> void:
	_frame += 1
	if _wait > 0:
		_wait -= 1
		return
	match _step:
		0:
			if _frame < 40:
				return
			var inventory: Inventory = player.get_node("Inventory")
			for item: Item in [PISTOL, MACHINE_GUN, STICK]:
				inventory.add_item(item, 1)
			inventory.add_item(AMMO, 45)
			_pickup_camera.current = true
			_wait = 20
		1:
			_shot("pickups")
			player.camera.current = false
			player.debug_cam.make_current()
			player.third_person_arm.spring_length = 1.7
			player._look_yaw = -1.3 # the head (and the third-person camera on its arm) turn to the right: the right hand is seen
			_equip(STICK)
			_wait = 40
		2:
			_shot("hand_stick")
			_equip(STICK)
			_equip(PISTOL)
			_wait = 40
		3:
			_shot("hand_pistol")
			_equip(PISTOL)
			_equip(MACHINE_GUN)
			_wait = 40
		4:
			_shot("hand_machine_gun")
			player._look_yaw = 0.0
			_toggle_camera() # first person
			_equip(MACHINE_GUN)
			_equip(PISTOL)
			_wait = 40
		5:
			_shot("fp_pistol_hip")
			Input.action_press(&"aim")
			_wait = 40
		6:
			_shot("fp_pistol_aim")
			_equip(PISTOL)
			_equip(MACHINE_GUN)
			_wait = 40
		7:
			_shot("fp_machine_gun_aim")
			Input.action_release(&"aim")
			_wait = 40
		8:
			_shot("fp_machine_gun_hip")
			get_tree().quit()
	_step += 1
