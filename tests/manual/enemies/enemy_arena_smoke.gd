extends SceneTree


## Loads the playable arena and lets it run for a while: godot --headless --path . -s
## tests/manual/enemies/enemy_arena_smoke.gd -> ARENA_SMOKE PASS
func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	var arena := (load("res://levels/enemy_arena.tscn") as PackedScene).instantiate()
	root.add_child(arena)
	for _i in 600:
		await physics_frame
	var enemies := get_nodes_in_group(&"enemies")
	var kinds := {}
	for e: Node in enemies:
		kinds[(e as Enemy).def.id] = kinds.get((e as Enemy).def.id, 0) + 1
	print("ARENA_SMOKE enemies ", enemies.size(), " ", kinds)
	print("ARENA_SMOKE ", "PASS" if enemies.size() >= 20 and kinds.size() >= 6 else "FAIL")
	quit(0)
