extends Node3D
## Weapons check (`res://tests/manual/weapons/weapons_check.tscn`): the stick, the pistol and the machine gun, through the real Player: equipping (one at a time), reloading from the shared 9mm ammo,
## a semi-automatic pistol (one shot per press), an automatic machine gun (many shots while the trigger is held), the hit damage of each and the stick's melee damage.
## Run: godot --headless --fixed-fps 60 --quit-after 1800 --path . res://tests/manual/weapons/weapons_check.tscn   -> WEAPONS_RESULT PASS / FAIL

const PLAYER := preload("res://actors/player/player.tscn")
const PISTOL := preload("res://items/pistol_9mm.tres")
const MACHINE_GUN := preload("res://items/machine_gun.tres")
const STICK := preload("res://items/stick.tres")
const STAFF := preload("res://items/wayfarer_staff.tres")
const AMMO := preload("res://items/ammo_9mm.tres")

var player: Node
var far_target: StaticBody3D
var near_target: StaticBody3D
var _frame := 0
var _step := 0
var _wait := 0
var _problems: PackedStringArray = []
var _before := {}


func _ready() -> void:
	var ground := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(60.0, 1.0, 60.0)
	shape.shape = box
	shape.position = Vector3(0.0, -0.5, 0.0)
	ground.add_child(shape)
	add_child(ground)
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 30.0, 0.0)
	add_child(light)
	far_target = _target(Vector3(0.0, 0.0, -8.0))
	near_target = _target(Vector3(0.0, 0.0, -1.55))
	player = PLAYER.instantiate()
	add_child(player)
	player.global_position = Vector3(0.0, 0.05, 0.0)


func _target(p_position: Vector3) -> StaticBody3D:
	var body := StaticBody3D.new()
	body.collision_layer = 4 # the layer the weapons hit (damageable actors)
	var shape := CollisionShape3D.new()
	var capsule := CapsuleShape3D.new()
	capsule.radius = 0.4
	capsule.height = 1.8
	shape.shape = capsule
	shape.position = Vector3(0.0, 0.9, 0.0)
	body.add_child(shape)
	var health := Health.new()
	health.name = "Health"
	health.max_health = 100000.0
	body.add_child(health)
	body.position = p_position
	add_child(body)
	return body


func _health(p_target: StaticBody3D) -> float:
	return (p_target.get_node("Health") as Health).current


func _press(p_action: StringName, p_pressed: bool) -> void:
	var event := InputEventAction.new()
	event.action = p_action
	event.pressed = p_pressed
	Input.parse_input_event(event)


func _check(p_ok: bool, p_what: String) -> void:
	if not p_ok:
		_problems.append(p_what)
		print("WEAPONS_PROBLEM ", p_what)


## A script of waits and actions, one step per call; `_wait` frames pass between the steps.
func _physics_process(_delta: float) -> void:
	_frame += 1
	if _wait > 0:
		_wait -= 1
		return
	match _step:
		0: # settle, then give the items
			if _frame < 40:
				return
			_aim_target(far_target, 3.0) # (the shots and the stick follow the first-person camera, which the head bone drives: the target goes where it looks)
			var inventory: Inventory = player.get_node("Inventory")
			inventory.add_item(PISTOL, 1)
			inventory.add_item(MACHINE_GUN, 1)
			inventory.add_item(STICK, 1)
			inventory.add_item(STAFF, 1)
			inventory.add_item(AMMO, 45)
			_check(inventory.count_of(AMMO) == 45, "45 rounds in the inventory, found %d" % inventory.count_of(AMMO))
		1: # the pistol: equip, only it (and let the pitch settle)
			if not player.is_item_equipped(PISTOL): # (it auto-equips when it is the first weapon in the inventory)
				player.toggle_equip_item(PISTOL)
			_check(player.is_item_equipped(PISTOL), "the pistol did not equip")
			_check(player.weapon.equipped and not player.machine_gun.equipped, "the pistol rig is not the only firearm out")
			_press(&"reload", true)
			_wait = 3
		2:
			_press(&"reload", false)
			_wait = 100 # the reload takes 1.4 s
		3:
			_check(player.weapon.magazine == player.weapon.magazine_size, "the pistol did not reload (magazine %d)" % player.weapon.magazine)
			_aim_target(far_target, 3.0)
			_before["pistol_mag"] = player.weapon.magazine
			_before["far"] = _health(far_target)
			_press(&"fire", true) # one press, held for a while: a semi-automatic pistol fires once
			_wait = 30
		4:
			_press(&"fire", false)
			var fired: int = int(_before["pistol_mag"]) - player.weapon.magazine
			_check(fired == 1, "the pistol fired %d shots for one press" % fired)
			var damage := float(_before["far"]) - _health(far_target)
			_check(is_equal_approx(damage, player.weapon.damage), "the pistol hit for %.1f, its damage is %.1f" % [damage, player.weapon.damage])
			_wait = 30
		5: # the machine gun: equip, only it, reload, hold the trigger
			_check(player.toggle_equip_item(MACHINE_GUN), "the machine gun did not equip")
			_check(player.machine_gun.equipped and not player.weapon.equipped, "the machine gun rig is not the only firearm out")
			_press(&"reload", true)
			_wait = 3
		6:
			_press(&"reload", false)
			_wait = 170 # the reload takes about 2 s
		7:
			_check(player.machine_gun.magazine == player.machine_gun.magazine_size, "the machine gun did not reload (magazine %d)" % player.machine_gun.magazine)
			_aim_target(far_target, 3.0)
			_before["mg_mag"] = player.machine_gun.magazine
			_before["far"] = _health(far_target)
			_press(&"fire", true)
			_wait = 40 # held for 40 frames
		8:
			_press(&"fire", false)
			var shots: int = int(_before["mg_mag"]) - player.machine_gun.magazine
			_check(shots >= 5 and shots <= 12, "the machine gun fired %d shots in 40 frames (automatic: 5 to 12 expected)" % shots)
			var total := float(_before["far"]) - _health(far_target)
			_check(is_equal_approx(total, float(shots) * player.machine_gun.damage), "the machine gun did %.1f damage for %d shots of %.1f" % [total, shots, player.machine_gun.damage])
			_wait = 20
		9: # the stick: equip, no firearm out, one melee hit on the near target
			_check(player.toggle_equip_item(STICK), "the stick did not equip")
			_check(not player.weapon.equipped and not player.machine_gun.equipped, "a firearm is still out with the stick equipped")
			_aim_target(near_target, 1.2)
			_before["near"] = _health(near_target)
			_press(&"melee", true)
			_wait = 3
		10:
			_press(&"melee", false)
			_wait = 120
		11:
			var hit := float(_before["near"]) - _health(near_target)
			_check(is_equal_approx(hit, STICK.melee_damage), "the stick hit for %.1f, its damage is %.1f" % [hit, STICK.melee_damage])
			_wait = 20
		12: # the wayfarer's staff: swap to it, and its longer reach lands a hit at 1.9 m (past the stick's 1.6)
			_check(player.toggle_equip_item(STAFF), "the staff did not equip")
			_aim_target(near_target, 1.9)
			_before["near"] = _health(near_target)
			_press(&"melee", true)
			_wait = 3
		13:
			_press(&"melee", false)
			_wait = 120
		14:
			var staff_hit := float(_before["near"]) - _health(near_target)
			_check(is_equal_approx(staff_hit, STAFF.melee_damage), "the staff hit for %.1f, its damage is %.1f" % [staff_hit, STAFF.melee_damage])
			_finish()
	_step += 1


func _finish() -> void:
	print("WEAPONS_RESULT %s %s" % ["PASS" if _problems.is_empty() else "FAIL", "; ".join(_problems)])
	get_tree().quit(0 if _problems.is_empty() else 1)


## Puts ONE target on the camera's forward ray, `p_distance` m ahead (its centre at the ray's height), the other far away (they would shield each other).
func _aim_target(p_target: StaticBody3D, p_distance: float) -> void:
	var cam: Camera3D = player.camera
	var forward := -cam.global_transform.basis.z
	far_target.global_position = Vector3(100.0, 0.0, 100.0)
	near_target.global_position = Vector3(100.0, 0.0, 100.0)
	p_target.global_position = cam.global_position + forward * p_distance - Vector3(0.0, 0.9, 0.0)
