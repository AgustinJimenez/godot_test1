extends Node3D
## Grip lab (`res://tests/manual/weapons/weapons_grip.tscn`, run windowed): the weapon named in $WEAPON (stick | pistol_9mm | machine_gun) is held in the right hand in each of the 24 axis-aligned orientations
## (multiples of 90 degrees about X, Y, Z) with the model's origin at the hand bone; a close camera on the right side crops each, and one contact sheet is saved to $GRIP_OUT
## (default E:/Temp/claude/ikvideo/grip_<weapon>.png). Pick the natural orientation by eye, then tune the position in the item's `held_position`.

const PLAYER := preload("res://actors/player/player.tscn")
const ITEMS := {"stick": preload("res://items/stick.tres"), "wayfarer_staff": preload("res://items/wayfarer_staff.tres"), "pistol_9mm": preload("res://items/pistol_9mm.tres"), "machine_gun": preload("res://items/machine_gun.tres")}
const AMMO := preload("res://items/ammo_9mm.tres")
const CROP := 420

var player: Node
var camera: Camera3D
var _weapon := "pistol_9mm"
var _frame := 0
var _rotations: Array[Vector3] = []
var _positions: Array[Vector3] = [] ## with $GRIP_ROT: the fixed rotation tried at each of these model offsets (in the hand bone's frame) instead of the 24 orientations
var _views: Array[Vector3] = [Vector3(1.0, 0.1, 0.0), Vector3(0.0, 0.1, -1.0), Vector3(0.0, 0.1, 1.0), Vector3(-1.0, 0.1, 0.0), Vector3(0.7, 0.9, 0.0), Vector3(0.0, 0.1, 0.0)] ## $GRIP_USE_ITEM: the item's own held pose seen from the right, the front, behind, the left and above
var _index := -1
var _tiles: Array[Image] = []


func _ready() -> void:
	if OS.get_environment("WEAPON") != "":
		_weapon = OS.get_environment("WEAPON")
	var seen := {}
	for x in 4:
		for y in 4:
			for z in 4:
				var basis := Basis.from_euler(Vector3(deg_to_rad(x * 90.0), deg_to_rad(y * 90.0), deg_to_rad(z * 90.0)))
				var key := "%s" % [(basis * Vector3(1.0, 2.0, 3.0)).snappedf(0.01)]
				if not seen.has(key):
					seen[key] = true
					_rotations.append(Vector3(x * 90.0, y * 90.0, z * 90.0))
	if OS.get_environment("GRIP_USE_ITEM") != "":
		_rotations.clear()
		for view in 5:
			_rotations.append(Vector3.ZERO)
	if OS.get_environment("GRIP_ROT") != "":
		var parts := OS.get_environment("GRIP_ROT").split(",")
		_rotations.clear()
		for dx: float in [-0.06, 0.0, 0.06]:
			for dy: float in [0.0, 0.06, 0.12]:
				for dz: float in [-0.04, 0.04]:
					_rotations.append(Vector3(float(parts[0]), float(parts[1]), float(parts[2])))
					_positions.append(Vector3(dx, dy, dz))
	var ground := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = Vector3(20.0, 1.0, 20.0)
	shape.shape = box
	shape.position = Vector3(0.0, -0.5, 0.0)
	ground.add_child(shape)
	add_child(ground)
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-40.0, 30.0, 0.0)
	add_child(light)
	var environment := WorldEnvironment.new()
	environment.environment = Environment.new()
	environment.environment.background_mode = Environment.BG_COLOR
	environment.environment.background_color = Color(0.2, 0.22, 0.26)
	environment.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.environment.ambient_light_color = Color(0.7, 0.7, 0.75)
	add_child(environment)
	player = PLAYER.instantiate()
	add_child(player)
	player.global_position = Vector3(0.0, 0.05, 0.0)
	camera = Camera3D.new()
	camera.fov = 30.0
	add_child(camera)


func _physics_process(_delta: float) -> void:
	_frame += 1
	var model: Node3D = player.body._equipped_model if player.body != null else null
	if _frame == 40:
		var inventory: Inventory = player.get_node("Inventory")
		inventory.add_item(ITEMS[_weapon], 1)
		inventory.add_item(AMMO, 45)
		if not player.is_item_equipped(ITEMS[_weapon]):
			player.toggle_equip_item(ITEMS[_weapon])
		return
	if _frame < 60:
		return
	if model == null:
		print("GRIP_ERROR no held model for ", _weapon)
		get_tree().quit(1)
		return
	var hand: Vector3 = model.get_parent().global_position # (the bone attachment: the hand)
	var dist := float(OS.get_environment("GRIP_DIST")) if OS.get_environment("GRIP_DIST") != "" else 2.0
	var view := Vector3(1.0, 0.05, 0.0) if OS.get_environment("GRIP_USE_ITEM") == "" else _views[clampi(maxi(_index, 0), 0, _views.size() - 1)]
	camera.global_position = hand + view.normalized() * dist
	camera.look_at(hand)
	camera.make_current()
	if OS.get_environment("GRIP_FIT") != "" and _frame == 61:
		_fit(model)
	if _frame % 4 == 0:
		if _index >= 0:
			var image := get_viewport().get_texture().get_image()
			var centre := camera.unproject_position(hand)
			var rect := Rect2i(int(centre.x) - CROP / 2, int(centre.y) - CROP / 2, CROP, CROP).intersection(Rect2i(Vector2i.ZERO, image.get_size()))
			var tile := Image.create(CROP, CROP, false, image.get_format())
			tile.blit_rect(image, rect, Vector2i.ZERO)
			_tiles.append(tile)
		_index += 1
		if _index >= _rotations.size():
			_save()
			return
		if OS.get_environment("GRIP_USE_ITEM") == "":
			model.position = _positions[_index] if not _positions.is_empty() else Vector3.ZERO
		if OS.get_environment("GRIP_USE_ITEM") == "":
			model.rotation_degrees = _rotations[_index]


func _save() -> void:
	var cols := 6
	var rows := int(ceil(float(_tiles.size()) / cols))
	var sheet := Image.create(cols * CROP, rows * CROP, false, _tiles[0].get_format())
	for i in _tiles.size():
		sheet.blit_rect(_tiles[i], Rect2i(0, 0, CROP, CROP), Vector2i((i % cols) * CROP, (i / cols) * CROP))
		print("GRIP_TILE ", i, " rotation ", _rotations[i], " position ", _positions[i] if not _positions.is_empty() else Vector3.ZERO)
	var out := OS.get_environment("GRIP_OUT") if OS.get_environment("GRIP_OUT") != "" else "E:/Temp/claude/ikvideo/grip_%s.png" % _weapon
	sheet.save_png(out)
	print("GRIP_SHEET ", out)
	get_tree().quit()


## Where each weapon's grip is in the model's own space (Godot axes: up +y, muzzle towards -z) and the orientation it is held with: the held position that puts the grip at the knuckles is computed from them.
const GRIPS := {
	"pistol_9mm": {"point": Vector3(0.0, -0.024, 0.044), "rotation": Vector3(0.0, 180.0, 180.0)},
	"machine_gun": {"point": Vector3(0.0, -0.12, 0.106), "rotation": Vector3(0.0, 180.0, 180.0)},
	"stick": {"point": Vector3(0.0, 0.0, 0.28), "rotation": Vector3(90.0, 0.0, 0.0)},
	"wayfarer_staff": {"point": Vector3(0.0, 0.0, 0.0), "rotation": Vector3(90.0, 0.0, 0.0)},
}


## `$GRIP_FIT=1`: prints (and applies) the held_position that puts the weapon's grip point at the centre of the right hand's knuckles, for the rotation in GRIPS.
func _fit(model: Node3D) -> void:
	var skeleton: Skeleton3D = player.body.skeleton
	var attachment := model.get_parent() as Node3D
	var knuckles := Vector3.ZERO
	var count := 0
	for bone in skeleton.get_bone_count():
		var bone_name := skeleton.get_bone_name(bone).to_lower()
		if bone_name.contains("right") and (bone_name.ends_with("index1") or bone_name.ends_with("middle1") or bone_name.ends_with("ring1") or bone_name.ends_with("pinky1")) \
				or bone_name in ["index_01_r", "middle_01_r", "ring_01_r", "pinky_01_r"]:
			knuckles += skeleton.global_transform * skeleton.get_bone_global_pose(bone).origin
			count += 1
	if count == 0:
		print("GRIP_ERROR no knuckle bones")
		return
	knuckles /= float(count)
	var local_knuckles := attachment.global_transform.affine_inverse() * knuckles
	local_knuckles += local_knuckles.normalized() * 0.03 # (a little towards the fingers: the handle goes through the curled fingers)
	var grip: Dictionary = GRIPS[_weapon]
	var basis := Basis.from_euler(Vector3(deg_to_rad((grip["rotation"] as Vector3).x), deg_to_rad((grip["rotation"] as Vector3).y), deg_to_rad((grip["rotation"] as Vector3).z)))
	var position: Vector3 = local_knuckles - basis * (grip["point"] as Vector3)
	model.rotation_degrees = grip["rotation"]
	model.position = position
	print("GRIP_FIT ", _weapon, " held_rotation_degrees = Vector3", grip["rotation"], "  held_position = Vector3", position.snappedf(0.005), " (", count, " knuckle bones)")
