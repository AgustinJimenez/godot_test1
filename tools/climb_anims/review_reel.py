"""VideoChat3 over the per-clip cuts of a reel (the clips on the character): python tools/climb_anims/review_reel.py <reel folder with <Name>.mp4 and prompts.json [(name, prompt)]> -> <Name>.review.txt"""
import json, os, subprocess, sys
from pathlib import Path
folder = Path(sys.argv[1])
ROOT = Path(__file__).resolve().parent.parent.parent
PROMPT = ("This is a short test video of a 3D game character (a blue mannequin) playing an animation. The intended motion: {what}. In order, describe what the character actually does. Then answer: does it match the intended motion "
          "(yes / partly / no), and list visual problems (limbs bending the wrong way, an unnatural pose, the body sinking into the floor, jitter, flying or teleporting). Be specific and brief.")
env = dict(os.environ, PYTHONIOENCODING="utf-8", HF_HUB_OFFLINE="1", TRANSFORMERS_OFFLINE="1")
for name, what in json.loads((folder / "prompts.json").read_text(encoding="utf-8")):
    mp4 = folder / f"{name}.mp4"
    out = folder / f"{name}.review.txt"
    if out.exists() or not mp4.exists():
        continue
    r = subprocess.run(["E:/repo/wan2.1gp/.venv/Scripts/python.exe", str(ROOT / "tools/video_review/videochat3.py"), str(mp4), "--prompt", PROMPT.format(what=what)], env=env, capture_output=True, text=True)
    out.write_text(r.stdout.split("===", 1)[-1].strip() if "===" in r.stdout else (r.stdout + r.stderr)[-600:], encoding="utf-8")
    print("REVIEWED", name, flush=True)
