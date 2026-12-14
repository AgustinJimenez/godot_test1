"""Keeps a clip's head and neck from turning: the yaw (the turn about the vertical, the outermost of the local rotation) of the named joints is pulled toward its median.
  python tools/gvhmr/hold_gaze.py clip.json [--keep 0.0] [joint ...]      (default joints: neck head; keep 0 = no turn left, 1 = untouched)
Prints the yaw range before and after."""
import argparse
import json

import numpy as np
from scipy.spatial.transform import Rotation as R

ap = argparse.ArgumentParser()
ap.add_argument("path")
ap.add_argument("joints", nargs="*", default=["neck", "head"])
ap.add_argument("--keep", type=float, default=0.0)
a = ap.parse_args()
d = json.load(open(a.path, encoding="utf-8"))
names = d["names"]
rot = np.array(d["rotations"]).reshape(len(d["rotations"]), -1, 3)
for joint in a.joints:
    j = names.index(joint)
    e = R.from_rotvec(rot[:, j]).as_euler("YXZ", degrees=True)  # [yaw, pitch, roll]
    before = (e[:, 0].min(), e[:, 0].max())
    median = np.median(e[:, 0])
    e[:, 0] = median + a.keep * (e[:, 0] - median)
    rot[:, j] = R.from_euler("YXZ", e, degrees=True).as_rotvec()
    print("%s yaw %.0f..%.0f -> kept %.0f%% of the swing" % (joint, before[0], before[1], a.keep * 100))
d["rotations"] = rot.reshape(len(rot), -1).tolist()
json.dump(d, open(a.path, "w", encoding="utf-8"))
