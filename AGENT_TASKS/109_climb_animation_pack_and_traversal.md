# 109 - Climb animation pack and the rest of the Assassin's Creed / Uncharted traversal

Goal (user, 2026-12-11): items 1-6 below; generate as many animations as possible for each feature (Kimodo, HY-Motion or any other generator), review them
with the video model, implement the features in native C++ (`native/planet_crust/src`, registered in `register_types.cpp`), and add any other locomotion feature
from those games that is missing. Branch `climb-grab`; do not commit gameplay changes to main before the user has played them.

## Features
1. Continuous climbing (hold direction + action: the next hop starts by itself, AC style). First check what holding does today.
2. Gap jumps (a running leap between holds beyond hop reach; arms prepared in the air).
3. Corners (outside and inside) while hanging.
4. Other grabs: pipes, poles, ladders, rounded or narrow edges.
5. Falling and slipping: catch a ledge on the way down, a grip that can give way.
6. Animation quality from generated clips.
7. Other missing locomotion (to check against the game): vault, slide, wall run, roll on landing, cover, rope / zipline, balance beam turns, swing.

## Animation pipeline
- `tools/climb_anims/clips.json`: prompts per feature. `tools/climb_anims/generate.py`: Kimodo text -> BVH -> FBX (Blender) -> preview mp4 (`render_clip.py`) -> VideoChat3 review
  (`tools/video_review/videochat3.py`, needs llama-server stopped). Output in `E:/repo/kimodo/generated/climb/`.
- Kimodo needs its text encoder (Llama-3-8B-Instruct via the ungated NousResearch mirror in `E:/repo/ai_models/llama3_nous` + the two McGill LLM2Vec adapters in the HF cache). The gated meta-llama repo is not
  available; the mirror is the same weights.
- HY-Motion 1.0 is at `E:/repo/HY-Motion-1.0` (own `.venv`, weights in `ckpts/`; the Lite model: the standard one lists 26 GB VRAM, the 4090 has 24).
- Generated clips are body motion only (no wall contact): the hands are placed by the existing IK on top; the clip supplies the weight shift, the legs and the timing.
