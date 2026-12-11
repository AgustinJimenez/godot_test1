"""Stick-figure preview of the SMPL-X-shaped JSON (22 body joints): front and side views, mp4.  python tools/climb_anims/stick_render_json.py clip.json out.mp4"""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np


def aa_to_mat(v):
    a = np.linalg.norm(v)
    if a < 1e-8:
        return np.eye(3)
    k = v / a
    K = np.array([[0, -k[2], k[1]], [k[2], 0, -k[0]], [-k[1], k[0], 0]])
    return np.eye(3) + np.sin(a) * K + (1 - np.cos(a)) * K @ K


def main():
    d = json.load(open(sys.argv[1]))
    rot = np.array(d["rotations"]).reshape(d["frames"], -1, 3)  # (22 body joints; the json may list all 55)
    n = rot.shape[1]
    names, parents = d["names"][:n], d["parents"][:n]
    rest = np.array(d["rest"])[:n]
    transl = np.array(d["transl"])
    pts = np.zeros((d["frames"], n, 3))
    for f in range(d["frames"]):
        gr = [None] * n
        gp = [None] * n
        for k in range(n):
            m = aa_to_mat(rot[f, k])
            if parents[k] < 0:
                gr[k] = m
                gp[k] = rest[k] + transl[f] - rest[0]
            else:
                p = parents[k]
                gr[k] = gr[p] @ m
                gp[k] = gp[p] + gr[p] @ (rest[k] - rest[p])
            pts[f, k] = gp[k]
    pts[:, :, 1] -= pts[:, :, 1].min()  # (the lowest point of the whole clip on the floor line)
    edges = [(parents[k], k) for k in range(n) if parents[k] >= 0]
    root = pts[:, 0]
    tmp = Path(tempfile.mkdtemp())
    saved = 0
    for f in range(0, d["frames"], 2):
        fig, axes = plt.subplots(1, 2, figsize=(6.4, 4.8), dpi=100)
        for ax, (hx, vy, title) in zip(axes, [(0, 1, "front (x)"), (2, 1, "side (z)")]):
            for a, b in edges:
                nm = names[b]
                color = "#e8590c" if nm.startswith("left") else "#1c7ed6" if nm.startswith("right") else "#495057"
                ax.plot([pts[f, a, hx], pts[f, b, hx]], [pts[f, a, vy], pts[f, b, vy]], color=color, lw=3)
            ax.plot(root[:f + 1, hx], root[:f + 1, vy], color="#adb5bd", lw=1)
            ax.axhline(0.0, color="#2b8a3e", lw=2)
            ax.set_xlim(root[f, hx] - 1.3, root[f, hx] + 1.3)
            ax.set_ylim(root[f, 1] - 1.3, root[f, 1] + 1.3)
            ax.set_aspect("equal")
            ax.set_title(title + "  t=%.1fs" % (f / d["fps"]), fontsize=9)
            ax.set_xticks([])
            ax.set_yticks([])
        fig.tight_layout()
        fig.savefig(tmp / ("f_%04d.png" % saved))
        saved += 1
        plt.close(fig)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-framerate", str(int(d["fps"]) // 2), "-i", str(tmp / "f_%04d.png"), "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "23", sys.argv[2]], check=True)


if __name__ == "__main__":
    main()
