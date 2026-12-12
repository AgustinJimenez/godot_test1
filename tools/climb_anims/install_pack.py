"""Copies a HY-Motion pack's clips into the game's catalog (assets/animation/gvhmr_pack): json/HY_<Name>_s<seed>.json and an entry in catalog.json (category from the feature, the rating from
CURATED below: only "ok" / "usable" clips are loaded into the player's animation library, as gvhmr_HY_<Name>_s<seed>).  python tools/climb_anims/install_pack.py pack1"""
import json, shutil, sys
from pathlib import Path

pack = sys.argv[1]
HY = Path("E:/repo/HY-Motion-1.0")
ROOT = Path(__file__).resolve().parent.parent.parent
DIR = ROOT / "assets/animation/gvhmr_pack"
# clips judged usable (stick figures reviewed by eye and by the video model, 2026-12-11) and only the first variant (seed 0) is loaded: a second variant would cost load time (each clip ~0.1 s). run_jump_grab (hips 7-13 m up),
# hang_idle_tired (the body flies), wall_down (a squat) and ladder_down (a bend) failed the look on the character (reel, 2026-12-11); leap_down and pole_down (hips 2.5-3 m) fail GvhmrPack's library check: kept, unrated, until their root height is fixed.
CURATED = {"hang_idle_a", "hang_look", "wall_up_a", "wall_up_b", "shimmy_left", "shimmy_right", "hop_up_hold", "pullup_top", "leap_forward", "leap_up",
           "leap_side_right", "leap_side_left", "ladder_up", "pole_up", "fall_catch", "slip_one_hand", "slip_fall",
           "vault_low", "vault_waist", "slide_feet", "roll_land", "hard_land", "wall_run"}
FLATTEN = {"pole_up", "rope_climb", "ladder_up", "wall_up_a", "wall_up_b"}  # climbs: the clip must end at the height it began (the game moves the body)
YAW = {"slide_low": 70.0}  # degrees the pelvis is turned about the vertical: this clip lies with its feet 70 degrees to one side of the way it travels
LOCK_XZ = {"slide_feet", "slide_low"}  # slides: the game moves the capsule, the clip must not move the pelvis off it (a curve of its own travel left the mesh 2-3 m off)
LOCK_HIPS = {"slip_one_hand"}  # clips played over the hang: the hands are held by IK on the ledge, so the pelvis must not move
LOOPS = {"hang_idle_a", "hang_idle_tired", "hang_look", "balance_beam"}
INPLACE = {"hang_idle_a", "hang_idle_tired", "hang_look", "hop_up_hold", "leap_forward", "leap_up", "leap_side_right", "leap_side_left", "vault_low", "vault_waist", "wall_run", "slide_feet", "slide_low", "pole_up"}  # (the body's own motion carries them)
# pack3 (beam / cover / ledge / bars / zipline, 2026-12-11): the picks of pick_best.py judged on stick strips by eye; the rest stay unrated (chaotic, flipping or lying clips). Only the pick's seed is rated.
CURATED3 = {"beam_walk", "beam_idle", "beam_turn_a", "beam_turn_b", "beam_sidestep", "beam_wobble", "cover_idle", "cover_peek", "ledge_walk_a", "sidle_wall", "rope_swing", "zip_hang", "monkey_bars_b", "stumble_catch"}
LOOPS |= {"beam_walk", "beam_idle", "beam_sidestep", "cover_idle", "ledge_walk_a", "sidle_wall", "zip_hang"}
INPLACE |= {"beam_walk", "beam_idle", "beam_turn_a", "beam_turn_b", "beam_sidestep", "beam_wobble", "cover_idle", "cover_peek", "ledge_walk_a", "sidle_wall", "rope_swing", "zip_hang", "monkey_bars_b", "stumble_catch"}
CATEGORY = {"hang": "Climb", "wall": "Climb", "shimmy": "Climb", "hop": "Climb", "drop": "Climb", "pullup": "Climb", "lower": "Climb", "leap": "Jump", "run": "Jump", "corner": "Climb",
            "pole": "Climb", "ladder": "Climb", "pipe": "Climb", "rope": "Climb", "fall": "Jump", "slip": "Jump", "vault": "Climb", "slide": "Roll", "roll": "Roll", "hard": "Jump",
            "climb": "Climb", "balance": "Walk", "beam": "Walk", "cover": "Walk", "sidle": "Walk", "stumble": "Walk", "sneak": "Walk", "crawl": "Walk", "tic": "Jump", "monkey": "Climb", "zip": "Climb", "ledge": "Climb", "bar": "Climb"}
PICKS_FILE = HY / f"picks_{pack}.json"  # (pick_best.py: the best seed per prompt, for a pack without a hand-made CURATED list)
PICKS = json.loads(PICKS_FILE.read_text(encoding="utf-8")) if PICKS_FILE.exists() else {}
FLATTEN_PREFIX = ("pole_up", "rope", "ladder", "wall_up", "wall_down")
catalog = json.loads((DIR / "catalog.json").read_text(encoding="utf-8"))
have = {e["name"] for e in catalog}
names = json.loads((HY / f"prompts_names_{pack}.json").read_text(encoding="utf-8"))
(DIR / "json").mkdir(exist_ok=True)
added = 0
for meta in names.values():
    key = meta["name"]
    for seed in range(4):
        src = HY / "clips" / pack / f"{key}_s{seed}.json"
        if not src.exists():
            continue
        name = "HY_" + "".join(p.capitalize() for p in key.split("_")) + f"_s{seed}"
        shutil.copy2(src, DIR / "json" / f"{name}.json")
        catalog[:] = [e for e in catalog if e["name"] != name]  # (re-running updates the rating)
        catalog.append({"name": name, "category": CATEGORY.get(key.split("_")[0], "Climb"), "rating": "usable" if ((key in CURATED and seed == 0) or (pack == "pack3" and key in CURATED3 and key in PICKS and PICKS[key]["seed"] == seed) or (pack != "pack3" and key in PICKS and PICKS[key]["seed"] == seed and not PICKS[key]["bad"])) else "unrated", "loop": key in LOOPS or key.startswith("hang_"),
                        "in_place": key in INPLACE or key.startswith("hang_"), "flatten_y": key in FLATTEN or key.startswith(FLATTEN_PREFIX), "lock_hips": key in LOCK_HIPS or key.startswith("hang_"), "lock_xz": key in LOCK_XZ, "yaw": YAW.get(key, 0.0), "damp": 0.5 if key == "slip_one_hand" else 1.0, "speed": 0.0, "hands": "relaxed", "prompt": meta["prompt"]})
        added += 1
# derived clips: a climb down is a climb up played backwards (the generator has no usable climb-down): (name, source clip, category)
for name, source in [("HY_WallDownR_s1", "HY_WallUpC_s1"), ("HY_WallDownRA_s0", "HY_WallUpA_s0"), ("HY_LadderDownR_s0", "HY_LadderUp_s0")]:
    if (DIR / "json" / f"{source}.json").exists():
        catalog[:] = [e for e in catalog if e["name"] != name]
        catalog.append({"name": name, "source": source, "reverse": True, "category": "Climb", "rating": "usable", "loop": False, "in_place": False, "flatten_y": True, "speed": 0.0, "hands": "relaxed", "prompt": "the climb up clip " + source + " played backwards"})
(DIR / "catalog.json").write_text(json.dumps(catalog, indent=1), encoding="utf-8")
print("added", added, "clips; total", len(catalog))
