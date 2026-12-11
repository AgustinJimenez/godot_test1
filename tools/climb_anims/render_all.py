"""Stick-figure previews of every BVH in a folder that has no <name>.stick.mp4 yet.  python tools/climb_anims/render_all.py [folder]"""
import subprocess, sys
from pathlib import Path
folder = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("E:/repo/kimodo/generated/climb")
for bvh in sorted(folder.glob("*.bvh")):
    out = bvh.with_suffix(".stick.mp4")
    if not out.exists():
        subprocess.run([sys.executable, str(Path(__file__).with_name("stick_render.py")), str(bvh), str(out)], check=True)
        print("RENDERED", bvh.stem, flush=True)
