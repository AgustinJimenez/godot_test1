"""Stick-figure preview of a Kimodo SOMA BVH (forward kinematics, matplotlib): front and side views side by side, the floor line, the root path; writes an mp4 (ffmpeg).
  python tools/climb_anims/stick_render.py clip.bvh out.mp4 [--fps 30]
Blender does not render a bare armature, and the video reviewer needs something to see.
"""
import math
import subprocess
import sys
import tempfile
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from soma_bvh_to_json import parse, rot  # noqa: E402


def fk(joints, data):
    cols, col = [], 0
    for j in joints:
        cols.append(col)
        col += len(j["channels"])
    frames = data.shape[0]
    out = np.zeros((frames, len(joints), 3))
    for f in range(frames):
        glob_r, glob_p = [None] * len(joints), [None] * len(joints)
        for k, j in enumerate(joints):
            m = np.eye(3)
            pos = np.zeros(3)
            for c, ch in enumerate(j["channels"]):
                v = data[f][cols[k] + c]
                if ch.endswith("position"):
                    pos["XYZ".index(ch[0])] = v
                else:
                    m = m @ rot(ch[0], v)
            off = np.array(j["offset"]) + pos
            if j["parent"] < 0:
                glob_r[k], glob_p[k] = m, off
            else:
                p = j["parent"]
                glob_r[k] = glob_r[p] @ m
                glob_p[k] = glob_p[p] + glob_r[p] @ off
            out[f, k] = glob_p[k]
    return out / 100.0  # metres


def main():
    bvh, out = sys.argv[1], sys.argv[2]
    fps = 30
    joints, frames, frame_time, data = parse(bvh)
    pts = fk(joints, data)
    names = [j["name"] for j in joints]
    skip = {"HeadEnd", "Jaw", "LeftEye", "RightEye"}
    edges = [(j["parent"], k) for k, j in enumerate(joints) if j["parent"] > 0 and not any(s in names[k] for s in ("Index", "Middle", "Ring", "Pinky", "Thumb", "Eye", "Jaw", "End"))]
    lo = pts.reshape(-1, 3).min(axis=0)
    hi = pts.reshape(-1, 3).max(axis=0)
    root = pts[:, names.index("Hips")]
    reach = max(2.2, float(hi[1] - lo[1]) + 0.4)
    tmp = Path(tempfile.mkdtemp())
    left_color, right_color, mid = "#e8590c", "#1c7ed6", "#495057"
    stride = 2  # 15 fps: half the frames, the same speed
    saved = 0
    for f in range(0, frames, stride):
        fig, axes = plt.subplots(1, 2, figsize=(6.4, 4.8), dpi=100)
        for ax, (hx, vy, title) in zip(axes, [(0, 1, "front (x)"), (2, 1, "side (z)")]):
            cx = root[f, hx]
            for a, b in edges:
                n = names[b]
                color = left_color if n.startswith("Left") else right_color if n.startswith("Right") else mid
                ax.plot([pts[f, a, hx], pts[f, b, hx]], [pts[f, a, vy], pts[f, b, vy]], color=color, lw=3)
            ax.plot(root[:f + 1, hx] * 0 + root[:f + 1, hx], root[:f + 1, vy], color="#adb5bd", lw=1)
            ax.axhline(0.0, color="#2b8a3e", lw=2)  # (the floor of the clip: y = 0)
            cy = root[f, 1]
            ax.set_xlim(cx - 1.3, cx + 1.3)
            ax.set_ylim(cy - 1.3, cy + 1.3)
            ax.set_aspect("equal")
            ax.set_title(title + "  t=%.1fs" % (f * frame_time), fontsize=9)
            ax.set_xticks([])
            ax.set_yticks([])
        fig.tight_layout()
        fig.savefig(tmp / ("f_%04d.png" % saved))
        saved += 1
        plt.close(fig)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-framerate", str(fps // stride), "-i", str(tmp / "f_%04d.png"), "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "23", out], check=True)
    print("wrote", out)


if __name__ == "__main__":
    main()
