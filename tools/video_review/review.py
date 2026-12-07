"""Ask a local vision model (llama-server, Qwen3.5-9B + mmproj) about a locomotion test video.

The model sees contact sheets (frames tiled in time order, each labelled with its time), not the video itself, so it judges poses and
visible foot slide / pops across a few frames at a time; fast one-frame snaps are measured by the lab, not here.

Server (once):  E:/repo/llama.cpp/build/bin/Release/llama-server.exe -m E:/ai_models/Qwen3.5-9B-Q8_0.gguf \
                  --mmproj E:/ai_models/mmproj-Qwen3.5-9B-Q8_0.gguf -ngl 99 -c 16384 --port 8099
Run:            python tools/video_review/review.py VIDEO [--start S --end E --sheets N --cols C --rows R --focus "left foot"] [--out DIR]
"""
import argparse
import base64
import json
import os
import subprocess
import sys
import urllib.request

URL = "http://127.0.0.1:8099/v1/chat/completions"
FFMPEG = "ffmpeg"

PROMPT = """You are reviewing a short game test video of a 3D human character (locomotion animation with foot IK, ragdoll, weapons).
{expect}
The image is a contact sheet: {n} frames in time order (left to right, top to bottom), each labelled with its time in seconds in the WHOLE video (the video is {total:.1f} s long; this sheet covers {a:.1f} s to {b:.1f} s only, the rest is on other sheets).
Judge only this window: do not call an action incomplete because the window ends, or missing because it happened in another window.
Judge ONLY what you can see. Answer briefly in this format:
1. What the character is doing across the frames.
2. Feet: does a planted foot appear to slide or rotate on the ground between frames? Does a foot float above or sink into the ground? Is a foot lifted clearly when stepping?
3. Legs and body: any impossible pose, twisted or over-bent knee, hip or pelvis snap, torso twist, arms in odd positions?
4. Naturalness score from 1 (broken) to 10 (looks like real motion capture), and the single biggest visual problem.
{extra}"""


def run(cmd):
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def duration(video):
    out = subprocess.run(["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "default=nw=1:nk=1", video],
                         capture_output=True, text=True, check=True).stdout.strip()
    return float(out)


def make_sheet(video, start, end, cols, rows, path):
    # (the label is the time in the whole video: the cut starts at 0, so the window's start is added)
    n = cols * rows
    step = (end - start) / n
    fps = n / (end - start)
    # a time label on every tile (drawtext needs a font on Windows)
    font = "C\\:/Windows/Fonts/arial.ttf"
    vf = (f"fps={fps},scale=640:-2,drawtext=fontfile='{font}':text='%{{pts\\:flt\\:{start:.3f}}}':x=8:y=8:fontsize=28:fontcolor=yellow:box=1:boxcolor=black@0.6,"
          f"tile={cols}x{rows}")
    run([FFMPEG, "-y", "-ss", f"{start:.3f}", "-t", f"{end - start:.3f}", "-i", video, "-vf", vf, "-frames:v", "1", "-q:v", "3", path])
    return n


def expect_text(expect):
    if not expect:
        return ""
    return ("WHAT THIS TEST IS SUPPOSED TO SHOW (the test author's description): " + expect + "\n"
            "First say, for the frames of this sheet, whether what you see matches that description, "
            "and what is missing or wrong. Then answer the questions below.")


def ask(image_path, n, extra, expect="", max_tokens=700, window=(0.0, 0.0, 0.0)):
    with open(image_path, "rb") as f:
        b64 = base64.b64encode(f.read()).decode()
    body = {
        "model": "local",
        "max_tokens": max_tokens,
        "temperature": 0.2,
        "messages": [{"role": "user", "content": [
            {"type": "image_url", "image_url": {"url": "data:image/jpeg;base64," + b64}},
            {"type": "text", "text": PROMPT.format(n=n, extra=extra, expect=expect_text(expect), a=window[0], b=window[1], total=window[2])}]}],
    }
    req = urllib.request.Request(URL, data=json.dumps(body).encode(), headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=600) as r:
        return json.load(r)["choices"][0]["message"]["content"].strip()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("video")
    ap.add_argument("--start", type=float, default=0.0)
    ap.add_argument("--end", type=float, default=0.0)
    ap.add_argument("--sheets", type=int, default=3, help="the range is split into this many sheets (shorter spans, more detail)")
    ap.add_argument("--cols", type=int, default=3)
    ap.add_argument("--rows", type=int, default=2)
    ap.add_argument("--focus", default="", help="what to look at, e.g. 'the feet while the body turns'")
    ap.add_argument("--expect", default="", help="what the test is supposed to show; the model checks the frames against it")
    ap.add_argument("--out", default="E:/Temp/claude/ikvideo/review")
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    end = args.end if args.end > 0 else duration(args.video)
    span = (end - args.start) / args.sheets
    extra = f"Pay special attention to: {args.focus}." if args.focus else ""
    base = os.path.splitext(os.path.basename(args.video))[0]
    report = []
    for i in range(args.sheets):
        a, b = args.start + i * span, args.start + (i + 1) * span
        sheet = os.path.join(args.out, f"{base}_sheet{i + 1}.jpg")
        n = make_sheet(args.video, a, b, args.cols, args.rows, sheet)
        answer = ask(sheet, n, extra, args.expect, window=(a, b, duration(args.video)))
        report.append(f"### {base} {a:.1f}s-{b:.1f}s  ({sheet})\n{answer}\n")
        print(report[-1])
        sys.stdout.flush()
    with open(os.path.join(args.out, base + "_review.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(report))


if __name__ == "__main__":
    main()
