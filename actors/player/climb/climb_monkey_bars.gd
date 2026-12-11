class_name ClimbMonkeyBars
extends ClimbZipline
## Monkey bars (task 109): a bar overhead from this node to `end` (an offset, normally level), drawn as a thin cylinder. The climb takes hold of it with the action key under it (group `monkey_bars`) and
## the forward / back keys move the body along it hand over hand; the action key lets go forward, crouch drops. The same node as a zipline, with its own group.


func _init() -> void:
	group = &"monkey_bars"
	end = Vector3(6.0, 0.0, 0.0)
	thickness = 0.03
