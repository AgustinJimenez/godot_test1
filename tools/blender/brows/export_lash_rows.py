"""The lid-rim rows of the left eye for the native lash generator, from MakeHuman's eyelash helper strands (tools/blender/landmarks/<gender>_landmarks.json, Blender space,
two rows of strands: every lash is a root point on the lid and a tip point further out). Only the ROOTS are kept (the points of the near cluster by distance from the eye
centre), as Godot-space points (x, z, -y), in assets/models/humans/<gender>_lash_rows.json {"rows": [[[x,y,z]...], [[x,y,z]...]]} (the right eye is the mirror). Prints the helper
strands' own length and direction (root to the nearest tip) for the calibration of the generator.  python export_lash_rows.py"""
import json, os, math
root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
for gender in ("male", "female"):
    d = json.load(open(f"{root}/tools/blender/landmarks/{gender}_landmarks.json"))
    e = d["basis"]["eye_l"]
    eye = (e[0], e[2], -e[1])
    rows = []
    for k in ("lash_l_1", "lash_l_2"):
        pts = [(p[0], p[2], -p[1]) for p in d[k]]
        dist = [math.dist(p, eye) for p in pts]
        lo, hi = min(dist), max(dist)
        for _ in range(20):  # 1D 2-means on the distance
            a = [x for x in dist if abs(x - lo) <= abs(x - hi)]; b = [x for x in dist if abs(x - lo) > abs(x - hi)]
            lo, hi = sum(a) / len(a), (sum(b) / len(b) if b else hi)
        cut = (lo + hi) / 2
        roots = [p for p, x in zip(pts, dist) if x <= cut]
        tips = [p for p, x in zip(pts, dist) if x > cut]
        lengths = []
        for r in roots:
            t = min(tips, key=lambda q: math.dist(q, r)) if tips else r
            lengths.append(math.dist(t, r) * 1000)
        mean_y_up = sum((min(tips, key=lambda q: math.dist(q, r))[1] - r[1]) for r in roots) / len(roots) * 1000 if tips else 0
        print(gender, k, "points", len(pts), "roots", len(roots), "tips", len(tips), "root dist %.1f mm tip dist %.1f mm" % (lo * 1000, hi * 1000), "strand length mean %.1f max %.1f mm" % (sum(lengths) / len(lengths), max(lengths)), "mean rise %.1f mm" % mean_y_up)
        # the roots still sit on two rings (the helper strands are staggered): average them in 2 mm bins along the lid, a smooth rim line from the inner corner to the outer
        roots.sort(key=lambda p: p[0])
        bins = {}
        for p in roots:
            bins.setdefault(int(p[0] * 1000 // 2), []).append(p)
        line = [tuple(sum(c) / len(b) for c in zip(*b)) for _, b in sorted(bins.items())]
        print("   rim line", len(line), "points, length %.0f mm" % (sum(math.dist(line[i], line[i + 1]) for i in range(len(line) - 1)) * 1000))
        rows.append([[round(p[0], 5), round(p[1], 5), round(p[2], 5)] for p in line])
    json.dump({"rows": rows}, open(f"{root}/assets/models/humans/{gender}_lash_rows.json", "w"))
