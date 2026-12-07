"""Ask VideoChat3-4B (MCG-NJU, a model that takes the VIDEO itself, not contact sheets) about short clips of an animation test.

Run with the WanGP venv (it has torch, flash-attn, decord, qwen_vl_utils and the patched model code):
  PYTHONIOENCODING=utf-8 HF_HUB_OFFLINE=1 TRANSFORMERS_OFFLINE=1 E:/repo/wan2.1gp/.venv/Scripts/python.exe tools/video_review/videochat3.py CLIP.mp4 [CLIP2.mp4 ...] [--prompt "..."]

Keep each clip short (3-8 s, one action; cut with `ffmpeg -ss A -to B -i in.mp4 -c:v libx264 -crf 24 -pix_fmt yuv420p out.mp4`). Stop llama-server (the Qwen3.5 sheet reviewer, ~11 GB) first: this needs ~8 GB.
It is pinned to the revision h3-studio patched and tested and runs OFFLINE on purpose: without that, transformers sees a newer revision upstream, moves refs/main of the cache to it and
starts downloading ~8 GB of new weights (the first run here did; it was stopped and the cache restored).
"""
import sys

REV = "37fa901ec5913f84bc31108ebc1e60ad1903634c"  # the revision h3-studio patched and tested
CACHE = "E:/repo/ai_models/transformers"
DEFAULT_PROMPT = ("This is a short test video of a 3D game character. Describe, in order and with times, exactly what the character does and what it holds. "
                  "Then list every visual problem you see (hands missing the item, items floating or passing through the table or body, unnatural poses, sliding feet, camera inside the body). "
                  "If you see none, say 'none seen' - do not invent actions that are not in the video.")


def main() -> None:
    args = sys.argv[1:]
    prompt = DEFAULT_PROMPT
    if "--prompt" in args:
        i = args.index("--prompt")
        prompt = args[i + 1]
        del args[i:i + 2]
    sys.path.insert(0, "E:/repo/h3-studio")
    from qwen_vl_utils import process_vision_info
    from transformers import AutoModelForCausalLM, AutoProcessor
    kw = dict(cache_dir=CACHE, revision=REV, local_files_only=True, trust_remote_code=True)
    model = AutoModelForCausalLM.from_pretrained("MCG-NJU/VideoChat3-4B", torch_dtype="auto", device_map="auto", attn_implementation="flash_attention_2", **kw)
    processor = AutoProcessor.from_pretrained("MCG-NJU/VideoChat3-4B", **kw)
    for path in args:
        messages = [{"role": "user", "content": [{"type": "video", "video": path}, {"type": "text", "text": prompt}]}]
        text = processor.apply_chat_template(messages, tokenize=False, add_generation_prompt=True)
        images, videos, video_kwargs = process_vision_info(messages, image_patch_size=14, return_video_kwargs=True, return_video_metadata=True)
        util = next(m for n, m in sys.modules.items() if n.endswith(".videochat3_utils"))  # (registered once the model code is loaded)
        videos_kwargs = {"video_metadata": [[util.VideoChat3VideoMetadata(**v[1])] for v in videos]}
        videos = [v[0] for v in videos]
        inputs = processor(text=text, images=images, videos=videos, videos_kwargs=videos_kwargs, do_resize=False, return_tensors="pt", **(video_kwargs or {})).to(model.device)
        out = model.generate(**inputs, max_new_tokens=500, do_sample=False)
        result = processor.tokenizer.batch_decode([o[len(i):] for i, o in zip(inputs.input_ids, out)], skip_special_tokens=True)[0].strip()
        print("=== %s ===\n%s" % (path, result))
        sys.stdout.flush()


if __name__ == "__main__":
    import os
    os.environ.setdefault("FORCE_QWENVL_VIDEO_READER", "decord")  # (torchcodec / torchvision video readers do not load on this machine)
    main()
