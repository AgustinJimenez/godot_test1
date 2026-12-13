"""Adds fixed rotations to SMPL-X joints of a clip json, on every frame: a quick posture correction baked into the clip.
  python tools/gvhmr/adjust_joints.py clip.json joint:x,y,z [joint:x,y,z ...]
joint is the SMPL-X name from the json ("spine1", "neck", "left_shoulder"...); x, y, z are degrees about the joint's parent axes (x across the body, y up, z forward in the
rest pose), applied on top of what the frame already has."""
import json
import sys

import numpy as np
from scipy.spatial.transform import Rotation as R

path = sys.argv[1]
d = json.load(open(path, encoding="utf-8"))
names = d["names"]
rot = np.array(d["rotations"]).reshape(len(d["rotations"]), -1, 3)
for spec in sys.argv[2:]:
    joint, values = spec.split(":")
    x, y, z = (float(v) for v in values.split(","))
    j = names.index(joint)
    offset = R.from_euler("xyz", [x, y, z], degrees=True)
    rot[:, j] = (offset * R.from_rotvec(rot[:, j])).as_rotvec()
d["rotations"] = rot.reshape(len(rot), -1).tolist()
json.dump(d, open(path, "w", encoding="utf-8"))
print("adjusted", " ".join(sys.argv[2:]))
