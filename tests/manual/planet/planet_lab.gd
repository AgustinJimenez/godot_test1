extends Node3D
## Planet lab. Plain run: the player walks a round planet.
##   -- --radius=N     planet radius in metres (default 20000)
##   -- --seed=N       planet seed
##   -- --dir=x,y,z   start there (a direction from the planet's centre) instead of the spawn
##   -- --view-alt=N   no player: a camera N metres above the ground, looking at the horizon
##   -- --view-pitch=N / --view-yaw=N degrees (negative pitch looks down; with --view-alt; --view-yaw also turns the walker)
##   -- --shot=PATH    (with a window) saves a picture after the tiles have loaded, then quits
##   -- --show-map [--map-zoom=N] [--map-layer=N]   the planet map open from the start (M in play)
##   -- --time-scale=N --hour=H --year=Y   time speed, the first hour (12 noon), the year share
##   -- --look-moon / --look-sun  the camera looks at the moon / the star (--view-alt)
##   -- --insolation=X  the star's light here against the Earth's (sun disc and climate)
##   -- --weather=rain  force a weather (clear, cloudy, rain, storm, fog, snow) from the start
##   -- --climb=N  (with the player) lift them N metres at frame 600, looking down
##   -- --no-shadow  no sun shadows   --no-clouds  hide the clouds
##   -- --procedural / --photos  the procedural surfaces (bark, rock, gravel, red soil, litter, wood) are ON for a person; --shot runs use the photographs unless --procedural; --photos forces them
##   -- --plants / --animals / --sea / --water  switch those on (off by default); --bare: no plants
##   -- --no-trees  no trees or shrubs (only the grass, rocks and the rest), to look at the ground; they grow by default
##   -- --tree-cards  the middle-distance trees as flat impostor cards (default: the lighter 3D tree)
##   -- --fake-trees  the lighter, impostor and far trees beyond 80 m (default for now: none, the full tree at every distance)
##   -- --earth  the Earth: 6,371 km, a real day and year (put it before the other arguments)
##   -- --tile-cells=N --tile-max=M  the ground resolution: quads a tile, widest finest tile (m)
##   -- --spawn-alt=N  start N metres above the ground there (up to the other side of space)
##   -- --free  start in free flight (the default is on foot since 2026-11-18)   --temp-spawn  the old debug spawn: a fixed spot (maybe over the sea), 50 m up in free flight
##   -- --grounded  walk (the default now; kept so the old recipes still read)
##   -- --hide=trees|plants|ground|water  not drawn (what each costs)
##   -- --voxel  the ground is a voxel terrain (only on the engine with the voxel module, task 096)
##   -- --foot-ik-v2  Foot IK v2 on the player (the planet runs v1 otherwise)   --ik-soak=SECONDS [--ik-soak-log=PATH]  the Foot IK soak (PlanetIKSoak, AGENT_TASKS/093)
##   -- --fps  print the frame rate every 300 frames
##   -- --star-mass=M [--star-readability=0..1]  the star in solar masses (0.15 red, 1.6 white)
##   -- --home=SEED [--any]  start on the home planet of that universe (Sun-like unless --any)
##   -- --universe=SEED [--systems=N]  (headless ok) print the table of N star systems and quit
##   -- --start-menu  the start menu first (saved planets, a new one); no arguments does it too
##   -- --world=NAME / --continue  open a saved universe (Planet page of the Esc menu saves them)
##   -- --planet-page  the Planet page of the Esc menu open from the start
##   -- --fly-check   the same in free mode at 100 m/s, 300 sprinting (the free speed slider)
##   -- --walk-check  (use --fixed-fps 60) the real player walks forward for 90 s (WALK_CHECK)
##   -- --plants --grounded --forest-walk[=SECONDS] --fixed-fps 60  a person walks round the forest
##      steering round trunks (FOREST_WALK: fps, 1% low, frame ms percentiles, GPU ms)
##   -- --planet-check (headless) stands the player on the planet, walks it in steps (turning the
##                     planet under them) and prints one PLANET_CHECK line.

const PLAYER_SCENE := preload("res://actors/player/player.tscn")
const LabVoxelGround := preload("res://tests/manual/voxel/lab_voxel_ground.gd")

var planet: PlanetWorld
var player: Player
var _checking := false
var _walking := false
var _ik_soak: PlanetIKSoak ## (--ik-soak=SECONDS) the Foot IK soak: the player walks a script of moves and the IK is audited
var _ik_soak_log := ""
var _ik_soak_only := ""
var _weather_name := "" ## a WorldWeather.State name to force from the start (rain, snow...)
var _climb := 0.0 ## lift the player this many metres once the planet has loaded (they hang there)
var _voxel := true ## a voxel terrain ground (voxel-module engine only, task 096; ignored on the stock engine). On by default on this branch (the "Voxel ground" graphics setting, off in Low); --no-voxel turns it off
var _perf_shown := false
var _loading_shot_done := false
var _voxel_flag := false ## (--voxel or --no-voxel was given: it wins over the graphics setting)
var _voxel_node: LabVoxelGround
## The cost probe (key F7, task 101): hides one kind of thing at a time for a moment and times the GPU, to show live what each one costs.
var PROBE_KINDS: Array = ["trees", "plants", "ground", "water", "shadows", "clouds", "shafts"] # (env LAB_PROBE_KINDS="a,b" picks others, e.g. the size kinds)
const PROBE_CYCLE := 80 ## frames of one hide/show cycle: 40 hidden, 40 shown (the GPU time of the last 20 of each is kept)
const PROBE_SAMPLE := 20
const PROBE_CYCLES := 3 ## a kind is flipped this many times (the view must not move: in the lab the walker steers and swings the camera unless --stand)
var _probe_samples: Array[float] = []
var _probe_hidden: Array[float] = []
var _probe_shown: Array[float] = []
var _probe_cost: Array[float] = [] # per kind: the mean GPU time shown minus hidden
var _probe_base: Array[float] = [] # per kind: the mean shown
var _probe_frame := -1 # -1 = not running
var _probe_shadow := true
var _probe_shafts := true
var _probe_shadow_quality := 2
var _hide := "" ## trees, plants, ground or water: not drawn (to see what each costs)
var _no_shadow := false ## the sun casts no shadows (to see what they cost)
var _report_fps := false ## print the frame rate now and then
var restored_state := {} ## the moment of a save to go back to (--world=, --continue, the menu)
var _save_as := "" ## save the planet under this name right after it starts
var _planet_page := false ## open the Planet page of the Esc menu from the start
var _look_sun := false ## point the camera at the star (with --view-alt)
var _look_moon := false ## point the camera at the moon (with --view-alt)
var _show_map := false ## open the planet map (the M key) from the start
var _map_zoom := PlanetMap.get_max_zoom()
var _map_layer := int(PlanetChart.Layer.ATLAS)
var _no_clouds := false ## the debug switch for the clouds, from the start
var _spawn_alt := 0.0 ## start this many metres above the ground (a ship arriving in space)
var _grounded := false ## walk from the start instead of flying free
var _map_layers := false ## (--map-layers) with the map open, the layers 2..9 one after the other (the same view): MAP_LAYERS lines time each
var _map_check := false ## send the map the events a wheel, a pinch and two fingers make
var _swim_check := false ## drop the player in the sea and see them float (PlanetSwim)
var _flying := false ## the walk check in free mode (noclip) at 100 m/s
var _walk_start := Vector3.ZERO
var _walk_floor := 0
var _walk_worst := 0.0
var _fly_lowest := INF
var _stuck := false
var _side := 0
var _stuck_count := 0
var _last_here := Vector3.ZERO
var _frame := 0
var _worst_frame := 0.0 ## the longest frame (s) since the last report
var _slow_frames := 0 ## frames over 33 ms since the last report
var _step := 0
var _start_up := Vector3.ZERO
var _settle := 0
var _worst_height := 0.0
var _floor_misses := 0
var _walked := 0.0
var _placed := true
var _view_alt := 0.0
var _shot := ""
var _start_dir := Vector3.ZERO
var _temp_look := false ## TEMPORARY spawn: the camera angle is set at frame 200 (the player resets it before that)
var _shot_frame := 360
var _view_pitch := -18.0
var _view_yaw := 0.0


## F7: starts the cost probe (stand still: it takes about 12 s).
func _input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo and event.keycode == KEY_F7 and _probe_frame < 0 and player != null:
		player.hud.call(&"_on_perf_detail_toggled", true) # (the GPU time and the pass list)
		_probe_start()


func _probe_start() -> void:
	if OS.has_environment("LAB_PROBE_KINDS"):
		PROBE_KINDS = Array(OS.get_environment("LAB_PROBE_KINDS").split(","))
	_probe_cost.clear()
	_probe_base.clear()
	_probe_shadow = planet.atmosphere.sun.shadow_enabled
	_probe_shadow_quality = int(GraphicsSettings.get_graphics_value(&"shadow_quality"))
	_probe_shafts = GraphicsSettings.get_graphics_value(&"volumetric_fog") == true
	_probe_frame = 0


## Hides (or shows again) the kinds the probe times that are not meshes: the sun's shadows, the clouds, the light shafts (volumetric fog).
## The shafts go through the in-memory value only: the saved settings are not touched.
func _probe_toggle(kind: String, hidden: bool) -> void:
	match kind:
		"shadows":
			# (the atmosphere sets the sun's shadow from the setting every frame: go through the in-memory setting, not the light)
			GraphicsSettings._values[&"shadow_quality"] = 0 if hidden else _probe_shadow_quality
		"clouds":
			planet.atmosphere.clouds_hidden = hidden or _no_clouds
		"shafts":
			GraphicsSettings._values[&"volumetric_fog"] = _probe_shafts and not hidden


var _lod_cache := {}


## The grass steps (task 101) switched to the old way and back, live: the first step's node (it ends at 24 m) is drawn to its old reach and the two lighter steps
## (they begin at 22.8 m and 66.5 m) are hidden = one mesh to 260 m. old = true: the old way; false: the steps.
func _grass_steps_old(old: bool) -> void:
	for node in planet.find_children("*", "MultiMeshInstance3D", true, false):
		var instance := node as MultiMeshInstance3D
		if instance.has_meta(&"step_part"):
			instance.visible = not old
		elif instance.has_meta(&"step_first"):
			var reach: Vector2 = instance.get_meta(&"step_first") # x: where the first node ends with the steps, y: the old reach
			instance.visibility_range_end = reach.y if old else reach.x


var _probe_plain: Material
var _probe_plain_unshaded: Material


func _probe_far_trees(mode: String, kinds: String, on: bool) -> void:
	if _probe_plain == null:
		var lit := StandardMaterial3D.new()
		lit.albedo_color = Color(0.25, 0.35, 0.15)
		lit.cull_mode = BaseMaterial3D.CULL_DISABLED
		_probe_plain = lit
		var flat := StandardMaterial3D.new()
		flat.albedo_color = Color(0.25, 0.35, 0.15)
		flat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		flat.cull_mode = BaseMaterial3D.CULL_DISABLED
		_probe_plain_unshaded = flat
	var wanted: Array = ["ft_c", "ft_d"] if kinds == "ft_cd" else [kinds]
	for node in planet.find_children("*", "MultiMeshInstance3D", true, false):
		var instance := node as MultiMeshInstance3D
		if instance.multimesh == null or instance.multimesh.mesh == null or not _size_kind(instance) in wanted:
			continue
		match mode:
			"opaque":
				instance.material_override = _probe_plain if on else null
			"unshaded":
				instance.material_override = _probe_plain_unshaded if on else null
			"half":
				if not instance.has_meta(&"probe_count"):
					instance.set_meta(&"probe_count", instance.multimesh.instance_count)
				var all: int = instance.get_meta(&"probe_count")
				instance.multimesh.visible_instance_count = all / 2 if on else -1


func _probe_lods(size_prefix: String, simplified: bool) -> void:
	for node in planet.find_children("*", "MultiMeshInstance3D", true, false):
		var instance := node as MultiMeshInstance3D
		if instance.multimesh == null or instance.multimesh.mesh == null or not _size_kind(instance).begins_with(size_prefix):
			continue
		var original: Mesh = instance.multimesh.mesh
		if simplified:
			if not _lod_cache.has(original):
				var importer := ImporterMesh.new()
				for surface in original.get_surface_count():
					importer.add_surface(original.surface_get_primitive_type(surface), original.surface_get_arrays(surface), [], {}, original.surface_get_material(surface))
				importer.generate_lods(60.0, 25.0, [])
				_lod_cache[original] = importer.get_mesh()
			instance.set_meta(&"probe_mesh", original)
			instance.multimesh.mesh = _lod_cache[original]
		elif instance.has_meta(&"probe_mesh"):
			instance.multimesh.mesh = instance.get_meta(&"probe_mesh")


func _probe_tree_split(metres: float, split: bool) -> void:
	for node in planet.find_children("*", "MultiMeshInstance3D", true, false):
		var instance := node as MultiMeshInstance3D
		if instance.multimesh == null or instance.multimesh.mesh == null:
			continue
		if not (instance.has_meta(&"split_end") or instance.has_meta(&"split_begin")):
			var tall := instance.multimesh.mesh.get_aabb().size.y > 12.0
			if tall and is_equal_approx(instance.visibility_range_begin, 570.0):
				instance.set_meta(&"split_end", instance.visibility_range_end)
			elif tall and is_equal_approx(instance.visibility_range_begin, 1425.0):
				instance.set_meta(&"split_begin", instance.visibility_range_begin)
		if instance.has_meta(&"split_end"):
			instance.visibility_range_end = metres if split else float(instance.get_meta(&"split_end"))
		if instance.has_meta(&"split_begin"):
			instance.visibility_range_begin = metres * 0.95 if split else float(instance.get_meta(&"split_begin"))


func _probe_range(size_kind: String, metres: float, shorten: bool) -> void:
	for node in planet.find_children("*", "MultiMeshInstance3D", true, false):
		var instance := node as MultiMeshInstance3D
		if instance.multimesh == null or instance.multimesh.mesh == null or _size_kind(instance) != size_kind:
			continue
		if shorten:
			if not instance.has_meta(&"probe_end"):
				instance.set_meta(&"probe_end", instance.visibility_range_end)
			instance.visibility_range_end = minf(metres, instance.visibility_range_end) if instance.visibility_range_end > 0.0 else metres
		elif instance.has_meta(&"probe_end"):
			instance.visibility_range_end = instance.get_meta(&"probe_end")


## One frame of the probe: a kind is hidden for 40 frames and shown for 40, three times; the GPU time of the last 20 frames of each half is kept
## (the measurement lags a little). The cost of the kind is the mean shown minus the mean hidden. The VIEW must stay put: the walker's steering
## swung the camera and the triangles in view moved between 30 M and 55 M, which looked like a drifting frame time and fooled the first versions.
func _probe_step() -> void:
	var per_kind := PROBE_CYCLE * PROBE_CYCLES
	var step := _probe_frame / per_kind
	var local := _probe_frame % per_kind
	var hud := player.hud
	if step >= PROBE_KINDS.size():
		_probe_frame = -1
		hud.set(&"probe_text", _probe_table())
		print("PROBE_COST ", PROBE_KINDS, _probe_cost, _probe_base)
		print("PROBE", _probe_table())
		if "--probe" in OS.get_cmdline_user_args():
			get_tree().quit()
		return
	var kind: String = PROBE_KINDS[step]
	var phase := local % PROBE_CYCLE
	if local == 0:
		_probe_hidden.clear()
		_probe_shown.clear()
		hud.set(&"probe_text", "
probing (stand still): %s  %d / %d" % [kind, step + 1, PROBE_KINDS.size()])
	if phase == 0 or phase == PROBE_CYCLE / 2:
		var hide := phase == 0
		if kind in ["shadows", "clouds", "shafts"]:
			_probe_toggle(kind, hide)
		elif kind.begins_with("param:"): # "param:bark_pom:0:1": a shader parameter of the flora material, 0 while "hidden", 1 while shown (what a shader feature costs)
			var bits := kind.split(":")
			(FloraMeshes.material() as ShaderMaterial).set_shader_parameter(bits[1], float(bits[2]) if hide else float(bits[3]))
		elif kind.begins_with("ft_split:"): # "ft_split:900": the 4th tree step (lod 4, 570-1500 m) ends at 900 m and the 5th (lod 5) begins there, while "hidden"
			_probe_tree_split(float(kind.get_slice(":", 1)), hide)
		elif kind == "grass_steps_old":
			_grass_steps_old(hide)
		elif kind.begins_with("opaque:") or kind.begins_with("half:") or kind.begins_with("unshaded:"):
			# (task 101) far-tree cost test: opaque: plain lit opaque material while "hidden" (leaf shader + alpha cut cost), unshaded: no lighting, half: every second tree (instance cost). kinds ft_c ft_d ft_cd
			_probe_far_trees(kind.get_slice(":", 0), kind.get_slice(":", 1), hide)
		elif kind.ends_with("_lod"): # "tiny_lod": the small plants get the engine's automatic mesh levels of detail (meshoptimizer) instead of one mesh to 260 m
			_probe_lods(kind.trim_suffix("_lod"), hide)
		elif ":" in kind: # "tiny_far:120": instead of hiding the kind, draw it only out to 120 m (a cheap-option test, the range is a live property)
			_probe_range(kind.get_slice(":", 0), float(kind.get_slice(":", 1)), hide)
		elif kind != "":
			_hide = kind
			_hide_kind(not hide)
			_hide = ""
	if phase >= PROBE_CYCLE / 2 - PROBE_SAMPLE and phase < PROBE_CYCLE / 2:
		_probe_hidden.append(RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid()))
	elif phase >= PROBE_CYCLE - PROBE_SAMPLE:
		_probe_shown.append(RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid()))
	if local == per_kind - 1:
		var shown := 0.0
		var hidden := 0.0
		for value in _probe_shown:
			shown += value
		for value in _probe_hidden:
			hidden += value
		shown /= maxf(_probe_shown.size(), 1)
		hidden /= maxf(_probe_hidden.size(), 1)
		_probe_cost.append(shown - hidden)
		_probe_base.append(shown)
		if kind in ["shadows", "clouds", "shafts"]:
			_probe_toggle(kind, false)
	_probe_frame += 1


## The probe's result: the GPU time each kind of thing adds, as shares of the frame. The kinds overlap a little (hiding trees also removes
## their shadows), so read it as a ranking.
func _probe_table() -> String:
	var baseline := 0.0
	for value in _probe_base:
		baseline += value
	baseline /= maxf(_probe_base.size(), 1)
	var named := 0.0
	for cost in _probe_cost:
		named += maxf(cost, 0.0)
	var fit := minf(1.0, baseline / maxf(named, 0.001))
	var text := "
-- GPU by item (hide test, F7; frame %.1f ms) --" % baseline
	for index in _probe_cost.size():
		text += _probe_line(String(PROBE_KINDS[index]), maxf(_probe_cost[index], 0.0) * fit, baseline)
	text += _probe_line("the rest", maxf(baseline - named * fit, 0.0), baseline)
	if fit < 1.0:
		text += "
(the kinds overlap: scaled to fit the frame)"
	return text


func _probe_line(label: String, cost: float, baseline: float) -> String:
	var share := cost / maxf(baseline, 0.001)
	return "
%s %4.1f ms %3d %%  %s" % [label.rpad(8), cost, roundi(share * 100.0), "█".repeat(roundi(share * 14.0))]


## (a test) the triangles the camera sees, by size kind (in range and in the view): which group comes and goes while the player stands.
func _kind_triangles() -> Dictionary:
	var result := {}
	var eye := get_viewport().get_camera_3d()
	for node in planet.find_children("*", "MultiMeshInstance3D", true, false):
		var instance := node as MultiMeshInstance3D
		if instance.multimesh == null or instance.multimesh.mesh == null or not instance.is_visible_in_tree():
			continue
		var away := eye.global_position.distance_to(instance.global_position)
		if (instance.visibility_range_end > 0.0 and away >= instance.visibility_range_end) or away < instance.visibility_range_begin:
			continue
		if not eye.is_position_in_frustum(instance.global_position + Vector3.UP * 5.0):
			continue
		var kind := _size_kind(instance)
		var tris := _mesh_triangles(instance.multimesh.mesh)
		var count := instance.multimesh.visible_instance_count
		result[kind] = int(result.get(kind, 0)) + tris * (instance.multimesh.instance_count if count < 0 else count) / 1000
	return result


## The size kinds: tiny (< 0.6 m), plant (< 2.5 m), shrub (< 12 m) near (the range begins under 100 m), far_small (the same sizes, begin from 100 m: the merged far groups),
## near_tree and far_tree (> 12 m).
const SIZE_KINDS := ["tiny", "plant", "shrub", "far_small", "near_tree", "far_tree", "ft_a", "ft_b", "ft_c", "ft_d", "tiny_turf", "tiny_near", "tiny_far"]


func _size_kind(node: MultiMeshInstance3D) -> String:
	var height := node.multimesh.mesh.get_aabb().size.y
	var far := node.visibility_range_begin >= 100.0
	if height > 12.0:
		if not far:
			return "near_tree"
		var begin := node.visibility_range_begin # (the steps of the far trees: from 114, 238, 570, 1425 m)
		return "ft_a" if begin < 200.0 else ("ft_b" if begin < 500.0 else ("ft_c" if begin < 1000.0 else "ft_d"))
	if far:
		return "far_small"
	if height <= 0.6: # the small ground cover by how far it is drawn: 68 m (turf), 143 m, 260 m
		var finish := node.visibility_range_end
		return "tiny_turf" if finish <= 100.0 else ("tiny_near" if finish <= 200.0 else "tiny_far")
	return "plant" if height <= 2.5 else "shrub"


## Hides one kind of thing (`--hide=`), the new tiles too: trees, plants, ground or water.
func _hide_kind(restore := false) -> void: # (restore: show that kind again)
	for node in planet.find_children("*", "GeometryInstance3D", true, false):
		if _hide in SIZE_KINDS: # (task 101) the plants by size and distance: the mesh's height class and where its range begins
			if node is MultiMeshInstance3D and node.multimesh != null and node.multimesh.mesh != null and _size_kind(node) == _hide:
				node.visible = restore
			continue
		var tris := 0
		if node is MultiMeshInstance3D and node.multimesh != null and node.multimesh.mesh != null:
			tris = _mesh_triangles(node.multimesh.mesh)
		var kind := "ground"
		if node is MultiMeshInstance3D:
			kind = "trees" if tris >= 1500 else "plants"
			var begin: float = node.visibility_range_begin
			var finish: float = node.visibility_range_end
			if tris >= 1500 and is_equal_approx(finish, 100.0):
				kind = "full"
			elif tris >= 1500 and is_equal_approx(begin, 95.0):
				kind = "light"
			elif is_equal_approx(begin, 209.0):
				kind = "far"
			elif is_equal_approx(finish, 110.0):
				kind = "grass"
			elif tris < 1500 and begin == 0.0 and finish == 0.0:
				kind = "horizon"
		elif "ater" in str(node.name) or "ater" in str(node.get_parent().name):
			kind = "water"
		if kind == _hide or (_hide == "trees" and kind in ["full", "light", "midtrees"]):
			node.visible = restore


## The triangles the scene holds, by kind of node (a mesh's, times its instances for a multimesh):
## where a frame's geometry comes from.
func _print_triangle_groups() -> void:
	var groups := {}
	for node in planet.find_children("*", "VisualInstance3D", true, false):
		var tris := 0
		var key := node.get_class()
		if node is MultiMeshInstance3D and node.multimesh != null and node.multimesh.mesh != null:
			var each := _mesh_triangles(node.multimesh.mesh)
			var count: int = node.multimesh.visible_instance_count
			tris = each * (node.multimesh.instance_count if count < 0 else count)
			var kind := "plants" if each < 1500 else "trees (%dk+ tris each)" % (each / 1000)
			key = "multimesh of %s" % kind
		elif node is MeshInstance3D and node.mesh != null:
			tris = _mesh_triangles(node.mesh)
			var parent_name := node.get_parent().name.rstrip("0123456789").trim_prefix("@")
			key = "mesh %s" % parent_name.get_slice("@", 0)
		var camera := get_viewport().get_camera_3d()
		var drawn: bool = node.is_visible_in_tree() and tris > 0
		if drawn and camera != null and node is GeometryInstance3D:
			var distance := camera.global_position.distance_to(node.global_position)
			var range_end: float = node.visibility_range_end
			var in_range := range_end <= 0.0 or distance < range_end
			in_range = in_range and distance >= node.visibility_range_begin
			var in_view := camera.is_position_in_frustum(node.global_position + Vector3.UP * 5.0)
			drawn = in_range and in_view
			var limited: bool = range_end > 0.0 or node.visibility_range_begin > 0.0
			key += " (range-limited)" if limited else " (always)"
		if drawn:
			var entry: Array = groups.get(key, [0, 0])
			entry[0] += tris
			entry[1] += 1
			groups[key] = entry
	var by_level := {}
	for tile: PlanetTile in planet.surface.tiles.values():
		var label := "level %d plants %d" % [tile.level, tile.plant_detail]
		by_level[label] = int(by_level.get(label, 0)) + 1
	print("TILES %s  %s" % [by_level, PlanetLabChecks.far_in_near(planet)])
	var keys := groups.keys()
	keys.sort_custom(func(a: String, b: String) -> bool: return groups[a][0] > groups[b][0])
	for key: String in keys.slice(0, 14):
		print("TRIS %10d in %5d nodes  %s" % [groups[key][0], groups[key][1], key])


func _mesh_triangles(mesh: Mesh) -> int:
	var total := 0
	for surface in mesh.get_surface_count():
		if mesh is ArrayMesh:
			var indices := (mesh as ArrayMesh).surface_get_array_index_len(surface)
			total += (indices if indices > 0 else (mesh as ArrayMesh).surface_get_array_len(surface)) / 3
	return total


## Saves the planet, reads the save back and compares: the settings, the place and the clock.
func _check_saving() -> void:
	var before := planet.snapshot()
	var ok := UniverseSave.save(planet, "_check")
	var data := UniverseSave.load_data("_check")
	var settings := UniverseSave.settings_from(data)
	ok = ok and settings.world_seed == planet.settings.world_seed
	ok = ok and is_equal_approx(settings.radius, planet.settings.radius)
	ok = ok and is_equal_approx(settings.axial_tilt, planet.settings.axial_tilt)
	ok = ok and settings.universe_seed == planet.settings.universe_seed
	ok = ok and is_equal_approx(settings.star_mass, planet.settings.star_mass)
	ok = ok and is_equal_approx(settings.insolation, planet.settings.insolation)
	ok = ok and int(data.get("version", 0)) == 3 and data.has("universe")
	var state: Dictionary = data.get("state", {})
	var here: Array = state.get("direction", [0, 0, 0])
	var was: Array = before["direction"]
	for index in 3:
		ok = ok and absf(float(here[index]) - float(was[index])) < 1.0e-6
	var clock := PlanetClock.new()
	clock.restore(state.get("clock", {}))
	ok = ok and absf(clock.time - planet.clock.time) < 1.0e-3
	ok = ok and UniverseSave.list().size() > 0
	UniverseSave.delete("_check")
	print("SAVE_CHECK %s" % ("PASS" if ok else "FAIL"))


## `--universe=SEED [--systems=N] [--any]`: prints the star systems of that universe and quits.
func _print_universe_table() -> bool:
	var universe := UniverseSettings.new()
	var asked := false
	var count := 5
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--universe="):
			universe.universe_seed = arg.trim_prefix("--universe=").to_int()
			asked = true
		elif arg.begins_with("--systems="):
			count = arg.trim_prefix("--systems=").to_int()
		elif arg == "--any":
			universe.sunlike_home = false
	if not asked:
		return false
	for line in universe.table(count):
		print(line)
	print("UNIVERSE_CHECK %s" % ("PASS" if universe.self_check() else "FAIL"))
	get_tree().quit()
	return true


## `--climate-check` (headless): builds the climate with and without the wind and prints
## CLIMATE_CHECK, which passes when the wind makes the windward coasts warmer than the leeward ones.
func _water_check() -> bool:
	return PlanetLabChecks.water_check(get_tree())


## `--terrain-check` (headless): how the heights are spread and how rough the land is at several
## scales, printed as TERRAIN lines (give --earth or --radius=). Mean slope is |height change| over
## the distance, for land points, at 100 m, 1 km, 10 km and 100 km.
## `--drainage-check` (headless): the water's way to the sea on a coarse grid, printed as
## DRAINAGE_CHECK (every drop of rain that falls on the land must reach the sea), and a map of it
## with `--drainage-image=PATH`. `--cells=N` cells an edge of a cube face, `--exponent=P`.
## centre longitude, latitude and width (degrees) of the drainage picture
var _drainage_view := PackedFloat64Array([0.0, 0.0, 360.0])


func _drainage_check() -> bool:
	if not "--drainage-check" in OS.get_cmdline_user_args():
		return false
	var made := PlanetSettings.new()
	var cells := 128
	var exponent := 4.0
	var image_path := ""
	for arg in OS.get_cmdline_user_args():
		if arg == "--earth":
			made = PlanetSettings.earth()
		elif arg.begins_with("--radius="):
			made.radius = arg.trim_prefix("--radius=").to_float()
		elif arg.begins_with("--seed="):
			made.world_seed = arg.trim_prefix("--seed=").to_int()
		elif arg.begins_with("--drainage-view="):
			_drainage_view = arg.trim_prefix("--drainage-view=").split_floats(",")
		elif arg.begins_with("--cells="):
			cells = arg.trim_prefix("--cells=").to_int()
		elif arg.begins_with("--exponent="):
			exponent = arg.trim_prefix("--exponent=").to_float()
		elif arg.begins_with("--drainage-image="):
			image_path = arg.trim_prefix("--drainage-image=")
	var noise := PlanetNoise.create(made)
	var drainage := PlanetDrainage.new()
	var started := Time.get_ticks_msec()
	if not drainage.build(noise, cells, exponent):
		print("DRAINAGE_CHECK SKIP the native library is not loaded")
		get_tree().quit()
		return true
	var built_ms := Time.get_ticks_msec() - started
	var rained := 0.0
	var reached := 0.0
	var areas := drainage.areas()
	for index in drainage.flow.size():
		if drainage.heights[index] >= 0.0:
			rained += drainage.rain[index] * areas[index]
		else:
			reached += drainage.flow[index]
	var lakes := 0
	for flag in drainage.lake:
		lakes += flag
	var threshold := drainage.river_threshold(0.04)
	var rivers := 0
	for index in drainage.flow.size():
		if drainage.heights[index] >= 0.0 and drainage.flow[index] >= threshold:
			rivers += 1
	var kept := reached / maxf(rained, 0.000001)
	var verdict := "PASS" if absf(kept - 1.0) < 0.001 and drainage.land_cells > 0 else "FAIL"
	print("DRAINAGE_CHECK %s cells=%d land=%d lakes=%d river_cells=%d reached=%.4f in %d ms" % [
			verdict, drainage.dirs.size(), drainage.land_cells, lakes, rivers, kept, built_ms])
	var biggest := 0
	for index in drainage.flow.size():
		if drainage.heights[index] > 300.0 and drainage.flow[index] > drainage.flow[biggest]:
			biggest = index
	var there := drainage.dirs[biggest]
	print("RIVER_AT %f,%f,%f" % [there.x, there.y, there.z])
	if image_path != "":
		_save_drainage_picture(drainage, threshold, image_path)
	get_tree().quit()
	return true


## Saves a flat map of the drainage (PlanetDrainage.picture) as a png.
func _save_drainage_picture(drainage: PlanetDrainage, threshold: float, path: String) -> void:
	drainage.picture(_drainage_view, threshold).save_png(path)
	print("DRAINAGE_IMAGE ", path)


func _terrain_check() -> bool:
	if not "--terrain-check" in OS.get_cmdline_user_args():
		return false
	var made := PlanetSettings.new()
	for arg in OS.get_cmdline_user_args():
		if arg == "--earth":
			made = PlanetSettings.earth()
		elif arg.begins_with("--radius="):
			made.radius = arg.trim_prefix("--radius=").to_float()
		elif arg.begins_with("--seed="):
			made.world_seed = arg.trim_prefix("--seed=").to_int()
		elif arg.begins_with("--water-layer="):
			made.water_layer = arg.trim_prefix("--water-layer=").to_float()
		elif arg.begins_with("--crust-samples="):
			made.crust_samples = arg.trim_prefix("--crust-samples=").to_int()
	var started := Time.get_ticks_msec()
	var noise := PlanetNoise.create(made)
	print("TERRAIN_BUILD_MS ", Time.get_ticks_msec() - started)
	var rng := RandomNumberGenerator.new()
	rng.seed = 11
	var heights := PackedFloat32Array()
	var rock_count := PackedInt32Array()
	rock_count.resize(PlanetRock.kind_count())
	var scales := [100.0, 1000.0, 10000.0, 100000.0]
	var slope_sum := [0.0, 0.0, 0.0, 0.0]
	var slope_count := [0, 0, 0, 0]
	for index in 4000:
		var dir := Vector3(rng.randfn(), rng.randfn(), rng.randfn()).normalized()
		var h := noise.height(dir.x, dir.y, dir.z)
		heights.append(h)
		rock_count[noise.rock.dominant(dir, h)] += 1
		if h < 5.0:
			continue
		var side := dir.cross(Vector3.UP).normalized()
		for k in 4:
			var metres: float = scales[k]
			if metres > made.radius * 0.5:
				continue
			var there := (dir + side * metres / made.radius).normalized()
			slope_sum[k] += absf(noise.height(there.x, there.y, there.z) - h) / metres
			slope_count[k] += 1
	heights.sort()
	var land := 0
	for h in heights:
		land += 1 if h >= 0.0 else 0
	var line := ("TERRAIN radius=%d relief=%.0f land=%.0f%% min=%.0f p10=%.0f p50=%.0f p90=%.0f"
			+ " max=%.0f") % [
			int(made.radius), noise.relief, 100.0 * float(land) / float(heights.size()), heights[0],
			heights[heights.size() / 10], heights[heights.size() / 2],
			heights[heights.size() * 9 / 10], heights[heights.size() - 1]]
	print(line)
	var slopes := "TERRAIN_SLOPE (land, mean |dh|/d)"
	for k in 4:
		if slope_count[k] > 0:
			slopes += " %dm=%.3f" % [int(scales[k]), slope_sum[k] / float(slope_count[k])]
	print(slopes)
	print("TERRAIN_ROCK ", rock_count, " = basalt, andesite, granite, gneiss, schist,"
			+ " limestone, sandstone, red sandstone, shale, marble, slate, quartzite, gabbro, diorite, rhyolite, chalk, obsidian, pumice, conglomerate, scoria")
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--terrain-image="):
			_save_height_picture(noise, arg.trim_prefix("--terrain-image="), false)
		elif arg.begins_with("--relief-patch="):
			_save_relief_patch(noise, arg.trim_prefix("--relief-patch=").split(","))
		elif arg.begins_with("--rock-image="):
			_save_height_picture(noise, arg.trim_prefix("--rock-image="), true)
	get_tree().quit()
	return true


## A shaded picture of a square of ground `x,y,z,span_m,path`: the heights seen from above with the
## light from the north west, in the colours of the rock, for the eye to judge the terrain's shape.
func _save_relief_patch(noise: PlanetNoise, parts: PackedStringArray) -> void:
	var centre := Vector3(parts[0].to_float(), parts[1].to_float(), parts[2].to_float()).normalized()
	var span := parts[3].to_float()
	var size := 384
	var east := centre.cross(Vector3.UP).normalized()
	var north := east.cross(centre).normalized()
	var radius := noise.settings.radius
	var points := PackedVector3Array()
	for row in size:
		for column in size:
			var offset_east := (float(column) / float(size - 1) - 0.5) * span
			var offset_north := (0.5 - float(row) / float(size - 1)) * span
			points.append((centre + (east * offset_east + north * offset_north) / radius).normalized())
	var grid := noise.heights_of(points) # (native when it is there, with the valleys of the water)
	var picture := Image.create(size, size, false, Image.FORMAT_RGB8)
	var step := span / float(size - 1)
	var exaggeration := clampf(span / 8000.0, 1.0, 40.0) # the heights stretched, so a wide view shows
	for row in range(1, size - 1):
		for column in range(1, size - 1):
			var dx := (grid[row * size + column + 1] - grid[row * size + column - 1]) / (2.0 * step)
			var dy := (grid[(row - 1) * size + column] - grid[(row + 1) * size + column]) / (2.0 * step)
			var normal := Vector3(-dx * exaggeration, -dy * exaggeration, 1.0).normalized()
			var light := clampf(normal.dot(Vector3(-0.5, 0.5, 0.7).normalized()), 0.0, 1.0)
			var h := grid[row * size + column]
			var base := Color(0.2, 0.3, 0.6) if h < 0.0 else Color(0.5, 0.45, 0.35).lerp(
					Color(0.9, 0.9, 0.9), clampf(h / 5000.0, 0.0, 1.0))
			picture.set_pixel(column, row, base * (0.35 + 0.8 * light))
	picture.save_png(parts[4])
	print("TERRAIN_IMAGE ", parts[4])


## A flat map of the heights (longitude across, latitude down), blue for the sea by depth and green
## to brown to white for the land by height, written as a PNG for the eye to judge the terrain.
func _save_height_picture(noise: PlanetNoise, path: String, rock_colours := false) -> void:
	var width := 720
	var height := 360
	var picture := Image.create(width, height, false, Image.FORMAT_RGB8)
	for row in height:
		var lat := (0.5 - (float(row) + 0.5) / float(height)) * PI
		for column in width:
			var lon := (float(column) + 0.5) / float(width) * TAU - PI
			var h := noise.height(cos(lat) * cos(lon), sin(lat), cos(lat) * sin(lon))
			var colour: Color
			if rock_colours:
				var here := Vector3(cos(lat) * cos(lon), sin(lat), cos(lat) * sin(lon))
				colour = noise.colours_of(PackedVector3Array([here]), PackedFloat32Array([h]),
						PackedFloat32Array([0.1]))[0]
			elif h < 0.0:
				colour = Color(0.02, 0.1, 0.35).lerp(Color(0.25, 0.55, 0.8), clampf(1.0 + h / 6000.0, 0.0, 1.0))
			else:
				var up := clampf(h / 6000.0, 0.0, 1.0)
				colour = Color(0.2, 0.55, 0.2).lerp(Color(0.55, 0.42, 0.25), smoothstep(0.0, 0.5, up))
				colour = colour.lerp(Color(0.95, 0.95, 0.97), smoothstep(0.5, 1.0, up))
			picture.set_pixel(column, row, colour)
	picture.save_png(path)
	print("TERRAIN_IMAGE ", path)


func _climate_check() -> bool:
	if not "--climate-check" in OS.get_cmdline_user_args():
		return false
	var noise := PlanetNoise.create(PlanetSettings.new())
	var clock := PlanetClock.new()
	var calm := PlanetSeasons.new()
	calm.wind = 0.0
	calm.build(noise, clock)
	var windy := PlanetSeasons.new()
	windy.build(noise, clock)
	var still := calm.coast_contrast()
	var moving := windy.coast_contrast()
	var monsoon := _monsoon_swing(noise)
	var verdict := "PASS" if moving > still + 0.5 and monsoon > 0.05 else "FAIL"
	print("CLIMATE_CHECK %s calm=%.2f windy=%.2f monsoon=%.2f" % [verdict, still, moving, monsoon])
	get_tree().quit()
	return true


## The largest rise of cloud readiness, wet season against dry season, over the tropical land.
func _monsoon_swing(noise: PlanetNoise) -> float:
	var weather := PlanetWeather.create(noise)
	var clock := PlanetClock.new()
	var best := 0.0
	for lat_degrees in range(-30, 31, 10):
		for lon_degrees in range(-180, 180, 15):
			var lat := deg_to_rad(float(lat_degrees))
			var lon := deg_to_rad(float(lon_degrees))
			var dir := Vector3(cos(lat) * cos(lon), sin(lat), cos(lat) * sin(lon))
			if noise.macro_height(dir.x, dir.y, dir.z) < 0.0:
				continue
			var low := INF
			var high := -INF
			for step in 12:
				clock.set_year_share(float(step) / 12.0)
				var ready := weather.readiness(dir, clock)
				low = minf(low, ready)
				high = maxf(high, ready)
			best = maxf(best, high - low)
	return best


## The procedural surfaces (AGENT_TASKS/085, 090) are on by default for a person looking at the lab. Not for the automatic pictures (`--shot`: scripts/visual_check.sh compares
## them with baselines made with the photographs): `--procedural` turns them on there, `--photos` turns them off anywhere. PLANET_PROCEDURAL_ALL=1 or the file res://procedural_all still work.
func _procedural_by_default(user_args: PackedStringArray) -> void:
	var automatic := false
	for arg in user_args:
		automatic = automatic or arg.begins_with("--shot")
	if "--photos" in user_args or (automatic and not "--procedural" in user_args):
		return
	OS.set_environment("PLANET_PROCEDURAL_ALL", "1")


## Whether this run is one of the `--...-check` runs (they test the real defaults).
## `--forest-walk`: a person walking on LAND needs the normal spawn on solid ground, not the debug spawn over the sea.
## (task 101) the voxel ground follows the "Voxel ground" graphics setting (Low turns it off: ~5 ms of CPU a frame); `--voxel` / `--no-voxel` still win.
func _voxel_from_settings() -> bool:
	var tree := Engine.get_main_loop() as SceneTree
	var settings: Node = tree.root.get_node_or_null(^"GraphicsSettings") if tree != null else null
	if settings == null:
		return true
	var wanted := bool(settings.call(&"get_graphics_value", &"voxel_ground"))
	return wanted


func _forest_walk_asked() -> bool:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--forest-walk"):
			return true
	return false


func _is_check_run(user_args: PackedStringArray) -> bool:
	for arg in user_args:
		if arg.ends_with("-check") or arg.contains("-check="):
			return true
	return false


## Trees and shrubs grow by default; `--no-trees` turns them off (only the grass, rocks and the rest), to look at the ground.
func _trees_by_default(user_args: PackedStringArray) -> void:
	# (2026-11-18: trees are on by default again, so a plain Play shows the forest to walk and fly over; `--no-trees` turns them off to look at the ground alone)
	PlanetScatter.set_trees_on(not "--no-trees" in user_args)
	# the fake trees (impostor cards, far trees) show the forest beyond 80 m; --no-fake-trees turns them off (only the full trees near the walker)
	# TEMPORARY test: no fake trees (cards, far trees) and the full tree at every distance, to see what that costs; --fake-trees: the usual far forest
	PlanetScatter.set_fake_trees_on("--fake-trees" in user_args)
	PlanetScatter.set_full_trees_everywhere(not "--fake-trees" in user_args)
	PlanetScatter.set_impostor_cards_on("--tree-cards" in user_args) # (the middle distance is the lighter 3D tree; --tree-cards: flat impostor cards, cheaper)


func _ready() -> void:
	var detail := 3.0 if PlanetLabChecks.plain_open() else -1.0 # (per run, not saved)
	if OS.has_environment("LAB_GROUND"):
		detail = OS.get_environment("LAB_GROUND").to_float()
	if detail >= 0.0:
		RenderingServer.global_shader_parameter_set(&"ground_detail", detail)
	var report_run := _drainage_check() or _terrain_check()
	report_run = report_run or _climate_check() or _water_check()
	report_run = report_run or PlanetLabChecks.spawn_check(get_tree())
	if report_run or _print_universe_table():
		return
	var asked := PlanetMenu.get_pending() != null
	var user_args := OS.get_cmdline_user_args()
	_procedural_by_default(user_args)
	_trees_by_default(user_args)
	if not asked and user_args.is_empty() and not UniverseStartMenu.get_requested() and OS.has_environment("PLANET_NO_MENU"):
		# no menu for now: the default planet (seed 1337, 20 km) on foot, with plants (--start-menu: menu;
		# PLANET_SCALE=0.1..1: a random-seed Earth that size instead)
		if OS.has_environment("PLANET_SCALE"):
			var scale := OS.get_environment("PLANET_SCALE").to_float()
			PlanetMenu.set_pending(PlanetSettings.earth(clampf(scale, 0.02, 1.0)))
			PlanetMenu.get_pending().world_seed = randi() % 100000
			PlanetMenu.get_pending().vary() # (an Earth-like world, but no two alike)
		else:
			PlanetMenu.set_pending(PlanetSettings.new())
		PlanetMenu.get_pending().plants_on = true # (the game has plants, the other lab starts not)
		_grounded = true
		asked = true
	var menu_first := UniverseStartMenu.get_requested() or user_args.is_empty()
	menu_first = menu_first or "--start-menu" in user_args
	if not asked and menu_first:
		add_child(UniverseStartMenu.new()) # the saved planets and a new one, before anything is built
		for arg in user_args:
			if arg.begins_with("--shot="):
				var path := arg.trim_prefix("--shot=")
				get_tree().create_timer(1.0).timeout.connect(func() -> void:
					get_viewport().get_texture().get_image().save_png(path)
					get_tree().quit())
		return
	var settings := PlanetSettings.new()
	if PlanetMenu.get_pending() != null: # a new planet asked for in the Planet page of the menu
		settings = PlanetMenu.get_pending()
		if user_args.is_empty(): # (chosen in the start menu of a plain Play: the game's own way, on foot, with plants)
			settings.plants_on = true
			_grounded = true
		PlanetMenu.set_pending(null)
		restored_state = PlanetMenu.get_pending_state()
		PlanetMenu.set_pending_state({})
	for arg in OS.get_cmdline_user_args():
		if arg == "--continue" or arg.begins_with("--world="):
			var save_name := UniverseSave.latest() if arg == "--continue" \
					else arg.trim_prefix("--world=")
			var data := UniverseSave.load_data(save_name)
			if data.is_empty():
				print("NO_SAVE '%s'" % save_name)
			else:
				settings = UniverseSave.settings_from(data)
				restored_state = data.get("state", {})
		elif arg.begins_with("--save-as="):
			_save_as = arg.trim_prefix("--save-as=")
		elif arg.begins_with("--radius="):
			settings.radius = arg.trim_prefix("--radius=").to_float()
		elif arg.begins_with("--seed="):
			settings.world_seed = arg.trim_prefix("--seed=").to_int()
		elif arg.begins_with("--view-alt="):
			_view_alt = arg.trim_prefix("--view-alt=").to_float()
		elif arg.begins_with("--dir="):
			var parts := arg.trim_prefix("--dir=").split(",")
			_start_dir = Vector3(parts[0].to_float(), parts[1].to_float(), parts[2].to_float()).normalized()
		elif arg.begins_with("--view-yaw="):
			_view_yaw = arg.trim_prefix("--view-yaw=").to_float()
		elif arg.begins_with("--view-pitch="):
			_view_pitch = arg.trim_prefix("--view-pitch=").to_float()
		elif arg.begins_with("--shot-frame="):
			_shot_frame = arg.trim_prefix("--shot-frame=").to_int()
		elif arg.begins_with("--shot="):
			_shot = arg.trim_prefix("--shot=")
		elif arg.begins_with("--time-scale="):
			settings.time_scale = arg.trim_prefix("--time-scale=").to_float()
		elif arg.begins_with("--home="): # the home planet of a universe (add --any for any star)
			var universe := UniverseSettings.new()
			universe.universe_seed = arg.trim_prefix("--home=").to_int()
			universe.sunlike_home = not "--any" in OS.get_cmdline_user_args()
			settings = universe.home_settings()
		elif arg.begins_with("--star-mass="):
			settings.star_mass = arg.trim_prefix("--star-mass=").to_float()
		elif arg.begins_with("--star-readability="):
			settings.star_readability = arg.trim_prefix("--star-readability=").to_float()
		elif arg.begins_with("--hour="):
			settings.start_hour = arg.trim_prefix("--hour=").to_float()
		elif arg.begins_with("--year="):
			settings.start_year = arg.trim_prefix("--year=").to_float()
		elif arg.begins_with("--map-layer="):
			_map_layer = arg.trim_prefix("--map-layer=").to_int()
		elif arg.begins_with("--map-zoom="):
			_map_zoom = arg.trim_prefix("--map-zoom=").to_float()
		elif arg == "--show-map":
			_show_map = true
		elif arg == "--look-sun":
			_look_sun = true
		elif arg.begins_with("--insolation="):
			settings.insolation = arg.trim_prefix("--insolation=").to_float()
		elif arg == "--look-moon":
			_look_moon = true
		elif arg.begins_with("--weather="):
			_weather_name = arg.trim_prefix("--weather=").to_upper()
		elif arg.begins_with("--climb="):
			_climb = arg.trim_prefix("--climb=").to_float()
		elif arg.begins_with("--hide="):
			_hide = arg.trim_prefix("--hide=")
		elif arg == "--no-shadow":
			_no_shadow = true
		elif arg == "--fps":
			_report_fps = true
		elif arg == "--planet-page":
			_planet_page = true
		elif arg == "--plants":
			settings.plants_on = true
		elif arg == "--animals":
			settings.animals_on = true
		elif arg == "--no-clouds":
			_no_clouds = true
		elif arg.begins_with("--spawn-alt="):
			_spawn_alt = arg.trim_prefix("--spawn-alt=").to_float()
		elif arg == "--grounded":
			_grounded = true
		elif arg == "--voxel":
			_voxel = true
			_voxel_flag = true
		elif arg == "--no-voxel":
			_voxel = false
			_voxel_flag = true
		elif arg.begins_with("--patch="): # (task 101) the small forest lab: plants and trees only this many metres round the spawn, bare ground beyond, and no voxel ground (a quick load)
			OS.set_environment("PLANET_PATCH", arg.trim_prefix("--patch="))
			if not _voxel_flag:
				_voxel = false
				_voxel_flag = true
		elif arg == "--earth":
			var es := OS.get_environment("PLANET_SCALE").to_float() # (0.1 is the game's size)
			settings = PlanetSettings.earth(es if es > 0.0 else 1.0) # first: it replaces the rest
		elif arg.begins_with("--tile-cells="):
			settings.tile_cells = arg.trim_prefix("--tile-cells=").to_int()
		elif arg.begins_with("--tile-max="):
			settings.tile_max = arg.trim_prefix("--tile-max=").to_float()
		elif arg.begins_with("--drainage="):
			settings.drainage_cells = arg.trim_prefix("--drainage=").to_int()
		elif arg == "--map-layers":
			_map_layers = true
		elif arg == "--map-check":
			_map_check = true
		elif arg == "--sea":
			settings.sea_on = true
		elif arg == "--water":
			settings.hydrology_on = true
		elif arg == "--bare":
			settings.plant_density = 0.0
		elif arg.begins_with("--ik-soak-log="):
			_ik_soak_log = arg.trim_prefix("--ik-soak-log=")
		elif arg.begins_with("--ik-soak-only="):
			_ik_soak_only = arg.trim_prefix("--ik-soak-only=")
		elif arg.begins_with("--ik-soak"):
			_ik_soak = PlanetIKSoak.new()
			_ik_soak.seconds = arg.trim_prefix("--ik-soak=").to_float() if "=" in arg else 120.0
		elif arg == "--walk-check":
			_walking = true
		elif arg == "--swim-check":
			_swim_check = true
			settings.sea_on = true
		elif arg == "--fly-check":
			_walking = true
			_flying = true
		elif arg == "--planet-check":
			_checking = true
	planet = PlanetWorld.new()
	planet.map_first = "--map-first" in OS.get_cmdline_user_args() # (else the world first)
	planet.start_in_desert = OS.has_environment("LAB_DESERT") # (plainly: the forest, else the dunes)
	planet.settings = settings
	planet.restored = restored_state
	add_child(planet)
	var started := Time.get_ticks_msec()
	if _view_alt > 0.0:
		var camera := Camera3D.new()
		camera.far = settings.radius * 4.0
		camera.near = 0.5
		add_child(camera)
		camera.make_current()
		var view_spawn := planet.start(camera, _start_dir)
		planet.atmosphere.clouds_hidden = _no_clouds
		camera.global_position.y = _view_alt
		camera.rotation_degrees = Vector3(_view_pitch, _view_yaw, 0.0)
		planet.build_now(true)
		planet.update_now()
		if _look_sun:
			planet._set_the_sun()
			camera.look_at(camera.global_position + planet.atmosphere.sun_direction * 100.0)
		if _look_moon:
			planet._set_the_sun()
			camera.look_at(camera.global_position + planet.atmosphere.moon_direction * 100.0)
		print("VIEW altitude %.0f m over %s" % [_view_alt, view_spawn])
		return
	player = PLAYER_SCENE.instantiate() as Player
	add_child(player)
	if _swim_check:
		planet.spawn_on_solid_ground = false # (the sea is the point)
		_start_dir = _find_sea(planet.noise)
	# TEMPORARY (2026-11-14): spawn at the place of the last live log unless --dir says otherwise (it is a spot of the menu-made world,
	# seed 1278676733; in any other world it is just some place). `--no-temp-spawn` gives the normal spawn back.
	var temp_spawn := "--temp-spawn" in OS.get_cmdline_user_args() and _start_dir == Vector3.ZERO and not _swim_check and not "--no-temp-spawn" in OS.get_cmdline_user_args() and not _is_check_run(OS.get_cmdline_user_args()) and not _forest_walk_asked()
	if temp_spawn:
		planet.spawn_on_solid_ground = false # (the spot may be over the sea: the log was taken in free flight)
		_start_dir = Vector3(0.0623, 0.4287, 0.9013).normalized() # the last live log: seed 1278676733, radius 16741 (a world made in the menu)
	var spawn := planet.start(player, _start_dir, _spawn_alt)
	_temp_look = temp_spawn
	planet.atmosphere.clouds_hidden = _no_clouds
	# (2026-11-18: walking is the default; `--free` starts in free flight, and the debug menu's toggle still flies)
	if "--free" in OS.get_cmdline_user_args() and not (_walking or _checking or _swim_check or _climb > 0.0 or _ik_soak != null):
		player.set_free_mode(true) # looking at the planet: fly (the debug menu's toggle follows)
		player.hud.free_mode_toggle.set_pressed_no_signal(true)
	planet.loaded.connect(func() -> void: print("LOADED after %d ms (%d tiles)" % [
			Time.get_ticks_msec() - started, planet.surface.tiles.size()]))
	# zombies and wild animals, by biome and hour (systems/enemies/planet_enemies.gd, task 107): on in ordinary play (the world the title screen starts), off in the lab's
	# automated checks and photographs; `--enemies` forces them on, `--no-enemies` off
	var plain_play: bool = not (_checking or _walking or _swim_check or _climb > 0.0 or _ik_soak != null or _shot != "")
	if "--enemies" in OS.get_cmdline_user_args() or (plain_play and not "--no-enemies" in OS.get_cmdline_user_args()):
		var enemy_manager := PlanetEnemies.new()
		enemy_manager.planet = planet
		planet.add_child(enemy_manager)   # (it makes the zombie bodies now, during the loading screen, and starts spawning once the planet has loaded)
	planet.build_now(not _checking)
	print("PLANET radius %.0f m, max level %d, %d tiles in %d ms, spawn %s" % [settings.radius,
			settings.max_level(), planet.surface.tiles.size(), Time.get_ticks_msec() - started,
			spawn])
	_start_up = spawn
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--view-yaw="): # (the walker turned that way: a picture of a place seen from the side)
			player.rotation_degrees.y = _view_yaw
	_voxel_node = LabVoxelGround.attach(self, planet, player) if (_voxel if _voxel_flag else _voxel_from_settings()) else null
	if _save_as != "":
		print("SAVED %s %s" % [_save_as, UniverseSave.save(planet, _save_as)])
	var here := planet.planet_position().normalized()
	print("LOCAL_HOUR %.2f year %.3f" % [planet.clock.local_hour(here), planet.clock.year_share()])
	if _checking:
		_check_saving()
		var found := false
		for button in player.hud.find_children("*", "Button", true, false):
			found = found or (button as Button).text == "Planet"
		print("MENU_PAGE %s" % ("found" if found else "MISSING"))
	var colliders := 0
	var nearest := INF
	for tile: PlanetTile in planet.surface.tiles.values():
		if tile.has_collider:
			colliders += 1
			nearest = minf(nearest, tile.global_position.length())
	print("colliders=%d nearest tile centre %.1f m at %s" % [colliders, nearest,
			planet.frame.origin_w])


func _process(delta: float) -> void:
	for argument in OS.get_cmdline_user_args(): # (task 101) `--loading-shot=PATH`: a picture of the black loading screen (its stage lines) 15 s into the load
		if argument.begins_with("--loading-shot=") and planet != null and planet.loading and Time.get_ticks_msec() > 27000 and not _loading_shot_done:
			_loading_shot_done = true
			get_viewport().get_texture().get_image().save_png(argument.trim_prefix("--loading-shot="))
	if _frame >= 1000 and _frame % 120 == 0 and _frame < 1400 and "--gpu-passes" in OS.get_cmdline_user_args(): # (task 101) per-pass GPU times, if the renderer exposes them
		var device := RenderingServer.get_rendering_device()
		if device != null:
			var count := device.get_captured_timestamps_count()
			var line := "GPU_PASSES count=%d:" % count
			for index in count:
				line += " [%s %.2f]" % [device.get_captured_timestamp_name(index), device.get_captured_timestamp_gpu_time(index) / 1.0e6]
			print(line)
	if _frame >= 800 and not _perf_shown and "--perf-overlay" in OS.get_cmdline_user_args() and player != null: # (task 101) the detailed performance lines on the HUD
		_perf_shown = true
		player.hud.call(&"_on_perf_detail_toggled", true)
	if _frame == 700: # the loading screen is over
		_worst_frame = 0.0
		_slow_frames = 0
	_worst_frame = maxf(_worst_frame, delta)
	if delta > 0.033:
		_slow_frames += 1


## `--map-check`: opens the map and sends it a wheel turn, a pinch, two fingers, and the + key, and
## prints the zoom after each (MAP_CHECK passes when every one of them zooms).
func _map_check_step() -> void:
	var map := planet.map
	var zooms: Array[float] = []
	if _frame == 200:
		map.toggle()
		map.show_zoom(1.0)
	elif _frame == 210:
		var wheel := InputEventMouseButton.new()
		wheel.button_index = MOUSE_BUTTON_WHEEL_UP
		wheel.pressed = true
		wheel.position = Vector2(400, 300)
		Input.parse_input_event(wheel)
	elif _frame == 220:
		var pinch := InputEventMagnifyGesture.new()
		pinch.factor = 1.4
		pinch.position = Vector2(400, 300)
		Input.parse_input_event(pinch)
	elif _frame == 230:
		var pan := InputEventPanGesture.new()
		pan.delta = Vector2(0.0, -2.0)
		Input.parse_input_event(pan)
	elif _frame == 240:
		var plus := InputEventKey.new()
		plus.physical_keycode = KEY_EQUAL
		plus.pressed = true
		Input.parse_input_event(plus)
	elif _frame == 250:
		print("MAP_CHECK zoom after wheel, pinch, pan, plus: ", map._zoom)
		get_tree().quit()
	if _frame in [205, 215, 225, 235, 245]:
		print("MAP_ZOOM frame %d zoom %.3f" % [_frame, map._zoom])
	zooms.clear()


func _physics_process(_delta: float) -> void:
	if _voxel_node != null and not _voxel_node.ground_ready:
		return # (the checks count frames: they start once the voxel ground is there)
	_frame += 1
	if _frame == 2 and OS.has_environment("LAB_FADE_OLD"): # (task 101) the old fade (the leaf cards ignoring it), to compare
		(FloraMeshes.material() as ShaderMaterial).set_shader_parameter("range_fade_dither", 0.0)
	_fly_step(_delta)
	_pop_step()
	if _frame == 3300 and "--frustum-census" in OS.get_cmdline_user_args():
		_frustum_census()
	PlanetLabChecks.frame_step(planet, player, _frame)
	if _map_layers and _frame >= 600 and (_frame - 600) % 400 == 0:
		var which := (_frame - 600) / 400
		if which < 8:
			var key := InputEventKey.new()
			key.physical_keycode = KEY_2 + which
			key.pressed = true
			print("MAP_LAYERS frame ", _frame, " key ", which + 2, " at ", Time.get_ticks_msec(), " ms")
			Input.parse_input_event(key)
		else:
			print("MAP_LAYERS end at ", Time.get_ticks_msec(), " ms")
			get_tree().quit()
	if _frame == 30 and "--fixed-exposure" in OS.get_cmdline_user_args(): # (pictures to compare: auto exposure adapts over the frames elapsed; the saved settings are not touched)
		GraphicsSettings._values[&"auto_exposure"] = false
		GraphicsSettings.apply()
	if _frame == 30:
		for arg in OS.get_cmdline_user_args(): # --tonemapper=N: 0 linear, 1 reinhard, 2 filmic, 3 aces, 4 agx (in memory only)
			if arg.begins_with("--tonemapper="):
				GraphicsSettings._values[&"tone_mapper"] = arg.trim_prefix("--tonemapper=").to_int()
	if _frame == 30 and "--ssao" in OS.get_cmdline_user_args(): # (in memory only)
		GraphicsSettings._values[&"ssao"] = true
		GraphicsSettings.apply()
	if _frame == 30 and "--cloud-shadows" in OS.get_cmdline_user_args(): # (in memory only: the saved settings are not touched)
		GraphicsSettings._values[&"cloud_shadows"] = true
	if _frame == 200 and player != null and _temp_look: # 50 m up in free flight, looking where the last log says (yaw 150.7, pitch -41.5)
		player.set_free_mode(true)
		player.global_position.y += 48.0
		player._look_pitch = deg_to_rad(-41.5)
		player.third_person_arm.rotation.x = player._look_pitch
		player._apply_yaw(deg_to_rad(150.7))
	if _frame == 200 and player != null:
		for arg in OS.get_cmdline_user_args():
			if arg.begins_with("--pose="): # alt,pitch,yaw: the player lifted that many metres in free flight, looking that way (pictures from the air)
				var pose := arg.trim_prefix("--pose=").split_floats(",")
				player.set_free_mode(true)
				player.global_position.y += pose[0]
				player._look_pitch = deg_to_rad(pose[1] if pose.size() > 1 else 0.0)
				player.third_person_arm.rotation.x = player._look_pitch
				player._apply_yaw(deg_to_rad(pose[2] if pose.size() > 2 else 0.0))
			if arg.begins_with("--walk="): # metres: the player moved that far the way it looks (level; after --pose; reaches a coast seen from the start)
				var ahead: Vector3 = -player.global_transform.basis.z
				ahead.y = 0.0
				player.global_position += ahead.normalized() * arg.trim_prefix("--walk=").to_float()
	if _frame == 250 and player != null:
		for arg in OS.get_cmdline_user_args():
			if arg.begins_with("--height-line="): # yaw,metres,step: the planet's exact ground height over the sea level along a line from the player (HEIGHT_LINE d h)
				_height_line(arg.trim_prefix("--height-line=").split_floats(","))
	if _frame == _shot_frame - 5 and player != null and "--verbose-check" in OS.get_cmdline_user_args():
		var env: Environment = planet.atmosphere.environment
		print("AIR_STATE altitude %.0f m underwater %s fog density %.5f colour %s sky_affect %.2f sun_scatter %.2f volumetric %s (%.4f) camera %s" % [
				planet.altitude(), planet.atmosphere.underwater, env.fog_density, env.fog_light_color, env.fog_sky_affect, env.fog_sun_scatter,
				env.volumetric_fog_enabled, env.volumetric_fog_density, get_viewport().get_camera_3d().global_position])
		var sun_to: Vector3 = planet.atmosphere.sun_direction
		print("SUN_YAW %.0f elevation %.0f" % [rad_to_deg(atan2(-sun_to.x, -sun_to.z)), rad_to_deg(asin(clampf(sun_to.y, -1.0, 1.0)))]) # (the yaw for --pose that looks toward the star)
		print("LIGHT_STATE tonemap %d exposure %.2f white %.2f ambient energy %.2f sky share %.2f sun energy %.2f colour %s glow %s ssao %s ssil %s sdfgi %s adjust %s bg energy %.2f" % [
				env.tonemap_mode, env.tonemap_exposure, env.tonemap_white, env.ambient_light_energy, env.ambient_light_sky_contribution,
				planet.atmosphere.sun.light_energy, planet.atmosphere.sun.light_color, env.glow_enabled, env.ssao_enabled, env.ssil_enabled,
				env.sdfgi_enabled, env.adjustment_enabled, env.background_energy_multiplier])
	if "--free-dir-check" in OS.get_cmdline_user_args():
		_free_dir_step()
		return
	if _map_check:
		_map_check_step()
		return
	if _swim_check and _frame == 300:
		var level := planet.water_at_world(player.global_position)
		var afloat: bool = planet.swim != null and planet.swim.swimming
		print("SWIM_CHECK %s swimming=%s water_y=%.2f player_y=%.2f" % ["PASS" if afloat and absf(
				player.global_position.y - level) < 2.5 else "FAIL", afloat, level,
				player.global_position.y])
		get_tree().quit()
	if _ik_soak != null and player != null:
		_ik_soak_step()
		return
	if _walking and player != null:
		_walk_step()
		if "--tris" in OS.get_cmdline_user_args() and _frame == _shot_frame - 1:
			_print_triangle_groups()
		if _shot != "" and _frame == _shot_frame: # (a picture of a walk, LAB_PLAIN for the sand)
			get_viewport().get_texture().get_image().save_png(_shot)
			get_tree().quit()
		return
	if _weather_name != "" and _frame == 30:
		var state: int = ["CLEAR", "CLOUDY", "RAIN", "STORM", "FOG", "SNOW"].find(_weather_name.to_upper())
		if state >= 0:
			planet.weather_override = state
			planet.weather.snap(state)
	if _report_fps and _frame % 60 == 0: # no cap, to see what the frames cost
		DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
		Engine.max_fps = 0
	if _climb > 0.0 and _frame == 600 and player != null:
		player.process_mode = Node.PROCESS_MODE_DISABLED
		player.global_position.y += _climb
		player.head.rotation.x = -1.0 # look down
	if _frame == 3200 and "--probe" in OS.get_cmdline_user_args() and _probe_frame < 0 and player != null: # (a test: start the probe by itself)
		player.process_mode = Node.PROCESS_MODE_DISABLED # (frozen: the walker settles for a long while)
		player.hud.call(&"_on_perf_detail_toggled", true)
		_probe_start()
	if _frame >= 2400 and _frame < 3400 and "--gpu-trace" in OS.get_cmdline_user_args(): # (a test: the GPU time of every frame, to look for a rhythm)
		if _frame == 2400:
			player.hud.call(&"_on_perf_detail_toggled", true)
		print("GPUTRACE %d %.2f %.2f" % [_frame, RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid()), get_process_delta_time() * 1000.0])
		if _frame % 20 == 0:
			print("GPUKINDS %d %s" % [_frame, _kind_triangles()])
			var passes: Dictionary = player.hud.get(&"_gpu_passes")
			var line := "GPUPASSES %d" % _frame
			for key in ["Render Opaque Pass", "Render Depth Pre-Pass", "Render Directional/Spot Shadows", "Render 3D Transparent Pass"]:
				for name in passes.keys():
					if String(name).begins_with(key.left(18)):
						line += " %s=%.1f" % [String(name).left(14), passes[name]]
			print(line, " tris=", RenderingServer.viewport_get_render_info(get_viewport().get_viewport_rid(), RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME), " calls=", RenderingServer.viewport_get_render_info(get_viewport().get_viewport_rid(), RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME))
		if _frame == 3399:
			get_tree().quit()
	if OS.has_environment("LAB_TONE_PAIR"): # (a test, task 101: the same view with our filmic tone mapper and with the village article's AgX values, two pictures)
		var tone_prefix := OS.get_environment("LAB_TONE_PAIR")
		if _frame == 2650:
			get_viewport().get_texture().get_image().save_png(tone_prefix + "_filmic.png")
		if _frame == 2651:
			var environment: Environment = planet.atmosphere.environment
			var parts := OS.get_environment("LAB_TONE").split(",") # "4,1.12,1.32": mapper, exposure, AgX contrast
			environment.tonemap_mode = int(parts[0]) as Environment.ToneMapper
			environment.tonemap_exposure = float(parts[1])
			environment.tonemap_agx_contrast = float(parts[2])
			GraphicsSettings._values[&"tone_mapper"] = int(parts[0]) # (in memory only; the atmosphere re-applies the mapper from it)
		if _frame == 2750:
			get_viewport().get_texture().get_image().save_png(tone_prefix + "_agx.png")
			get_tree().quit()
	if OS.has_environment("LAB_SHADOW_TEST") and _frame >= 2400: # (a test: what the shadow filter and the shadow map size cost, one run, 80 frames each, the last 40 kept)
		var configs := [[3, 4096], [1, 4096], [5, 4096], [3, 2048], [3, 8192], [0, 4096], [3, 4096]]
		var step := (_frame - 2400) / 80
		var local := (_frame - 2400) % 80
		if step >= configs.size():
			get_tree().quit()
		else:
			if local == 0:
				RenderingServer.directional_soft_shadow_filter_set_quality(configs[step][0] as RenderingServer.ShadowQuality)
				RenderingServer.directional_shadow_atlas_set_size(configs[step][1], true)
				if step == 0:
					player.hud.call(&"_on_perf_detail_toggled", true)
				_probe_samples.clear()
			if local >= 40:
				_probe_samples.append(RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid()))
			if local == 79:
				var total := 0.0
				for value in _probe_samples:
					total += value
				print("SHADOW_TEST filter=%d atlas=%d gpu=%.2f" % [configs[step][0], configs[step][1], total / maxf(_probe_samples.size(), 1)])
	if _frame == 700 and "--tree-lods" in OS.get_cmdline_user_args(): # (a test, task 101: triangles of the trees at lod 0..5, and the far mesh)
		var tree_registry: Object = planet.noise.get("species")
		var shown := 0
		for one: Object in tree_registry.get("species"):
			if not bool(one.call("is_tree")) or shown >= 12:
				continue
			shown += 1
			var counts: Array[int] = []
			for lod in 6:
				counts.append(_mesh_triangles(tree_registry.call("mesh", int(one.get("id")), 0, true, lod)))
			print("TREE_LODS id=%d form=%s lod0..5 = %s far=%d" % [int(one.get("id")), str(one.get("form")), str(counts), _mesh_triangles(tree_registry.call("far_mesh", int(one.get("id")), 0))])
		get_tree().quit()
	if _frame == 700 and "--plant-lods" in OS.get_cmdline_user_args(): # (a test, task 101: triangles of each small plant species at lod 0..3)
		var registry: Object = planet.noise.get("species")
		var totals := [0, 0, 0, 0]
		var lines: Array[String] = []
		for one: Object in registry.get("species"):
			if bool(one.call("is_tree")):
				continue
			var counts: Array[int] = []
			for lod in 4:
				var mesh: Mesh = registry.call("mesh", int(one.get("id")), 0, true, lod)
				counts.append(_mesh_triangles(mesh))
				totals[lod] += counts[lod]
			lines.append("PLANT_LODS id=%d layer=%d form=%s h=%.2f tris lod0..3 = %s" % [int(one.get("id")), int(one.call("layer")), str(one.get("form")), (registry.call("mesh", int(one.get("id")), 0, true, 0) as Mesh).get_aabb().size.y, str(counts)])
		for line in lines:
			print(line)
		print("PLANT_LODS totals ", totals)
		get_tree().quit()
	if OS.has_environment("LAB_LOD_PAIR"): # (a test: the same view before and after the small plants get automatic mesh levels, two pictures)
		var prefix := OS.get_environment("LAB_LOD_PAIR")
		if _frame == 3100:
			player.process_mode = Node.PROCESS_MODE_DISABLED # (the walker still settles for a long while after the start: freeze it, the view must not move)
			player.hud.call(&"_on_perf_detail_toggled", true)
		if _frame == 3140:
			if OS.has_environment("LAB_SPLIT"):
				_probe_tree_split(float(OS.get_environment("LAB_SPLIT")), false)
			else:
				_grass_steps_old(true)
		if _frame == 3200:
			get_viewport().get_texture().get_image().save_png(prefix + "_before.png")
		if _frame == 3201:
			if OS.has_environment("LAB_SPLIT"):
				_probe_tree_split(float(OS.get_environment("LAB_SPLIT")), true)
			else:
				_grass_steps_old(false)
		if _frame == 3300:
			get_viewport().get_texture().get_image().save_png(prefix + "_after.png")
			get_tree().quit()
	if OS.has_environment("LAB_TINY_LOD") and _frame >= 2000 and _frame % 60 == 0: # (a test: the small plants with automatic mesh levels of detail, for a picture)
		_probe_lods("tiny", true)
	if _probe_frame >= 0:
		_probe_step()
	if _hide != "" and _frame % 60 == 0:
		_hide_kind()
	if _no_shadow and _frame % 60 == 0:
		planet.atmosphere.sun.shadow_enabled = false
	if _report_fps and _frame == 900:
		_print_triangle_groups()
	if _report_fps and _frame % 300 == 0:
		var vp := get_viewport().get_viewport_rid()
		var visible := RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE
		var calls := RenderingServer.viewport_get_render_info(vp, visible,
				RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME)
		var prims := RenderingServer.viewport_get_render_info(vp, visible,
				RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME)
		var cpu := Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0
		RenderingServer.viewport_set_measure_render_time(vp, true)
		print(("FPS frame=%d fps=%d alt=%d tiles=%d draw_calls=%d primitives=%d "
				+ "process_ms=%.1f render_cpu_ms=%.1f render_gpu_ms=%.1f mem_mb=%.0f video_mb=%.0f") % [
				_frame, Engine.get_frames_per_second(), planet.altitude(), planet.surface.tiles.size(),
				calls, prims, cpu, RenderingServer.viewport_get_measured_render_time_cpu(vp),
				RenderingServer.viewport_get_measured_render_time_gpu(vp),
				Performance.get_monitor(Performance.MEMORY_STATIC) / 1048576.0,
				Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / 1048576.0])
		print("PLANT_COLLIDERS ", PlanetLabChecks.plant_shapes(planet.surface))
		print("HITCH worst_frame=%.1f ms, frames over 33 ms: %d" % [_worst_frame * 1000.0,
				_slow_frames])
		_worst_frame = 0.0
		_slow_frames = 0
	if _planet_page and _frame == 30:
		player.hud.debug_overlay.show()
		for button in player.hud.find_children("*", "Button", true, false):
			if (button as Button).text == "Planet":
				(button as Button).pressed.emit()
	for arg in OS.get_cmdline_user_args(): # --close-map=N closes the map at frame N (map first)
		if arg.begins_with("--close-map=") and _frame == arg.trim_prefix("--close-map=").to_int():
			planet.map.toggle()
	if _show_map and _frame == 30:
		planet.map.show_zoom(_map_zoom)
		planet.map.show_globe("--map-globe" in OS.get_cmdline_user_args())
		planet.map.select_layer(_map_layer)
	if _shot != "" and _frame == _shot_frame:
		var animals := 0
		for animal in planet.fauna.get_children():
			if (animal as Node3D).visible:
				animals += 1
		print("ANIMALS visible: %d" % animals)
		get_viewport().get_texture().get_image().save_png(_shot)
		get_tree().quit()
	if not _checking or player == null:
		return
	# let the player land, then walk 60 m at a time along the world's +X, building as we go
	if _frame < 60: return
	_settle += 1
	if not _placed and _settle == 10: # the new colliders are in: stand on the ground there
		if "--verbose-check" in OS.get_cmdline_user_args():
			var near := INF
			var count := 0
			for tile: PlanetTile in planet.surface.tiles.values():
				if tile.has_collider:
					count += 1
					near = minf(near, (tile.global_position - player.global_position).length())
			print("  placing: colliders=%d nearest=%.1f m ray_y=%.2f player=%s" % [count, near,
					_ground_y(), player.global_position])
		player.global_position.y = _ground_y() + 1.0
		player.velocity = Vector3.ZERO
		_placed = true
	if _settle < 30: return
	# how far the player is above the planet's ground by the noise itself (not by physics): near 0
	# when the frame, the tiles and the colliders all agree
	var at := planet.planet_position().normalized()
	var above := planet.altitude() - planet.noise.height(at.x, at.y, at.z)
	_worst_height = maxf(_worst_height, absf(above))
	if not player.is_on_floor():
		_floor_misses += 1
	if "--verbose-check" in OS.get_cmdline_user_args():
		print("step %d y=%.2f vy=%.2f floor=%s alt=%.1f" % [_step, player.global_position.y,
				player.velocity.y, player.is_on_floor(), planet.altitude()])
	if _step >= 40:
		var up_error := rad_to_deg(player.global_basis.y.angle_to(Vector3.UP))
		var altitude := planet.altitude()
		var verdict := "PASS" if _worst_height < 3.0 else "FAIL"
		print("PLANET_CHECK %s steps=%d walked=%.0f m rebases=%d tiles=%d off_floor=%d" % [
				verdict, _step, _walked, planet.rebases, planet.surface.tiles.size(), _floor_misses])
		print("  worst_gap=%.2f m world_pos=%.0f up_error=%.2f deg altitude=%.1f m" % [
				_worst_height, player.global_position.length(), up_error, altitude])
		get_tree().quit()
		return
	_settle = 0
	_step += 1
	var step := Vector3(59.3, 0.0, 0.41) # not on a tile seam (a ray can slip through)
	player.global_position += step
	_walked += step.length()
	player.global_position.y += 60.0
	planet.update_now()
	planet.build_now()
	_placed = false


## The world height of the ground under the player, by asking physics (trunks are skipped).
func _ground_y() -> float:
	var query := PhysicsRayQueryParameters3D.create(player.global_position + Vector3.UP * 100.0,
			player.global_position + Vector3.DOWN * 200.0, 1)
	var skipped: Array[RID] = []
	for attempt in 12:
		query.exclude = skipped
		var hit := get_world_3d().direct_space_state.intersect_ray(query)
		if hit.is_empty():
			return player.global_position.y
		var body := hit["collider"] as Node
		if body.name != "Plants":
			return (hit["position"] as Vector3).y
		skipped.append(hit["rid"] as RID)
	return player.global_position.y


## The Foot IK soak (PlanetIKSoak): after a minute for the ground to settle the player is driven through a script of moves, and at the end the audit's
## summary is printed (IK_SOAK).
func _ik_soak_step() -> void:
	if _frame == 60:
		_ik_soak.only = _ik_soak_only
		if not _ik_soak.start(player, planet, _ik_soak_log):
			get_tree().quit()
			return
		_ik_soak.mark_start()
	if _frame > 60:
		_ik_soak.drive(_frame)
	if _ik_soak.finished():
		_ik_soak.summary()
		get_tree().quit()


## Holds the player's forward and sprint keys and watches how the walk goes (real physics, the
## real player: the planet turns under it every 80 m).
func _walk_step() -> void:
	# (task 101) --walk-from=N: the walk/flight starts at frame N (the planet needs to finish loading first, for a video); --fly-height=M: the flight holds M metres over the ground
	var from := 60
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--walk-from="):
			from = arg.trim_prefix("--walk-from=").to_int()
	if _frame == from:
		Input.action_press(&"move_forward")
		Input.action_press(&"sprint")
		if _flying:
			player.set_free_mode(true)
			player.free_mode_speed = 100.0
			for arg in OS.get_cmdline_user_args():
				if arg.begins_with("--fly-speed="): # metres a second (the sprint doubles it)
					player.free_mode_speed = arg.trim_prefix("--fly-speed=").to_float()
			for arg in OS.get_cmdline_user_args():
				if arg.begins_with("--fly-height="):
					player.free_mode_min_height = arg.trim_prefix("--fly-height=").to_float()
			Input.action_press(&"jump" if "--fly-up" in OS.get_cmdline_user_args() else &"crouch") # dive: the flight must hold off the ground (--fly-up: climb instead)
		_walk_start = planet.planet_position()
	if _frame <= from: return
	if "--flora-log" in OS.get_cmdline_user_args() and _frame % 60 == 0: # how many tiles have plants (a drop between lines = trees vanishing)
		var with_plants := 0
		var nodes := 0
		for tile: PlanetTile in planet.surface.tiles.values():
			var holder := tile.plant_holder as Node
			if holder != null:
				with_plants += 1
				nodes += holder.get_child_count()
		print("FLORA frame=%d tiles=%d with_plants=%d plant_nodes=%d fps=%d" % [_frame, planet.surface.tiles.size(), with_plants, nodes, Engine.get_frames_per_second()])
		print("FLORA_KEEPUP ", planet.surface.flora_report())
	if player.is_on_floor():
		_walk_floor += 1
	if "--verbose-check" in OS.get_cmdline_user_args() and _frame % 60 == 0:
		var touching := ""
		for index in player.get_slide_collision_count():
			var hit := player.get_slide_collision(index)
			touching += " %s n=%s" % [(hit.get_collider() as Node).name, hit.get_normal().snapped(
					Vector3.ONE * 0.01)]
		print("walk %d: pos %s floor %s%s" % [_frame, player.global_position.snapped(
				Vector3.ONE * 0.01), player.is_on_floor(), touching])
	# a tree or a rock in the way: sidestep it (left, then right, jumping), like a person would
	if _frame % 120 == 0:
		var here := planet.planet_position()
		_stuck = here.distance_to(_last_here) < 1.5
		_last_here = here
		for action in [&"move_right", &"move_left", &"jump"]:
			Input.action_release(action)
		if _stuck:
			_stuck_count += 1
			if _stuck_count % 3 == 0: # wedged between trunks: lift the player out of it
				player.global_position += Vector3(3.0, 1.0, 3.0)
			_side = 1 - _side
			Input.action_press(&"move_right" if _side == 0 else &"move_left")
			Input.action_press(&"jump")
	var at := planet.planet_position().normalized()
	var above := planet.altitude() - planet.noise.height(at.x, at.y, at.z)
	_walk_worst = maxf(_walk_worst, absf(above))
	if player.process_mode != Node.PROCESS_MODE_DISABLED: _fly_lowest = minf(_fly_lowest, above)
	if _flying and _frame % 300 == 0:
		print("FLY_RAY below=%.1f m (the clearance is %.0f)" % [player.free_mode_ray_distance, player.free_mode_clearance])
	if _frame >= from + 90 * 60:
		var travelled := planet.planet_position().distance_to(_walk_start)
		var verdict := "PASS" if travelled > 150.0 and _walk_worst < 4.0 else "FAIL"
		if _flying:
			var held_off := _fly_lowest > player.free_mode_min_height - 0.5
			verdict = "PASS" if travelled > 10000.0 and held_off else "FAIL"
		print("WALK_CHECK %s travelled=%.0f m rebases=%d on_floor=%.0f%% worst_above_ground=%.2f m "
				% [verdict, travelled, planet.rebases, 100.0 * float(_walk_floor) / float(_frame - 60),
				_walk_worst] + "world_pos=%.0f lowest=%.2f m" % [player.global_position.length(),
				_fly_lowest])
		print("HITCH worst_frame=%.1f ms, frames over 33 ms: %d" % [_worst_frame * 1000.0, _slow_frames])
		get_tree().quit()


## A direction over open sea a few metres deep, near the planet's spawn.
func _find_sea(noise: PlanetNoise) -> Vector3:
	var spawn := noise.find_spawn()
	for index in 4000:
		var angle := float(index) * 2.399963
		var reach := 0.002 + 0.0000025 * float(index)
		var around := spawn.cross(Vector3.UP).normalized() * cos(angle) + spawn.cross(
				spawn.cross(Vector3.UP)).normalized() * sin(angle)
		var dir := (spawn + around * reach * 40.0).normalized()
		var height := noise.height(dir.x, dir.y, dir.z)
		if height < -4.0 and height > -14.0:
			return dir
	return spawn


## --free-dir-check: free flight in several look directions and keys; FREE_DIR lines give the angle between where the player
## went (over the planet, turned into the world) and where the key should take it by the camera on screen.
var _fd := {}
const FREE_DIR_CASES := [ # yaw step (degrees), pitch (degrees), action
	[0.0, 0.0, &"move_forward"], [90.0, 0.0, &"move_forward"], [90.0, -40.0, &"move_forward"], [90.0, 50.0, &"move_forward"],
	[45.0, 0.0, &"move_right"], [0.0, 0.0, &"move_back"], [120.0, -70.0, &"move_forward"], [0.0, 20.0, &"move_left"],
	[0.0, 0.0, &"jump"], [0.0, -30.0, &"crouch"]]
func _free_dir_step() -> void:
	const SPAN := 150
	var index := (_frame - 120) / SPAN
	var within := (_frame - 120) % SPAN
	if _frame == 60:
		for arg in OS.get_cmdline_user_args():
			if arg.begins_with("--free-dir-alt="): # (lifted there: the flight high over the planet)
				player.set_free_mode(true)
				player.global_position.y += arg.trim_prefix("--free-dir-alt=").to_float()
	if _frame < 120:
		return
	if index >= FREE_DIR_CASES.size():
		get_tree().quit()
		return
	var case: Array = FREE_DIR_CASES[index]
	var action: StringName = case[2]
	if within == 0:
		player.set_free_mode(true)
		player.free_mode_speed = 100.0
		player._apply_yaw(deg_to_rad(case[0]))
		player._look_pitch = deg_to_rad(case[1])
		player.third_person_arm.rotation.x = player._look_pitch
	elif within == 20:
		Input.action_press(action)
	elif within == 30:
		_fd = {"from": planet.planet_position()}
	elif within == SPAN - 10:
		var went: Vector3 = (planet.frame.rot as Basis) * (planet.planet_position() - (_fd["from"] as Vector3))
		var view := get_viewport().get_camera_3d()
		var forward := -view.global_basis.z
		var flat := Basis.looking_at(forward, Vector3.UP)
		var wanted := {&"move_forward": forward, &"move_back": -forward, &"move_right": flat.x, &"move_left": -flat.x,
				&"jump": Vector3.UP, &"crouch": Vector3.DOWN}
		var off := rad_to_deg(went.normalized().angle_to(wanted[action]))
		print("FREE_DIR %s yaw+%d pitch %d %s: went %s (%.0f m), wanted %s, off by %.1f deg, altitude %.0f m, camera %s" % [
				"ok" if off < 3.0 else "WRONG", int(case[0]), int(case[1]), action, went.normalized().snapped(Vector3.ONE * 0.01),
				went.length(), (wanted[action] as Vector3).snapped(Vector3.ONE * 0.01), off, planet.altitude(), view.name])
		Input.action_release(action)


func _height_line(spec: PackedFloat64Array) -> void:
	var frame := planet.frame
	var anchor := Vector3(frame.anchor[0], frame.anchor[1], frame.anchor[2])
	var inverse: Basis = (frame.rot as Basis).inverse()
	var yaw := deg_to_rad(spec[0])
	var ahead := Vector3(-sin(yaw), 0.0, -cos(yaw))
	var step := spec[2] if spec.size() > 2 else 2.0
	var radius: float = planet.settings.radius
	var sea: float = planet.settings.sea_level
	var out := PackedStringArray()
	var d := 0.0
	while d <= spec[1]:
		var world := player.global_position + ahead * d
		var planet_point: Vector3 = inverse * (world - frame.origin_w) + anchor
		var dir := planet_point.normalized()
		out.append("%.0f:%.3f" % [d, planet.noise.height(dir.x, dir.y, dir.z) - sea])
		d += step
	print("HEIGHT_LINE yaw=%.0f " % spec[0], " ".join(out))


# --fly-test=speed,seconds: from frame 300 the player flies level (free mode, at that many m/s along the way it looks) for that long, then stops; once a second
# FLY prints the voxel engine's tasks, the tiles and the fps, and FLY_DRAINED how long after the stop the voxel tasks took to run out (is the streaming
# working on the places the player only passed over?)
var _fly_spec := PackedFloat64Array()
var _fly_started := -1.0
var _fly_stopped := -1.0
var _fly_last := 0.0
var _fly_quiet := 0.0
var _fly_peak := 0


## --frustum-census (task 101): of the multimesh nodes the engine draws (in their range, their box touching the view), how many instances and triangles are really inside the
## camera's view? (A node is drawn whole: every instance in it is sent to the GPU, only the clipping removes the ones outside.) FRUSTUM_CENSUS per size kind.
func _frustum_census() -> void:
	var eye := get_viewport().get_camera_3d()
	var rows := {}
	for node in planet.find_children("*", "MultiMeshInstance3D", true, false):
		var instance := node as MultiMeshInstance3D
		if instance.multimesh == null or instance.multimesh.mesh == null or not instance.is_visible_in_tree() or not instance.visible:
			continue
		var away := eye.global_position.distance_to(instance.global_position)
		if (instance.visibility_range_end > 0.0 and away >= instance.visibility_range_end + instance.visibility_range_end_margin) or away < instance.visibility_range_begin - instance.visibility_range_begin_margin:
			continue
		var tris := _mesh_triangles(instance.multimesh.mesh)
		var count := instance.multimesh.visible_instance_count
		if count < 0:
			count = instance.multimesh.instance_count
		var inside := 0
		for index in count:
			var at := instance.global_transform * instance.multimesh.get_instance_transform(index).origin
			if eye.is_position_in_frustum(at + Vector3.UP * 2.0) or eye.is_position_in_frustum(at):
				inside += 1
		if inside == 0:
			continue # (the node is probably culled whole: its box does not touch the view)
		var kind := _size_kind(instance)
		var row: Array = rows.get(kind, [0, 0, 0, 0, 0])
		row[0] += 1
		row[1] += count
		row[2] += inside
		row[3] += tris * count
		row[4] += tris * inside
		rows[kind] = row
	for kind in rows:
		var row: Array = rows[kind]
		print("FRUSTUM_CENSUS %s nodes=%d instances_sent=%d in_view=%d (%.0f %%) tris_sent=%.1f M in_view_tris=%.1f M" % [kind, row[0], row[1], row[2], 100.0 * row[2] / maxf(row[1], 1.0), row[3] / 1.0e6, row[4] / 1.0e6])


var _pop_state := {}
var _pop_counts := {}
var _pop_log_lines := 0


## --pop-log (task 101): while the player flies, every big tree node that goes in or out of its visibility range (as the engine decides it: the distance of the node's box
## centre against begin/end) is logged: kind, trees in the node, the node's size, the distance. Summary POP_SUMMARY at the end of the flight.
func _pop_step() -> void:
	if player == null or _frame < 400 or not "--pop-log" in OS.get_cmdline_user_args():
		return
	var eye := get_viewport().get_camera_3d()
	if eye == null:
		return
	for node in planet.find_children("*", "MultiMeshInstance3D", true, false):
		var instance := node as MultiMeshInstance3D
		if instance.multimesh == null or instance.multimesh.mesh == null or not instance.is_visible_in_tree():
			continue
		var mesh_height := instance.multimesh.mesh.get_aabb().size.y
		if mesh_height < 12.0:
			continue
		var box := instance.global_transform * instance.get_aabb()
		var away := eye.global_position.distance_to(box.get_center())
		var inside := away >= instance.visibility_range_begin and (instance.visibility_range_end <= 0.0 or away < instance.visibility_range_end)
		var id := instance.get_instance_id()
		if _pop_state.has(id) and _pop_state[id] != inside:
			var kind := _size_kind(instance)
			var key := "%s %s" % [kind, "in" if inside else "out"]
			_pop_counts[key] = int(_pop_counts.get(key, 0)) + 1
			var count := instance.multimesh.instance_count
			var entry := "%s trees=%d box=%.0fx%.0f m away=%.0f begin=%.0f end=%.0f fade=%d margins %.0f/%.0f" % [key, count, box.size.x, box.size.z, away,
					instance.visibility_range_begin, instance.visibility_range_end, instance.visibility_range_fade_mode,
					instance.visibility_range_begin_margin, instance.visibility_range_end_margin]
			# (a tree that goes out while a tree of the node is much nearer than the range end: the node's box centre is far, a tree of it is near)
			if kind == "near_tree" and not inside and count <= 8:
				var nearest := INF
				for index in count:
					var at := instance.global_transform * instance.multimesh.get_instance_transform(index).origin
					nearest = minf(nearest, eye.global_position.distance_to(at))
				if nearest < instance.visibility_range_end * 0.8 and instance.visibility_range_end > 0.0:
					print("POP_NEAR f=%d a tree of the node is at %.0f m, the node's centre at %.0f m, range end %.0f m, trees %d" % [_frame, nearest, away, instance.visibility_range_end, count])
			if _pop_log_lines < 60:
				_pop_log_lines += 1
				print("POP f=%d %s" % [_frame, entry])
		_pop_state[id] = inside
	if _frame % 600 == 0:
		print("POP_SUMMARY f=%d %s" % [_frame, _pop_counts])


func _fly_step(delta: float) -> void:
	if player == null or _frame < 300:
		return
	if _fly_spec.is_empty():
		for arg in OS.get_cmdline_user_args():
			if arg.begins_with("--fly-test="):
				_fly_spec = arg.trim_prefix("--fly-test=").split_floats(",")
		if _fly_spec.is_empty():
			_fly_spec = PackedFloat64Array([0.0])
	if _fly_spec.size() < 2:
		return
	var now := Time.get_ticks_msec() / 1000.0
	if _fly_started < 0.0:
		_fly_started = now
		player.set_free_mode(true)
		for arg in OS.get_cmdline_user_args(): # --fly-lift=M: up that many metres first (a path that does not follow the ground: the same on every run)
			if arg.begins_with("--fly-lift="):
				var frame_now := planet.frame
				var up_now: Vector3 = (frame_now.rot as Basis) * (((frame_now.rot as Basis).inverse() * (player.global_position - frame_now.origin_w) + Vector3(frame_now.anchor[0], frame_now.anchor[1], frame_now.anchor[2])).normalized())
				player.global_position += up_now * arg.trim_prefix("--fly-lift=").to_float()
		print("FLY start at %.1f s (engine frame %d): %.0f m/s for %.0f s" % [now, Engine.get_frames_drawn(), _fly_spec[0], _fly_spec[1]])
	var flying := now - _fly_started < _fly_spec[1]
	if flying:
		var frame := planet.frame
		var inverse: Basis = (frame.rot as Basis).inverse()
		var anchor := Vector3(frame.anchor[0], frame.anchor[1], frame.anchor[2])
		var altitude_before: float = planet.altitude()
		var ahead: Vector3 = -player.global_transform.basis.z
		var up_world: Vector3 = (frame.rot as Basis) * ((inverse * (player.global_position - frame.origin_w) + anchor).normalized())
		ahead = (ahead - up_world * ahead.dot(up_world)).normalized()
		player.global_position += ahead * float(_fly_spec[0]) * delta
		player.global_position += up_world * (altitude_before - float(planet.altitude()))
	elif _fly_stopped < 0.0:
		_fly_stopped = now
		print("FLY stop at %.1f s" % now)
	var tasks: int = _voxel_node._tasks() if _voxel_node != null else -1
	_fly_peak = maxi(_fly_peak, tasks)
	if now - _fly_last >= 1.0:
		_fly_last = now
		var since := int(now - _fly_started)
		if _voxel_node != null and since in [3, 19, 40, 80, 120]:
			var engine: Object = Engine.get_singleton("VoxelEngine")
			print("FLY_STATS t=%d engine=%s" % [since, engine.call("get_stats")])
			print("FLY_STATS t=%d ground=%s" % [since, _voxel_node._terrain.call("get_statistics")])
		print("FLY t=%.0f flying=%s tasks=%d peak=%d tiles=%d fps=%d altitude=%.0f" % [now - _fly_started, flying, tasks, _fly_peak,
				planet.surface.tiles.size(), Engine.get_frames_per_second(), planet.altitude()])
	if _fly_stopped >= 0.0:
		_fly_quiet = _fly_quiet + delta if tasks == 0 else 0.0
		if _fly_quiet > 2.0:
			print("FLY_DRAINED %.1f s after the stop (peak tasks %d)" % [now - _fly_stopped, _fly_peak])
			get_tree().quit()
		elif now - _fly_stopped > 240.0:
			print("FLY_NOT_DRAINED after 240 s: tasks %d" % tasks)
			get_tree().quit()
