"""Cuts one looping stride out of a long HY-Motion gait clip (SMPL-X json from hy_npz_to_json.py).
  python tools/climb_anims/hy_loop_cut.py in.json out.json [min_seconds=0.55] [max_seconds=1.1]
Searches the start frame and the length whose last pose is closest to its first (body rotations, and the root's height and speed), skipping the first
second (the gait settles in), then writes the frames start .. start+length (the last one repeats the first, like HY_Walk_Masculine_v2). Prints the
chosen start, length, closure error and the clip's mean forward speed (m/s)."""
import json
import sys

import numpy as np

src, out = sys.argv[1], sys.argv[2]
lo_s = float(sys.argv[3]) if len(sys.argv) > 3 else 0.55
hi_s = float(sys.argv[4]) if len(sys.argv) > 4 else 1.1
d = json.loads(open(src, encoding="utf-8").read())
fps = d["fps"]
rot = np.array(d["rotations"])  # (T, 66) axis-angle, pelvis first
tr = np.array(d["transl"])
frames = len(rot)
best = None
for length in range(int(lo_s * fps), int(hi_s * fps) + 1):
    for start in range(int(fps), frames - length):
        a, b = rot[start], rot[start + length]
        pose = float(np.mean(np.linalg.norm((a - b).reshape(-1, 3), axis=1)))
        height = abs(tr[start, 1] - tr[start + length, 1])
        # the pelvis velocity at the two ends should agree too
        va, vb = tr[start + 1] - tr[start], tr[start + length + 1 - 0 if start + length + 1 < frames else start + length] - tr[start + length]
        cost = pose + 2.0 * height + 0.5 * float(np.linalg.norm(va - vb))
        if best is None or cost < best[0]:
            best = (cost, start, length)
cost, start, length = best
speed = float(np.linalg.norm((tr[start + length] - tr[start])[[0, 2]])) / (length / fps)
d["rotations"] = rot[start:start + length + 1].tolist()
d["transl"] = tr[start:start + length + 1].tolist()
d["frames"] = length + 1
open(out, "w", encoding="utf-8").write(json.dumps(d))
print("start %d length %d (%.2f s) closure cost %.4f speed %.2f m/s" % (start, length, length / fps, cost, speed))
