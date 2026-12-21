extends Node
## Builds the whole GVHMR pack as an AnimationLibrary on two characters (GvhmrPack.add_to) and checks every ok/usable clip arrived
## with tracks, a sane length and a hips position track near the floor; prints GVHMR_LIBRARY_CHECK PASS/FAIL and the time taken.
##   godot --headless --path . res://tests/manual/animation/gvhmr_library_check.tscn

const TARGETS := [
	"res://assets/models/mixamo_characters/Y Bot.character.json",
	"res://assets/models/pistol_starter/MotusMan/MotusMan_v55.character.json",
]


func _ready() -> void:
	var failures := 0
	for path: String in TARGETS:
		var manifest: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(path))
		var root: Node = (load(manifest["model_path"]) as PackedScene).instantiate()
		add_child(root)
		var skeleton := root.find_child("Skeleton3D", true, false) as Skeleton3D
		if not _neutral_torso(skeleton, manifest["humanoid_map"]):
			failures += 1
		var started := Time.get_ticks_msec()
		var library := AnimationLibrary.new()
		var added := GvhmrPack.add_to(library, skeleton, manifest["humanoid_map"])
		var seconds := (Time.get_ticks_msec() - started) / 1000.0
		var wanted := 0
		for entry: Dictionary in GvhmrPack.catalog():
			if entry["rating"] in ["ok", "usable"]:
				wanted += 1
		var bad := 0
		for name in library.get_animation_list():
			var animation := library.get_animation(name)
			var hips_height := -1.0
			for track in animation.get_track_count():
				if animation.track_get_type(track) == Animation.TYPE_POSITION_3D:
					hips_height = (animation.track_get_key_value(track, animation.track_get_key_count(track) / 2) as Vector3).y
					break
			var low_ok := String(name).contains("Slide") or String(name).contains("Roll") or String(name).contains("Cover") # (a body lying on the ground, or crouched behind cover, has its hips under 0.3 m)
			var high_ok := String(name).contains("Monkey") # (a body hanging from overhead bars: the hips are 2.5 m up)
			if animation.length < 1.0 or animation.get_track_count() < 20 or (hips_height < 0.3 and not low_ok) or (hips_height > 2.5 and not high_ok):
				bad += 1
				print("  BAD ", name, " length ", animation.length, " tracks ", animation.get_track_count(), " hips y ", hips_height)
		print("%s: %d/%d clips in %.1f s, %d bad" % [manifest.get("display_name", path), added, wanted, seconds, bad])
		if added != wanted or bad > 0:
			failures += 1
		root.queue_free()
	print("GVHMR_LIBRARY_CHECK ", "PASS" if failures == 0 else "FAIL (%d)" % failures)
	get_tree().quit()


## With zero source motion, a different spine curve or collar slope must
## never bend the target out of its own rest pose.
func _neutral_torso(skeleton: Skeleton3D, bone_map: Dictionary) -> bool:
	var source := GvhmrPack.dir() + "json/HY_HangIdleA_s0.json"
	var data: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(source))
	var zero: Array = []
	zero.resize(22 * 3)
	zero.fill(0.0)
	data["frames"] = 2
	data["rotations"] = [zero, zero]
	data["transl"] = [[0, 0, 0], [0, 0, 0]]
	var path := "user://neutral_torso_%d.json" % OS.get_process_id()
	var file := FileAccess.open(path, FileAccess.WRITE)
	if file == null:
		return false
	file.store_string(JSON.stringify(data))
	file.close()
	var clip := GvhmrPack.retarget(path, skeleton, bone_map, {})
	DirAccess.remove_absolute(ProjectSettings.globalize_path(path))
	for role: String in ["Hips", "Spine", "Spine1", "Spine2", "Neck", "Head",
			"LeftShoulder", "RightShoulder"]:
		var bone := skeleton.find_bone(bone_map[role])
		var track := clip.find_track(NodePath("%s:%s" % [skeleton.name, bone_map[role]]),
				Animation.TYPE_ROTATION_3D)
		if bone < 0 or track < 0:
			print("  Missing neutral pose track for ", role)
			return false
		var rest := skeleton.get_bone_rest(bone).basis.get_rotation_quaternion()
		if rest.angle_to(clip.rotation_track_interpolate(track, 0.0)) > deg_to_rad(0.1):
			print("  Neutral pose distorted at ", role)
			return false
	return true
