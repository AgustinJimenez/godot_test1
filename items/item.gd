class_name Item
extends Resource
## Data definition for anything that can sit in the inventory.
## Concrete items live as .tres files in res://items/.

enum Kind { CONSUMABLE, KEY, AMMO, WEAPON, MISC }

@export var id: StringName
@export var display_name: String
@export_multiline var description: String
@export var kind: Kind = Kind.MISC
@export var max_stack: int = 1
@export var icon: Texture2D
## For CONSUMABLE items: HP restored on use (0 = no healing effect).
@export var heal_amount: int = 0

@export_group("World Pickup")
@export var world_scene: PackedScene
@export var world_scale: float = 1.0
@export var world_rotation_degrees := Vector3.ZERO
@export var world_offset := Vector3.ZERO

@export_group("Held Visual")
@export var held_bone: StringName = &"RightHand"
@export var held_scale: float = 1.0
## Carried with both hands (a case, a crate): the left hand holds it from the other side while it is carried.
@export var held_two_handed: bool = false
@export var held_position := Vector3.ZERO
## Where the item is held, in its model's space: a sphere, a capsule or a box (`GripArea`; placed in the editor with `res://tools/grip_area_editor.tscn`). The hand puts its palm on it and the fingers close
## round it (when `GripArea.fingers_close`); the firearm and staff fits put the knuckles on its middle. None: the item has no grip, the hand holds it as the animation does.
@export var grip_area: GripArea
@export var grip_closure := 0.0 ## how far the fingers close on this item, as a share of a fist (0.0 = the fingers close by searching for the item's surface): found with `hand_grab_lab --grab-check` and `CLOSEFIT=<share>`, the largest closure at which the hand's real skin touches the item's real mesh and none of it goes in
@export var grip_hull_inside := true ## the fingers tell inside from outside with a convex hull of the item's mesh: right for a ball, a bar, a stone; off for an item with a hole the fingers go through (a handle), which then uses the stand-in sphere / cylinder for that
@export var held_rotation_degrees := Vector3.ZERO
## How the held model is placed: 0 manual (held_position / held_rotation_degrees as authored), 1 firearm (muzzle (-Z of the model) forward, up up), 2 staff (the model's Z axis down, tilted a little forward).
## For 1 and 2 PlayerBody computes the pose from the skeleton's rest pose, so it fits any rig (the stock one and the Mixamo humans): the middle of the model's `grip_area` goes to the centre of the knuckles.
@export_enum("manual", "firearm", "staff", "palm") var held_fit: int = 0
## held_fit 3 (palm): a handle or a shaft the fingers close round, `grip_area` a capsule or a box: its axis lies across the palm, along the fingers' bend, so they wrap it.
@export var grip_tilt_degrees := 0.0 ## the shaft lies across the palm at this angle to the fingers' bend (about the palm's normal): a bar is held diagonally, from the base of the index finger to the heel of the hand, not across the thumb's pad
## Where the hand carries it: 0 in front of the chest, palm up (a ball), 1 hanging at the side, palm to the body (a case by its handle), 2 in front of the hip, palm to the body, thumb up (a bar or a stick).
@export_enum("chest", "side", "stick") var carry_pose: int = 0

@export_group("Melee Combat")
@export var melee_damage: float = 0.0
## Optional: the weapon as data (damage type, knockback, flinch, noise). When set, a melee
## swing uses it in place of the plain numbers.
@export var weapon_stats: WeaponStats
@export var melee_range: float = 1.35


## The middle of the grip in the model's space (zero without a grip area).
## Where the hand holds the item, model space: the grip area's middle moved by its `hand_shift` along the fingers (what the palm is placed on).
func grip_hand_point() -> Vector3:
	if grip_area == null:
		return grip_point()
	return grip_point() + grip_area.down() * grip_area.hand_shift


func grip_point() -> Vector3:
	return grip_area.center() if grip_area != null else Vector3.ZERO


## The handle's axis in the model's space (unit; zero for a ball or without a grip area).
func grip_axis_dir() -> Vector3:
	return grip_area.axis() if grip_area != null else Vector3.ZERO


## The way the fingers point along the item, model space (unit).
func grip_down_dir() -> Vector3:
	return grip_area.down() if grip_area != null else Vector3.DOWN


## The grip's thickness as the fingers close round it, m (the model's scale in it).
func grip_thickness() -> float:
	return grip_area.thickness() * held_scale if grip_area != null else 0.0


## How far along the handle from its middle the hand may be, m.
func grip_half_len() -> float:
	return grip_area.half_length() * held_scale if grip_area != null else 0.0


## How much farther the palm sits from the grip than its thickness, m.
func grip_palm_room() -> float:
	return grip_area.palm_room if grip_area != null else 0.0


## True when the fingers close on the item round its grip area.
func has_finger_grip() -> bool:
	return grip_area != null and grip_area.fingers_close and grip_area.thickness() > 0.0
