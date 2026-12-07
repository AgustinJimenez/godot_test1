class_name BloodDecal
extends Decal
## Blood on the ground: a decal (so it follows the terrain, the planet's included) with an irregular
## blotch, a dark wet colour that dries and darkens,
## growing from a splat to a pool, fading out after a while. At most MAX_ALIVE exist at once; the
## oldest goes first.

const MAX_ALIVE := 48
const TEXTURE_SIZE := 128

static var _texture: Texture2D
static var _alive: Array[BloodDecal] = []


## A pool or splat of `radius` metres at `point` on ground whose up is `up`: it grows over `grow`
## seconds and goes after `life`.
static func spawn(
	parent: Node,
	point: Vector3,
	up: Vector3,
	radius: float,
	colour: Color = Color(0.3, 0.015, 0.015),
	grow: float = 0.6,
	life: float = 90.0
) -> BloodDecal:
	if parent == null or not parent.is_inside_tree():
		return null
	while _alive.size() >= MAX_ALIVE:
		var oldest: BloodDecal = _alive.pop_front()
		if is_instance_valid(oldest):
			oldest.queue_free()
	var decal := BloodDecal.new()
	decal.texture_albedo = _blotch()
	decal.modulate = Color(colour.r, colour.g, colour.b, 1.0)
	decal.albedo_mix = 1.0
	decal.upper_fade = 0.2
	decal.lower_fade = 0.2
	decal.size = Vector3(radius * 0.3, 0.9, radius * 0.3)
	parent.add_child(decal)
	decal.global_position = point + up * 0.35
	# (on a slope or another part of a planet: the decal's down is the ground's down)
	if up.dot(Vector3.UP) < 0.999:
		decal.global_basis = Basis(Quaternion(Vector3.UP, up.normalized()))
	decal.rotate(up.normalized(), randf() * TAU)
	_alive.append(decal)
	var tween := decal.create_tween()
	(
		tween
		. tween_property(decal, "size", Vector3(radius * 2.0, 0.9, radius * 2.0), maxf(grow, 0.05))
		. set_trans(Tween.TRANS_QUAD)
		. set_ease(Tween.EASE_OUT)
	)
	tween.tween_property(
		decal, "modulate", Color(colour.r * 0.55, colour.g * 0.4, colour.b * 0.4, 1.0), life * 0.5
	)
	tween.tween_property(decal, "modulate:a", 0.0, life * 0.5)
	tween.finished.connect(decal.queue_free)
	decal.tree_exiting.connect(func() -> void: _alive.erase(decal))
	return decal


## One irregular blotch (a few lobes, ragged edge), made once.
static func _blotch() -> Texture2D:
	if _texture != null:
		return _texture
	var noise := FastNoiseLite.new()
	noise.seed = 77
	noise.frequency = 0.045
	noise.fractal_octaves = 4
	var image := Image.create(TEXTURE_SIZE, TEXTURE_SIZE, false, Image.FORMAT_RGBA8)
	for y in TEXTURE_SIZE:
		for x in TEXTURE_SIZE:
			var p := Vector2(x, y) / float(TEXTURE_SIZE) * 2.0 - Vector2.ONE
			var radius := p.length()
			var ragged := 0.78 + 0.22 * noise.get_noise_2d(x * 1.3, y * 1.3) * 2.0
			var edge := smoothstep(ragged, ragged - 0.22, radius)
			var drops := smoothstep(
				0.62, 0.7, noise.get_noise_2d(x * 3.1 + 40.0, y * 3.1) * 0.5 + 0.5
			)
			var alpha := clampf(edge + drops * smoothstep(1.0, 0.8, radius) * 0.7, 0.0, 1.0)
			image.set_pixel(x, y, Color(1.0, 1.0, 1.0, alpha))
	_texture = ImageTexture.create_from_image(image)
	return _texture
