"""Generate the climbing animation pack with Kimodo: prompt -> BVH -> FBX (Blender) -> preview mp4 -> (optional) VideoChat3 review.
  python tools/climb_anims/generate.py [--only NAME ...] [--review] [--no-render]
Needs the Kimodo text encoder server up (port 9550) and, for --review, llama-server stopped (VideoChat3 needs the VRAM).
Outputs under E:/repo/kimodo/generated/climb/ (bvh, fbx, mp4, review txt).
"""
import argparse, json, os, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
KIMODO = Path("E:/repo/kimodo")
OUT = KIMODO / "generated" / "climb"
BLENDER = sorted(Path("C:/Program Files/Blender Foundation").glob("Blender */blender.exe"))[-1]  # the newest installed
BVH2FBX = KIMODO / "unity_export" / "blender_bvh_to_fbx.py"
REVIEW_PY = Path("E:/repo/wan2.1gp/.venv/Scripts/python.exe")
REVIEWER = ROOT / "tools" / "video_review" / "videochat3.py"
REVIEW_PROMPT = ("This is a short test video of a skeleton stick figure animation made for a video game. Describe, in order, what the figure does. Then say whether it is {what}. "
                 "List any visual problems (limbs bending the wrong way, feet sliding or floating, no hands near the hold, an unnatural pose). If there are none, say 'none seen'.")


def run(cmd, **kw):
    print("›", " ".join(str(c) for c in cmd), flush=True)
    return subprocess.run([str(c) for c in cmd], **kw)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", nargs="*")
    ap.add_argument("--review", action="store_true")
    ap.add_argument("--no-render", action="store_true")
    ap.add_argument("--manifest", default=str(HERE / "clips.json"))
    a = ap.parse_args()
    m = json.loads(Path(a.manifest).read_text(encoding="utf-8"))
    OUT.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, HF_HUB_OFFLINE="1", TRANSFORMERS_OFFLINE="1", HF_HUB_DISABLE_SYMLINKS_WARNING="1")
    env["PATH"] = r"C:\ProgramData\mingw64\mingw64\bin" + os.pathsep + env["PATH"]
    for clip in m["clips"]:
        name = clip["name"]
        if a.only and name not in a.only:
            continue
        stem = OUT / name
        bvh, fbx, mp4 = stem.with_suffix(".bvh"), stem.with_suffix(".fbx"), stem.with_suffix(".mp4")
        if not bvh.exists():
            prompt = f"{m['character']} {clip['prompt']}"
            r = run([KIMODO / ".venv/Scripts/kimodo_gen.exe", prompt, "--model", "Kimodo-SOMA-RP-v1.1", "--duration", str(clip["duration"]), "--seed", str(m["seed"]),
                     "--output", stem, "--bvh", "--bvh_standard_tpose"], env=env, cwd=KIMODO)
            if r.returncode != 0 or not bvh.exists():
                print("FAILED generate", name); continue
        if not fbx.exists():
            run([BLENDER, "--background", "--python", BVH2FBX, "--", bvh, fbx])
        if not a.no_render and fbx.exists() and not mp4.exists():
            run([BLENDER, "--background", "--python", HERE / "render_clip.py", "--", fbx, mp4])
            frames = mp4.with_name(mp4.stem + "_frames")
            if frames.exists():
                run(["ffmpeg", "-v", "error", "-y", "-framerate", "30", "-i", frames / "f_%04d.png", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "23", mp4])
        if a.review and mp4.exists():
            what = clip["prompt"]
            r = run([REVIEW_PY, REVIEWER, mp4, "--prompt", REVIEW_PROMPT.format(what=what)], env=dict(env, PYTHONIOENCODING="utf-8"), capture_output=True, text=True)
            stem.with_suffix(".review.txt").write_text(r.stdout + r.stderr, encoding="utf-8")
        print("OK", name, flush=True)


if __name__ == "__main__":
    main()
