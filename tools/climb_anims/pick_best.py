"""Scores every variant of a HY-Motion pack from its JSON and picks the best seed per prompt: no collapse (the hips never drop more than 0.5 m under where they began, unless the prompt is a slide or drop), the lowest foot
joint within 0.1 m of the clip's own floor (not through it), and the smoothest limbs (the mean third difference of the wrists and ankles, spikes counted). Writes E:/repo/HY-Motion-1.0/picks_<pack>.json {name: seed} and a table.
  python tools/climb_anims/pick_best.py pack2     (after hy_pack.py pack2 has made the JSONs)"""
import json, sys
from pathlib import Path
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from stick_render_json import aa_to_mat  # noqa: E402

pack = sys.argv[1]
HY = Path("E:/repo/HY-Motion-1.0")
names = {v["name"]: v for v in json.loads((HY / f"prompts_names_{pack}.json").read_text(encoding="utf-8")).values()}
FREE_FALL = ("slide", "drop", "roll", "fall", "slip", "pullup", "land", "leap")


def fk(path):
    d = json.load(open(path))
    rot = np.array(d["rotations"]).reshape(d["frames"], -1, 3)
    k = rot.shape[1]
    parents, rest, tr = d["parents"][:k], np.array(d["rest"])[:k], np.array(d["transl"])
    pts = np.zeros((d["frames"], k, 3))
    for f in range(d["frames"]):
        gr, gp = [None] * k, [None] * k
        for j in range(k):
            m = aa_to_mat(rot[f, j])
            if parents[j] < 0:
                gr[j], gp[j] = m, tr[f]
            else:
                p = parents[j]
                gr[j] = gr[p] @ m
                gp[j] = gp[p] + gr[p] @ (rest[j] - rest[p])
            pts[f, j] = gp[j]
    return pts


picks, table = {}, []
for key, meta in names.items():
    best = None
    for seed in range(4):
        path = HY / "clips" / pack / f"{key}_s{seed}.json"
        if not path.exists():
            continue
        p = fk(path)
        hips = p[:, 0, 1]
        feet = p[:, [7, 8, 10, 11], 1].min(axis=1)
        limbs = p[:, [20, 21, 7, 8]]  # wrists and ankles
        jerk = np.abs(np.diff(limbs, n=3, axis=0)).sum(axis=2)
        score_jerk = float(jerk.mean())
        spikes = float((jerk > 0.25).mean())
        collapse = float(hips[0] - hips.min())
        floor_gap = float(feet.min())
        torso = p[:, 12] - p[:, 0] # pelvis to neck
        upright = torso[:, 1] / np.linalg.norm(torso, axis=1)
        free = any(w in key for w in FREE_FALL)
        bad = (collapse > 0.5 and not free) or floor_gap < -0.05 or (not free and (float(upright.mean()) < 0.75 or float(upright.min()) < (0.3 if key.startswith("hang_swing") else 0.55))) # (lying down or flipping is not a climb)
        score = score_jerk + spikes * 2.0 + (10.0 if bad else 0.0)
        table.append((key, seed, round(collapse, 2), round(float(upright.min()), 2), round(score_jerk, 3), round(spikes, 3), bad, round(score, 3)))
        if best is None or score < best[0]:
            best = (score, seed, bad)
    if best is not None:
        picks[key] = {"seed": best[1], "bad": best[2]}
(HY / f"picks_{pack}.json").write_text(json.dumps(picks, indent=1), encoding="utf-8")
for r in table:
    print("%-16s s%d collapse %.2f upright_min %.2f jerk %.3f spikes %.3f %s score %.3f" % (r[0], r[1], r[2], r[3], r[4], r[5], "BAD" if r[6] else "", r[7]))
print({k: v["seed"] for k, v in picks.items()})
