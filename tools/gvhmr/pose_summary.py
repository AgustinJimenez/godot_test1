"""A skeleton-independent summary of a pose (angles and proportions, averaged over the clip) for a tools/gvhmr/smplx_motion_to_json.py clip.

Usage: python tools/gvhmr/pose_summary.py <clip.json> [--frames A:B]
The same numbers are printed for a clip playing in the viewer by hy_clip_viewer.tscn (`-- measure=NAME pose`), so a reference pose (a video through GVHMR) and a made one (the procedural
crouch) can be compared number against number instead of picture against picture. Everything is relative to the body's own facing and to its own leg length.
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import foot_report  # noqa: E402

# SMPL-X joints
PELVIS, L_HIP, R_HIP, L_KNEE, R_KNEE, SPINE2, L_ANKLE, R_ANKLE, SPINE3 = 0, 1, 2, 4, 5, 6, 7, 8, 9
L_FOOT, R_FOOT, NECK, HEAD, L_SHOULDER, R_SHOULDER, L_ELBOW, R_ELBOW, L_WRIST, R_WRIST = 10, 11, 12, 15, 16, 17, 18, 19, 20, 21
UP = np.array([0.0, 1.0, 0.0])


def angle_deg(a, b):
    a = a / np.linalg.norm(a)
    b = b / np.linalg.norm(b)
    return float(np.degrees(np.arccos(np.clip(np.dot(a, b), -1.0, 1.0))))


def summary(joints):
    """joints: dict name -> (3,) world positions of one frame (the names above). Returns the numbers."""
    j = joints
    across = j["l_hip"] - j["r_hip"]
    fwd = np.cross(across, UP)
    fwd[1] = 0.0
    fwd /= np.linalg.norm(fwd)
    left = np.cross(UP, fwd)
    leg = 0.5 * (np.linalg.norm(j["l_hip"] - j["l_knee"]) + np.linalg.norm(j["l_knee"] - j["l_ankle"]) + np.linalg.norm(j["r_hip"] - j["r_knee"]) + np.linalg.norm(j["r_knee"] - j["r_ankle"]))
    floor = min(j["l_ankle"][1], j["r_ankle"][1])
    out = {}
    out["pelvis_height / leg"] = (j["pelvis"][1] - floor) / leg
    for side in ("l", "r"):
        out[side + "_knee flexion"] = 180.0 - angle_deg(j[side + "_hip"] - j[side + "_knee"], j[side + "_ankle"] - j[side + "_knee"])
        thigh = j[side + "_knee"] - j[side + "_hip"]
        out[side + "_thigh from down"] = angle_deg(thigh, -UP)
        out[side + "_thigh out (deg, +outward)"] = float(np.degrees(np.arctan2(np.dot(thigh, left) * (1 if side == "l" else -1), -thigh[1])))
        out[side + "_elbow bend"] = 180.0 - angle_deg(j[side + "_shoulder"] - j[side + "_elbow"], j[side + "_wrist"] - j[side + "_elbow"])
        out[side + "_wrist to knee (leg)"] = float(np.linalg.norm(j[side + "_wrist"] - j[side + "_knee"]) / leg)
        out[side + "_wrist above knee (leg)"] = float((j[side + "_wrist"][1] - j[side + "_knee"][1]) / leg)
    torso = j["neck"] - j["pelvis"]
    out["torso lean (deg from vertical, + forward)"] = float(np.degrees(np.arctan2(np.dot(torso, fwd), torso[1])))
    head = j["head"] - j["neck"]
    out["head pitch (deg from vertical, + forward)"] = float(np.degrees(np.arctan2(np.dot(head, fwd), head[1])))
    out["feet apart (leg)"] = float(abs(np.dot(j["l_ankle"] - j["r_ankle"], left)) / leg)
    out["hips apart (leg)"] = float(abs(np.dot(across, left)) / leg)
    out["foot stagger (leg, + left foot ahead)"] = float(np.dot(j["l_ankle"] - j["r_ankle"], fwd) / leg)
    out["pelvis behind the feet mid (leg)"] = float(-np.dot(j["pelvis"] - 0.5 * (j["l_ankle"] + j["r_ankle"]), fwd) / leg)
    ankles_mid = 0.5 * (j["l_ankle"] + j["r_ankle"])
    hips_mid = 0.5 * (j["l_hip"] + j["r_hip"])
    shoulders_mid = 0.5 * (j["l_shoulder"] + j["r_shoulder"])
    out["hip joints height above ankles (leg)"] = float((hips_mid[1] - ankles_mid[1]) / leg)
    out["shoulders height above ankles (leg)"] = float((shoulders_mid[1] - ankles_mid[1]) / leg)
    out["head height above ankles (leg)"] = float((j["head"][1] - ankles_mid[1]) / leg)
    out["shoulders ahead of the feet (leg)"] = float(np.dot(shoulders_mid - ankles_mid, fwd) / leg)
    out["head ahead of the feet (leg)"] = float(np.dot(j["head"] - ankles_mid, fwd) / leg)
    out["hips ahead of the feet (leg)"] = float(np.dot(hips_mid - ankles_mid, fwd) / leg)
    out["knees ahead of the feet (leg)"] = float(np.dot(0.5 * (j["l_knee"] + j["r_knee"]) - ankles_mid, fwd) / leg)
    out["knees height above ankles (leg)"] = float((0.5 * (j["l_knee"][1] + j["r_knee"][1]) - ankles_mid[1]) / leg)
    out["wrists apart (leg)"] = float(np.linalg.norm(j["l_wrist"] - j["r_wrist"]) / leg)
    out["shoulder width (leg)"] = float(np.linalg.norm(j["l_shoulder"] - j["r_shoulder"]) / leg)
    return out


NAMES = {"pelvis": PELVIS, "l_hip": L_HIP, "r_hip": R_HIP, "l_knee": L_KNEE, "r_knee": R_KNEE, "l_ankle": L_ANKLE, "r_ankle": R_ANKLE, "neck": NECK, "head": HEAD,
         "l_shoulder": L_SHOULDER, "r_shoulder": R_SHOULDER, "l_elbow": L_ELBOW, "r_elbow": R_ELBOW, "l_wrist": L_WRIST, "r_wrist": R_WRIST}


def main():
    path = sys.argv[1]
    clip = json.load(open(path))
    world = foot_report.joints_world(clip)
    a, b = 0, len(world)
    if "--frames" in sys.argv:
        a, b = (int(v) for v in sys.argv[sys.argv.index("--frames") + 1].split(":"))
    rows = [summary({name: world[f, index] for name, index in NAMES.items()}) for f in range(a, b)]
    for key in rows[0]:
        values = np.array([row[key] for row in rows])
        print("%-44s %8.2f   (range %.2f .. %.2f)" % (key, values.mean(), values.min(), values.max()))


if __name__ == "__main__":
    main()
