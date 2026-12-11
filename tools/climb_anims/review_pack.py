"""VideoChat3 over the stick previews of a HY-Motion pack: python tools/climb_anims/review_pack.py pack1   (writes <clip>.review.txt next to each <clip>.stick.mp4)"""
import json, os, subprocess, sys
from pathlib import Path
pack = sys.argv[1]
HY = Path("E:/repo/HY-Motion-1.0")
names = {v["name"]: v for v in json.loads((HY / f"prompts_names_{pack}.json").read_text(encoding="utf-8")).values()}
folder = HY / "clips" / pack
ROOT = Path(__file__).resolve().parent.parent.parent
PROMPT = ("This is a short test video of a skeleton figure (a stick figure: orange left side, blue right side, a thick grey spine, two views: front and side) animated for a video game. The intended motion: {what}. "
          "In order, describe what the figure actually does. Then answer: does it match the intended motion (yes / partly / no), and list visual problems (limbs bending the wrong way, a pose that does not make sense, feet sliding, jitter). Be specific and brief.")
env = dict(os.environ, PYTHONIOENCODING="utf-8", HF_HUB_OFFLINE="1", TRANSFORMERS_OFFLINE="1")
for mp4 in sorted(folder.glob("*.stick.mp4")):
    key = mp4.name[:-len(".stick.mp4")].rsplit("_s", 1)[0]
    meta = names.get(key)
    out = mp4.with_name(mp4.name[:-len(".stick.mp4")] + ".review.txt")
    if meta is None or out.exists():
        continue
    r = subprocess.run(["E:/repo/wan2.1gp/.venv/Scripts/python.exe", str(ROOT / "tools/video_review/videochat3.py"), str(mp4), "--prompt", PROMPT.format(what=meta["prompt"])], env=env, capture_output=True, text=True)
    out.write_text(r.stdout.split("===", 1)[-1].strip() if "===" in r.stdout else (r.stdout + r.stderr)[-600:], encoding="utf-8")
    print("REVIEWED", key, flush=True)
