class_name EnemyVisual
extends RefCounted
## The enemy's body on screen: a model with an AnimationPlayer, reached through logical clip names
## (idle, walk, run, hit, death, plus whatever an AttackDef names), so the AI never knows which
## animation pack or skeleton is underneath. Missing clips fall back (run -> walk -> idle), and a
## visual with no AnimationPlayer at all still works (the AI just plays nothing).

const FALLBACKS: Dictionary = {
	&"run": [&"walk", &"idle"],
	&"walk": [&"run", &"idle"],
	&"stalk": [&"walk", &"idle"],
	&"hit": [],
	&"death": [],
}

var root: Node3D
var player: AnimationPlayer
var clips: Dictionary = {}  ## logical name -> animation name in `player`
var current: StringName = &""


func setup(model: Node3D, anim_player: AnimationPlayer, clip_map: Dictionary) -> void:
	root = model
	player = anim_player
	clips = clip_map


func resolve(logical: StringName) -> StringName:
	if player == null:
		return &""
	var order: Array = [logical]
	order.append_array(FALLBACKS.get(logical, [&"idle"]))
	for name: StringName in order:
		var animation_name: StringName = clips.get(name, &"")
		if animation_name != &"" and player.has_animation(animation_name):
			return animation_name
	return &""


func has_clip(logical: StringName) -> bool:
	return resolve(logical) != &""


## Seconds the clip lasts at speed 1 (0 if there is none).
func length_of(logical: StringName) -> float:
	var animation_name := resolve(logical)
	return player.get_animation(animation_name).length if animation_name != &"" else 0.0


## Plays `logical` (a looping clip keeps going if it is already the current one). Returns how long
## it lasts at `speed`.
func play(logical: StringName, speed: float = 1.0, blend: float = 0.2) -> float:
	var animation_name := resolve(logical)
	if animation_name == &"":
		return 0.0
	if (
		current == logical
		and player.is_playing()
		and player.get_animation(animation_name).loop_mode != Animation.LOOP_NONE
	):
		player.speed_scale = speed
		return player.get_animation(animation_name).length / maxf(speed, 0.01)
	current = logical
	player.play(animation_name, blend, speed)
	return player.get_animation(animation_name).length / maxf(speed, 0.01)


func stop() -> void:
	if player != null:
		player.pause()
