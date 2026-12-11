"""A Kimodo SOMA BVH (the --bvh --bvh_standard_tpose output) -> the SMPL-X-shaped JSON `GvhmrPack` retargets (the 22 body joints, rest positions, per-frame axis-angle rotations and root translation).
  python tools/climb_anims/soma_bvh_to_json.py clip.bvh out.json
BVH units are centimetres, Y up, the character looks along +Z; rotations are local to the parent and relative to the standard T-pose (identity in it), channels Z Y X (R = Rz Ry Rx).
SOMA has two neck joints and SMPL-X one: Neck1 is the neck, Neck2 and Head together the head. LeftLeg / LeftShin are the thigh / the shin, LeftToeBase the foot (toe) joint.
"""
import json
import math
import sys

import numpy as np

SMPLX = ["pelvis", "left_hip", "right_hip", "spine1", "left_knee", "right_knee", "spine2", "left_ankle", "right_ankle", "spine3", "left_foot", "right_foot", "neck",
         "left_collar", "right_collar", "head", "left_shoulder", "right_shoulder", "left_elbow", "right_elbow", "left_wrist", "right_wrist"]
PARENTS = [-1, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 9, 9, 12, 13, 14, 16, 17, 18, 19]
SOMA = {"pelvis": "Hips", "left_hip": "LeftLeg", "right_hip": "RightLeg", "spine1": "Spine1", "left_knee": "LeftShin", "right_knee": "RightShin", "spine2": "Spine2",
        "left_ankle": "LeftFoot", "right_ankle": "RightFoot", "spine3": "Chest", "left_foot": "LeftToeBase", "right_foot": "RightToeBase", "neck": "Neck1",
        "left_collar": "LeftShoulder", "right_collar": "RightShoulder", "head": "Head", "left_shoulder": "LeftArm", "right_shoulder": "RightArm",
        "left_elbow": "LeftForeArm", "right_elbow": "RightForeArm", "left_wrist": "LeftHand", "right_wrist": "RightHand"}


def parse(path):
    lines = open(path).read().split("\n")
    joints = []  # dict(name, parent, offset, channels)
    stack = []
    i = 0
    cur = None
    while i < len(lines):
        t = lines[i].strip().split()
        if not t:
            i += 1
            continue
        if t[0] in ("ROOT", "JOINT"):
            cur = {"name": t[1], "parent": stack[-1] if stack else -1, "offset": None, "channels": []}
            joints.append(cur)
            stack.append(len(joints) - 1)
        elif t[0] == "End":
            stack.append(-2)  # an end site: skip its block
        elif t[0] == "OFFSET" and stack and stack[-1] >= 0:
            joints[stack[-1]]["offset"] = [float(v) for v in t[1:4]]
        elif t[0] == "CHANNELS" and stack and stack[-1] >= 0:
            joints[stack[-1]]["channels"] = t[2:]
        elif t[0] == "}":
            stack.pop()
        elif t[0] == "MOTION":
            i += 1
            break
        i += 1
    frames = int(lines[i].split(":")[1])
    frame_time = float(lines[i + 1].split(":")[1])
    data = np.array([[float(v) for v in l.split()] for l in lines[i + 2:i + 2 + frames]])
    return joints, frames, frame_time, data


def rot(axis, deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    if axis == "X":
        return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])
    if axis == "Y":
        return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


def to_axis_angle(m):
    angle = math.acos(max(-1.0, min(1.0, (np.trace(m) - 1.0) / 2.0)))
    if angle < 1e-6:
        return np.zeros(3)
    axis = np.array([m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1]])
    n = np.linalg.norm(axis)
    if n < 1e-9:  # 180 degrees
        w, v = np.linalg.eigh((m + np.eye(3)) / 2.0)
        axis = v[:, np.argmax(w)]
        return axis * angle
    return axis / n * angle


def main():
    joints, frames, frame_time, data = parse(sys.argv[1])
    index = {j["name"]: k for k, j in enumerate(joints)}
    # column of each joint's channels
    col = 0
    cols = []
    for j in joints:
        cols.append(col)
        col += len(j["channels"])

    def local(frame, name):
        k = index[name]
        row = data[frame]
        m = np.eye(3)
        pos = np.zeros(3)
        for c, ch in enumerate(joints[k]["channels"]):
            v = row[cols[k] + c]
            if ch.endswith("position"):
                pos["XYZ".index(ch[0])] = v
            else:
                m = m @ rot(ch[0], v)
        return m, pos

    # rest (T-pose) global positions in metres
    glob = {}
    for k, j in enumerate(joints):
        off = np.array(j["offset"]) / 100.0
        glob[k] = off + (glob[j["parent"]] if j["parent"] >= 0 else 0.0)
    rest = []
    for name in SMPLX:
        n = SOMA[name]
        rest.append([round(float(x), 5) for x in glob[index[n]]])
    rotations = []
    transl = []
    for f in range(frames):
        row = []
        for name in SMPLX:
            if name == "neck":
                m, _ = local(f, "Neck1")
            elif name == "head":
                m2, _ = local(f, "Neck2")
                m1, _ = local(f, "Head")
                m = m2 @ m1
            else:
                m, _ = local(f, SOMA[name])
            if name == "pelvis":
                mr, _ = local(f, "Root")  # (the Root joint carries no rotation in practice; folded in)
                m = mr @ m
            row.extend(to_axis_angle(m).tolist())
        rotations.append([round(x, 5) for x in row])
        _, pr = local(f, "Root")
        _, ph = local(f, "Hips")
        transl.append([round(float(v) / 100.0, 5) for v in (pr + ph)])
    # the pelvis translation of SMPL-X is the pelvis joint's position: the Hips channel includes the rest height (100 cm), kept as is: the json loader lifts the feet to y = 0
    out = {"fps": round(1.0 / frame_time, 3), "frames": frames, "names": SMPLX, "parents": PARENTS, "rest": rest, "rotations": rotations, "transl": transl}
    json.dump(out, open(sys.argv[2], "w"), separators=(",", ":"))
    print("wrote", sys.argv[2], frames, "frames", round(1.0 / frame_time), "fps")


if __name__ == "__main__":
    main()
