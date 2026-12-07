extends SceneTree


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	var body := ZombieAppearance.build_variant(1000)
	for node: Node in body.find_children("*", "MeshInstance3D", true, false):
		var m := node as MeshInstance3D
		var mat := m.material_override as ShaderMaterial
		print(
			"PROBE ",
			m.name,
			" override=",
			mat,
			" shader=",
			mat.shader.resource_path if mat and mat.shader else "-",
			" decay=",
			mat.get_shader_parameter(&"decay") if mat else "-",
			" surf=",
			m.get_surface_override_material(0)
		)
	quit(0)
