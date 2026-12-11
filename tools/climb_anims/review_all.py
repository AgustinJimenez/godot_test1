"""Run VideoChat3 over every preview mp4 of a folder (one model load), one prompt each from clips.json, and write <name>.review.txt next to it plus a summary.
  python tools/climb_anims/review_all.py [folder]
Stop llama-server and the Kimodo text encoder first (VideoChat3 needs ~8 GB).
"""
import json, os, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
folder = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("E:/repo/kimodo/generated/climb")
clips = {c["name"]: c for c in json.loads((HERE / "clips.json").read_text(encoding="utf-8"))["clips"]}
PY = "E:/repo/wan2.1gp/.venv/Scripts/python.exe"
PROMPT = ("This is a short test video of a skeleton figure (a stick figure: orange left side, blue right side, a thick grey spine, two views: front and side) animated for a video game. The intended motion: {what}. "
          "In order, describe what the figure actually does. Then answer: does it match the intended motion (yes / partly / no), and list visual problems (limbs bending the wrong way, a pose that does not make sense, feet sliding or floating, the body sinking into the floor, jitter). Be specific and brief.")
env = dict(os.environ, PYTHONIOENCODING="utf-8", HF_HUB_OFFLINE="1", TRANSFORMERS_OFFLINE="1")
for mp4 in sorted(folder.glob("*.stick.mp4")):
    c = clips.get(mp4.name[:-len(".stick.mp4")])
    if c is None:
        continue
    out = mp4.with_name(mp4.name[:-len(".stick.mp4")] + ".stick.review.txt")
    if out.exists():
        continue
    r = subprocess.run([PY, str(ROOT / "tools/video_review/videochat3.py"), str(mp4), "--prompt", PROMPT.format(what=c["prompt"])], env=env, capture_output=True, text=True)
    text = r.stdout.split("===", 1)[-1].strip() if "===" in r.stdout else (r.stdout + r.stderr)[-600:]
    out.write_text(text, encoding="utf-8")
    print("REVIEWED", mp4.name, flush=True)
