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
## Radius (m) of the round thing the fingers close round when it is carried (an apple 0.042); 0: no finger grip (the fingers keep the animation's pose). The centre is `held_position` in the hand bone's frame.
@export var grip_radius: float = 0.0
@export var grip_closure := 0.0 ## how far the fingers close on this item, as a share of a fist (0.0 = the fingers close by searching for the item's surface): found with `hand_grab_lab --grab-check` and `CLOSEFIT=<share>`, the largest closure at which the hand's real skin touches the item's real mesh and none of it goes in
@export var grip_hull_inside := true ## the fingers tell inside from outside with a convex hull of the item's mesh: right for a ball, a bar, a stone; off for an item with a hole the fingers go through (a handle), which then uses the stand-in sphere / cylinder for that
@export var held_rotation_degrees := Vector3.ZERO
## How the held model is placed: 0 manual (held_position / held_rotation_degrees as authored), 1 firearm (muzzle (-Z of the model) forward, up up), 2 staff (the model's Z axis down, tilted a little forward).
## For 1 and 2 PlayerBody computes the pose from the skeleton's rest pose, so it fits any rig (the stock one and the Mixamo humans): the model's `held_grip_point` goes to the centre of the knuckles.
@export_enum("manual", "firearm", "staff", "palm") var held_fit: int = 0
@export var held_grip_point := Vector3.ZERO ## the grip in the model's own space (up +y, muzzle towards -z)
## held_fit 3 (palm): a handle or a shaft the fingers close round. `grip_axis` is its direction in the model (a bar's long axis, a case handle's width), `grip_down` the model direction that points along
## the fingers (the case hangs that way), `grip_half_length` how far along the axis the hand may be. The grip is `held_grip_point` on that axis, across the palm; `grip_radius` is its thickness.
@export var grip_axis := Vector3.ZERO
@export var grip_down := Vector3.DOWN
@export var grip_half_length := 0.0
@export var grip_tilt_degrees := 0.0 ## the shaft lies across the palm at this angle to the fingers' bend (about the palm's normal): a bar is held diagonally, from the base of the index finger to the heel of the hand, not across the thumb's pad
## Where the hand carries it: 0 in front of the chest, palm up (a ball), 1 hanging at the side, palm to the body (a case by its handle), 2 in front of the hip, palm to the body, thumb up (a bar or a stick).
@export_enum("chest", "side", "stick") var carry_pose: int = 0

@export_group("Melee Combat")
@export var melee_damage: float = 0.0
## Optional: the weapon as data (damage type, knockback, flinch, noise). When set, a melee
## swing uses it in place of the plain numbers.
@export var weapon_stats: WeaponStats
@export var melee_range: float = 1.35
