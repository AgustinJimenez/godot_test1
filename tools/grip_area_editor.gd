@tool
extends Node3D
## Places an item's grip area in the editor: open `res://tools/grip_area_editor.tscn`, set `item` in the inspector, and the item's model appears with its grip area as the `GripArea` shape. Select
## `GripArea` in the scene tree and move, turn and resize it with the editor's handles (its shape can be a sphere, a capsule or a box: change it in the inspector). The capsule's and the box's long axis (local Y)
## is the handle the fingers close round; local Z (blue) points along the fingers. Press "Save grip area to item" to write it into the item's .tres. The model is drawn at its own scale (the area is in its units).

@export var item: Item:
	set(value):
		item = value
		if is_inside_tree():
			_load_item()

@export_tool_button("Save grip area to item") var save_button := _save
@export_tool_button("Reload from item") var reload_button := _load_item

var _model: Node3D


func _ready() -> void:
	_load_item()


func _load_item() -> void:
	if _model != null and is_instance_valid(_model):
		_model.queue_free()
		_model = null
	var area_node := _area_node()
	if item == null:
		return
	if item.world_scene != null:
		_model = item.world_scene.instantiate() as Node3D
		add_child(_model) # (no owner: shown, not saved in this scene)
	var area: GripArea = item.grip_area if item.grip_area != null else GripArea.new()
	area_node.transform = area.transform
	area_node.shape = area.to_shape()


func _area_node() -> CollisionShape3D:
	var node := get_node_or_null(^"GripArea") as CollisionShape3D
	if node == null:
		node = CollisionShape3D.new()
		node.name = "GripArea"
		add_child(node)
		if Engine.is_editor_hint() and get_tree() != null and get_tree().edited_scene_root != null:
			node.owner = get_tree().edited_scene_root # (in the scene tree, so it can be selected and dragged)
	node.debug_color = Color(0.1, 0.9, 0.3, 0.5)
	return node


func _save() -> void:
	if item == null:
		push_warning("grip area editor: no item")
		return
	var area_node := _area_node()
	var area: GripArea = item.grip_area if item.grip_area != null else GripArea.new()
	var node_basis := area_node.transform.basis
	var node_scale := node_basis.get_scale()
	area.transform = Transform3D(node_basis.orthonormalized(), area_node.transform.origin) # (a scaled node: the scale goes into the shape's sizes, the transform keeps only where and which way)
	var shape := area_node.shape.duplicate() as Shape3D
	if shape is SphereShape3D:
		(shape as SphereShape3D).radius *= maxf(node_scale.x, maxf(node_scale.y, node_scale.z))
	elif shape is CapsuleShape3D:
		(shape as CapsuleShape3D).radius *= maxf(node_scale.x, node_scale.z)
		(shape as CapsuleShape3D).height *= node_scale.y
	elif shape is BoxShape3D:
		(shape as BoxShape3D).size *= node_scale
	area.from_shape(shape)
	item.grip_area = area
	var error := ResourceSaver.save(item, item.resource_path)
	print("grip area editor: saved %s (%s)" % [item.resource_path, error_string(error)])
