"""Writes assets/models/humans/{male,female}_eye_shapes.json from tools/blender/landmarks/*_landmarks.json (plain Python, no Blender).

The eyes are generated at run time by the native HumanEyes class (task 105 follow-up) instead of being stored as 2.6 MB glbs: it needs only where each
body blend shape moves the two eyeball centres. Godot space (x, z, -y), metres rounded to 0.1 mm. Same rule as the old tools/blender/make_eyes.py: the shape
moves a sphere by (the shape's helper-eyeball centre - the basis one); the size / squash per shape key is a constant table in the native code.
Run: python tools/blender/eye_shapes.py
"""
import json
import os

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
EYE_RADIUS_SCALE = 0.9


def godot(p):
	return [round(p[0], 4), round(p[2], 4), round(-p[1], 4)]


def delta(new, old):
	return [round(new[0] - old[0], 4), round(new[2] - old[2], 4), round(-(new[1] - old[1]), 4)]


for name in ("male", "female"):
	with open(os.path.join(ROOT, "tools/blender/landmarks/%s_landmarks.json" % name)) as handle:
		landmarks = json.load(handle)
	basis = landmarks["basis"]
	shapes = {}
	for key, centres in landmarks.items():
		if key in ("basis", "eye_radius") or key.startswith("lash_"):
			continue
		entry = {}
		for side, tag in (("eye_l", "l"), ("eye_r", "r")):
			c_new = centres.get(side + "_helper", centres[side])
			c_old = basis.get(side + "_helper", basis[side])
			entry[tag] = delta(c_new, c_old)
		shapes[key] = entry
	out = {"radius": round(landmarks["eye_radius"] * EYE_RADIUS_SCALE, 5), "left": godot(basis["eye_l"]), "right": godot(basis["eye_r"]), "shapes": shapes}
	path = os.path.join(ROOT, "assets/models/humans/%s_eye_shapes.json" % name)
	with open(path, "w") as handle:
		json.dump(out, handle, separators=(",", ":"))
	print(path, len(shapes), "shapes", os.path.getsize(path), "bytes")
