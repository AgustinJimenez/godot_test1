extends Node3D
## Renders the four hand-held props side by side to a PNG (`-- --out=PATH`), then quits.

const MODELS := ["apple", "medikit", "stone", "metal_bar"]


func _ready() -> void:
	var out := "E:/Temp/claude/items_preview.png"
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--out="):
			out = arg.substr(6)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.55, 0.57, 0.6)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.7, 0.7, 0.72)
	add_child(env)
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50.0, 35.0, 0.0)
	add_child(light)
	var x := -0.45
	for name: String in MODELS:
		var scene := load("res://assets/models/items/%s.glb" % name) as PackedScene
		var model := scene.instantiate() as Node3D
		add_child(model)
		model.position = Vector3(x, 0.0, 0.0)
		if name == "metal_bar":
			model.rotation_degrees = Vector3(0.0, 0.0, 60.0)
		else:
			model.rotation_degrees = Vector3(25.0, 20.0, 0.0)
		x += 0.3
	var camera := Camera3D.new()
	add_child(camera)
	camera.look_at_from_position(Vector3(0.1, 0.2, 0.8), Vector3(0.05, 0.0, 0.0))
	camera.fov = 55.0
	camera.make_current()
	for i in 6:
		await get_tree().process_frame
	get_viewport().get_texture().get_image().save_png(out)
	get_tree().quit()
