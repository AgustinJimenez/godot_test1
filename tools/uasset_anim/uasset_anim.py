"""Unreal Engine 5 editor animation assets (.uasset) -> a JSON that tools/uasset_anim/build_scene.tscn turns into a Godot scene (a Skeleton3D and an AnimationPlayer).
  python uasset_anim.py --skeleton SK_Mannequin.uasset --out OUT_DIR  ANIM.uasset [ANIM.uasset ...]
The mannequin's skeleton space (Y forward, X left, Z up, left-handed, centimetres) becomes Godot's (+Z forward as in glTF, +X left, Y up, metres)."""
import argparse
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from uasset_reader import Package

# Godot = M * Unreal: x_g = x_u, y_g = z_u, z_g = y_u (a reflection: Unreal's frame is left-handed). The mannequin's skeleton space has the character facing +Y with its LEFT on +X
# and up +Z (the mesh is turned -90 degrees in the actor); that is a character facing +Z with its left on +X in Godot, as the glTF and FBX imports of the game's other clips
# have it (the retargeter reads the source and target skeletons in the same facing).
M = ((1.0, 0.0, 0.0), (0.0, 0.0, 1.0), (0.0, 1.0, 0.0))
CM = 0.01
# the game's bone map (PlayerBody.BONE_MAP, written for the Universal Animation Library) names the head "Head"; the mannequin's is "head"
RENAMES = {"head": "Head"}


def mul_v(m, v):
    return tuple(sum(m[r][c] * v[c] for c in range(3)) for r in range(3))


def quat_to_matrix(q):
    x, y, z, w = q
    n = x * x + y * y + z * z + w * w
    s = 2.0 / n if n > 0 else 0.0
    return ((1 - s * (y * y + z * z), s * (x * y - z * w), s * (x * z + y * w)),
            (s * (x * y + z * w), 1 - s * (x * x + z * z), s * (y * z - x * w)),
            (s * (x * z - y * w), s * (y * z + x * w), 1 - s * (x * x + y * y)))


def matrix_to_quat(m):
    t = m[0][0] + m[1][1] + m[2][2]
    if t > 0:
        s = math.sqrt(t + 1.0) * 2
        q = ((m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, 0.25 * s)
    elif m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        s = math.sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2
        q = (0.25 * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s, (m[2][1] - m[1][2]) / s)
    elif m[1][1] > m[2][2]:
        s = math.sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2
        q = ((m[0][1] + m[1][0]) / s, 0.25 * s, (m[1][2] + m[2][1]) / s, (m[0][2] - m[2][0]) / s)
    else:
        s = math.sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2
        q = ((m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25 * s, (m[1][0] - m[0][1]) / s)
    length = math.sqrt(sum(c * c for c in q))
    return tuple(c / length for c in q)


def rotate(q):
    """An Unreal quaternion (x, y, z, w) as a Godot one: M R M^T."""
    r = quat_to_matrix(q)
    mt = tuple(tuple(M[c][r_] for c in range(3)) for r_ in range(3))   # (M transposed)
    mr = tuple(tuple(sum(M[i][k] * r[k][j] for k in range(3)) for j in range(3)) for i in range(3))
    g = tuple(tuple(sum(mr[i][k] * mt[k][j] for k in range(3)) for j in range(3)) for i in range(3))
    return matrix_to_quat(g)


def move(t):
    g = mul_v(M, t)
    return tuple(c * CM for c in g)


def scale(s):
    return (s[1], s[2], s[0])


def read_skeleton(path):
    p = Package(path)
    e = p.exports[-1]
    end = e["offset"] + e["size"]
    p.o = e["offset"]
    p.properties(end)
    p.i32()
    count = p.i32()
    bones = []
    for _ in range(count):
        name = p.fname(); parent = p.i32(); p.fstr()
        name = RENAMES.get(name, name)
        bones.append({"name": name, "parent": parent})
    assert p.i32() == count, "pose count"
    for bone in bones:
        q = struct.unpack_from("<4d", p.d, p.o); t = struct.unpack_from("<3d", p.d, p.o + 32); s = struct.unpack_from("<3d", p.d, p.o + 56)
        p.o += 80
        bone["rot"] = rotate(q); bone["pos"] = move(t); bone["scale"] = scale(s)
    return bones


def bulk(p, elements):
    size = p.i32(); count = p.i32()
    assert size == elements * 4, "element size %d" % size
    values = struct.unpack_from("<%df" % (count * elements), p.d, p.o)
    p.o += count * size
    return [values[i * elements:(i + 1) * elements] for i in range(count)]


def read_animation(path):
    p = Package(path)
    model = p.exports[0]
    p.o = model["offset"]
    props = p.properties(model["offset"] + model["size"])
    frames = props["NumberOfFrames"]
    keys = props["NumberOfKeys"]
    length = float(props["PlayLength"])
    array = props["BoneAnimationTracks"]
    p.o = array["_start"]
    count = p.i32()
    p.fname(); p.fname(); size = p.i32(); p.i32(); p.fname(); p.o += 16; p.u8()
    tracks = []
    for _ in range(count):
        element = p.properties(p.o + size)
        after = p.o   # (the next element starts here)
        raw = element["InternalTrackData"]
        p.o = raw["_start"]
        pos = bulk(p, 3); rot = bulk(p, 4); scl = bulk(p, 3)
        p.o = after
        tracks.append({"bone": element["Name"], "pos": pos, "rot": rot, "scale": scl})
    step = length / frames if frames else 0.0
    out = []
    for track in tracks:
        out.append({
            "bone": RENAMES.get(track["bone"], track["bone"]),
            "pos": [list(move(v)) for v in track["pos"]],
            "rot": [list(rotate(v)) for v in track["rot"]],
            "scale": [list(scale(v)) for v in track["scale"]],
        })
    return {"name": os.path.splitext(os.path.basename(path))[0], "length": length, "frames": frames, "keys": keys, "step": step, "tracks": out}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--skeleton", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("animations", nargs="+")
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)
    skeleton = read_skeleton(args.skeleton)
    for path in args.animations:
        animation = read_animation(path)
        animation["skeleton"] = skeleton
        target = os.path.join(args.out, animation["name"] + ".json")
        with open(target, "w") as handle:
            json.dump(animation, handle)
        print("%s: %d tracks, %d frames, %.2f s -> %s" % (animation["name"], len(animation["tracks"]), animation["frames"], animation["length"], target))


if __name__ == "__main__":
    main()
