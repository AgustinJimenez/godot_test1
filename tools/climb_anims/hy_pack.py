"""HY-Motion pack -> JSON (every seed) + stick preview (seed 0). Names from E:/repo/HY-Motion-1.0/prompts_names_<pack>.json.
  python tools/climb_anims/hy_pack.py pack1
"""
import json, os, subprocess, sys
from pathlib import Path

pack = sys.argv[1] if len(sys.argv) > 1 else "pack1"
HY = Path("E:/repo/HY-Motion-1.0")
names = json.loads((HY / f"prompts_names_{pack}.json").read_text(encoding="utf-8"))
out_dir = HY / "clips" / pack
out_dir.mkdir(parents=True, exist_ok=True)
here = Path(__file__).resolve().parent
for key, meta in names.items():
    for seed in range(4):
        src = HY / "output" / pack / "pack" / f"{int(key):08d}_{seed:03d}.npz"
        if not src.exists():
            continue
        name = f"{meta['name']}_s{seed}"
        js = out_dir / f"{name}.json"
        if not js.exists():
            subprocess.run([sys.executable, str(here / "hy_npz_to_json.py"), str(src), str(js)], check=True, stdout=subprocess.DEVNULL)
        mp4 = out_dir / f"{name}.stick.mp4"
        if seed == 0 and not mp4.exists() and "--no-render" not in sys.argv:
            subprocess.run([sys.executable, str(here / "stick_render_json.py"), str(js), str(mp4)], check=True)
        print("DONE", name, flush=True)
