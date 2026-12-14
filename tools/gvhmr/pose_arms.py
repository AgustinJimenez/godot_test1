"""Puts the wrists of a clip where a pose wants them, by adding one fixed rotation to each shoulder and elbow (found by a small search), the same on every frame.
  python tools/gvhmr/pose_arms.py clip.json [--forward 0.28] [--down 0.12] [--out 0.13]
Wrist target, from the chest (spine3): `forward` ahead, `down` below it, `out` to each side, in the way the body faces. Prints the mean wrist error before and after."""
import argparse
import copy
import json
import sys

import numpy as np
from scipy.optimize import minimize
from scipy.spatial.transform import Rotation as R

sys.path.insert(0, __file__.rsplit("/", 1)[0].rsplit("\\", 1)[0])
import foot_report  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("path")
ap.add_argument("--forward", type=float, default=0.28)
ap.add_argument("--down", type=float, default=0.12)
ap.add_argument("--out", type=float, default=0.13)
a = ap.parse_args()
d = json.load(open(a.path, encoding="utf-8"))
names = d["names"]
ix = {k: i for i, k in enumerate(names)}
base = np.array(d["rotations"]).reshape(len(d["rotations"]), -1, 3)


def apply(params, side):
    rot = base.copy()
    for k, joint in enumerate((side + "_shoulder", side + "_elbow")):
        j = ix[joint]
        off = R.from_euler("xyz", params[3 * k:3 * k + 3], degrees=True)
        rot[:, j] = (off * R.from_rotvec(rot[:, j])).as_rotvec()
    return rot


def world(rot):
    e = copy.copy(d)
    e["rotations"] = rot.reshape(len(rot), -1).tolist()
    return foot_report.joints_world(e)


w0 = world(base)
pelvis = w0[:, 0]
head = w0[:, ix["head"]]
fwd = (head - pelvis).copy()
fwd[:, 1] = 0.0
fwd = fwd.mean(0)
fwd /= np.linalg.norm(fwd)
up = np.array([0.0, 1.0, 0.0])
left = (w0[:, ix["left_hip"]] - w0[:, ix["right_hip"]]).mean(0)
left -= up * left.dot(up)
left /= np.linalg.norm(left)
for side, sign in (("left", 1.0), ("right", -1.0)):
    target = lambda w: w[:, ix["spine3"]] + fwd * a.forward - up * a.down + left * sign * a.out

    def cost(params):
        w = world(apply(params, side))
        return float(np.mean(np.linalg.norm(w[:, ix[side + "_wrist"]] - target(w), axis=1))) + 0.0004 * float(np.abs(params).sum())

    before = float(np.mean(np.linalg.norm(w0[:, ix[side + "_wrist"]] - target(w0), axis=1)))
    best = minimize(cost, np.zeros(6), method="Powell", options={"xtol": 0.5, "ftol": 1e-4, "maxiter": 6})
    after = float(np.mean(np.linalg.norm(world(apply(best.x, side))[:, ix[side + "_wrist"]] - target(world(apply(best.x, side))), axis=1)))
    print("%s wrist error %.3f m -> %.3f m   offsets (deg) shoulder %s elbow %s" % (side, before, after, np.round(best.x[:3], 1), np.round(best.x[3:], 1)))
    base[:] = apply(best.x, side)
d["rotations"] = base.reshape(len(base), -1).tolist()
json.dump(d, open(a.path, "w", encoding="utf-8"))
