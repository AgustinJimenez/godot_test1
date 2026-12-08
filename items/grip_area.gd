@tool
class_name GripArea
extends Resource
## Where an item is held: a sphere (a ball, a stone), a capsule (a bar, a handle, a shaft) or a box (a pistol's grip, a case's handle that is flat) in the item model's own space (the space of the model
## the item draws, before `Item.held_scale`). Local Y of `transform` is the handle's axis (the line the fingers close round), local Z points along the fingers (the way the item hangs from the hand).
## Place it in the editor with `res://tools/grip_area_editor.tscn`: the item's model with this area as a shape to drag.

enum Kind { SPHERE, CAPSULE, BOX }

@export var kind: Kind = Kind.CAPSULE
@export var transform := Transform3D.IDENTITY ## in the model's space: origin the middle of the grip, basis Y the handle's axis, basis Z along the fingers
@export var radius := 0.02 ## m in model units: a sphere's or a capsule's radius
@export var height := 0.12 ## m in model units: a capsule's whole length, its round ends included (as `CapsuleShape3D.height`)
@export var size := Vector3(0.03, 0.1, 0.03) ## m in model units: a box's size (y along the handle, z along the fingers)
@export var touch_reach := 0.006 ## m: how far round the area the hand's touches of the item still belong to the grip (a case's top under its handle, where the fingertips rest: more)
@export var palm_room := 0.0 ## m: how much farther the palm sits from the area than its thickness says (a handle with ridges or rings thicker than the area where the palm lies)
@export var hand_shift := 0.0 ## m in model units: where the hand holds, moved this far from the middle of the area the way the fingers point (negative: the handle sits nearer the palm); the area stays on the handle
@export var fingers_close := true ## the fingers close on the item round this area (off: the area says where the hand is, the fingers keep the animation's pose)


## The middle of the grip, model space.
func center() -> Vector3:
	return transform.origin


## The handle's axis, model space (unit); zero for a sphere.
func axis() -> Vector3:
	return Vector3.ZERO if kind == Kind.SPHERE else transform.basis.y.normalized()


## The way the fingers point along the item, model space (unit).
func down() -> Vector3:
	return transform.basis.z.normalized()


## How thick the grip is: the radius the fingers close round, model units (a box: the mean of its half width and half depth).
func thickness() -> float:
	if kind == Kind.BOX:
		return (size.x + size.z) * 0.25
	return radius


## How far along the axis from the middle the hand may be, model units (0 for a sphere).
func half_length() -> float:
	match kind:
		Kind.CAPSULE:
			return maxf(height * 0.5 - radius, 0.0)
		Kind.BOX:
			return size.y * 0.5
	return 0.0


## How far a point (model space) is outside the area, model units (negative inside).
func distance(point: Vector3) -> float:
	var local := transform.affine_inverse() * point
	match kind:
		Kind.SPHERE:
			return local.length() - radius
		Kind.CAPSULE:
			var along := clampf(local.y, -half_length(), half_length())
			return local.distance_to(Vector3(0.0, along, 0.0)) - radius
	var q := local.abs() - size * 0.5
	return Vector3(maxf(q.x, 0.0), maxf(q.y, 0.0), maxf(q.z, 0.0)).length() + minf(maxf(q.x, maxf(q.y, q.z)), 0.0)


## The area as a Godot shape (for the editor and the labs' drawing).
func to_shape() -> Shape3D:
	match kind:
		Kind.SPHERE:
			var sphere := SphereShape3D.new()
			sphere.radius = radius
			return sphere
		Kind.BOX:
			var box := BoxShape3D.new()
			box.size = size
			return box
	var capsule := CapsuleShape3D.new()
	capsule.radius = radius
	capsule.height = maxf(height, radius * 2.0)
	return capsule


## Takes kind and sizes from a Godot shape (the editor's).
func from_shape(shape: Shape3D) -> void:
	if shape is SphereShape3D:
		kind = Kind.SPHERE
		radius = (shape as SphereShape3D).radius
	elif shape is BoxShape3D:
		kind = Kind.BOX
		size = (shape as BoxShape3D).size
	elif shape is CapsuleShape3D:
		kind = Kind.CAPSULE
		radius = (shape as CapsuleShape3D).radius
		height = (shape as CapsuleShape3D).height
