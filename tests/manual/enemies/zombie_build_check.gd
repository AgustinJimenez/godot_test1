extends SceneTree
## godot --headless --path . -s tests/manual/enemies/zombie_build_check.gd : builds a zombie body
## and lists what it got.


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	var t0 := Time.get_ticks_msec()
	var body := ZombieAppearance.build_variant(1000)
	print("ZOMBIE_BUILD built in ms ", Time.get_ticks_msec() - t0, " null=", body == null)
	if body == null:
		quit(1)
		return
	root.add_child(body)
	var player := body.find_child("AnimationPlayer", true, false) as AnimationPlayer
	print("ZOMBIE_BUILD clips ", player.get_animation_list() if player else "no player")
	var skeleton := body.find_child("Skeleton3D", true, false) as Skeleton3D
	print("ZOMBIE_BUILD bones ", skeleton.get_bone_count())
	var t1 := Time.get_ticks_msec()
	var copy := ZombieAppearance.create(1)
	print("ZOMBIE_BUILD copy ms ", Time.get_ticks_msec() - t1)
	quit(0)
