class_name EnemyNoise
extends RefCounted
## A sound in the world that enemies may react to: a gunshot, a thrown bottle, a door slammed.
## Anything that makes noise calls EnemyNoise.emit(); every enemy in range hears it (hear_noise()),
## whatever its senses face, so a shot pulls a whole street of zombies and scares the wolves off.


static func emit(tree: SceneTree, position: Vector3, radius: float, source: Node = null) -> int:
	if tree == null or radius <= 0.0:
		return 0
	var heard := 0
	for enemy: Node in tree.get_nodes_in_group(&"enemies"):
		if enemy == source or not enemy.has_method(&"hear_noise"):
			continue
		var body := enemy as Node3D
		if body != null and body.global_position.distance_to(position) <= radius:
			enemy.hear_noise(position, radius, source)
			heard += 1
	return heard
