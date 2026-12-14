"""Straightens a GVHMR clip json that was filmed side-on: a side view cannot see sideways, so the estimate leans the body to one side (pelvis roll) and holds the legs a little open
(hip abduction). Run after face_forward.py.
  python tools/gvhmr/straighten.py clip.json [--spread 0.5] [--stance 1.5]
Removes the mean pelvis roll, then for each hip keeps `spread` of the abduction swing about its mean and sets the mean to `stance` degrees (outward).
Prints what it changed."""
import argparse
import json

import numpy as np
from scipy.spatial.transform import Rotation as R

ap = argparse.ArgumentParser()
ap.add_argument("path")
ap.add_argument("--spread", type=float, default=0.5)
ap.add_argument("--stance", type=float, default=1.5)
ap.add_argument("--no-roll", action="store_true")
ap.add_argument("--no-hips", action="store_true", help="leave the hips alone (a kneeling or lunging pose is not symmetric)")
a = ap.parse_args()
d = json.load(open(a.path, encoding="utf-8"))
rot = np.array(d["rotations"]).reshape(len(d["rotations"]), -1, 3)
pelvis = R.from_rotvec(rot[:, 0])
msg = []
if not a.no_roll:
    roll = np.degrees(np.arcsin(np.clip(pelvis.apply([1.0, 0.0, 0.0])[:, 1], -1.0, 1.0))).mean()  # the pelvis's lateral axis dips by this much on average
    rot[:, 0] = (R.from_euler("z", np.radians(roll)) * pelvis).as_rotvec()
    msg.append("pelvis roll %.1f deg removed" % roll)
for joint, outward in (() if a.no_hips else ((1, 1.0), (2, -1.0))):  # left hip (z > 0 opens it), right hip (z < 0 opens it)
    e = R.from_rotvec(rot[:, joint]).as_euler("xyz", degrees=True)
    mean = e[:, 2].mean()
    e[:, 2] = a.spread * (e[:, 2] - mean) + outward * a.stance
    rot[:, joint] = R.from_euler("xyz", e, degrees=True).as_rotvec()
    msg.append("hip %d abduction mean %.1f -> %.1f" % (joint, mean, outward * a.stance))
d["rotations"] = rot.reshape(len(rot), -1).tolist()
json.dump(d, open(a.path, "w", encoding="utf-8"))
print("; ".join(msg))
