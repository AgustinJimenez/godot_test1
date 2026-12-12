"""Record every visual test of the suite on video and have the local vision model judge it against a description of what the test is SUPPOSED to show.

For each test: the stock engine runs the scene windowed on the second monitor with --write-movie (one Godot at a time), ffmpeg makes an mp4, review.py cuts it into
contact sheets and asks the model (llama-server on port 8099, see review.py) whether the frames match the description and how natural the motion is.
The report (one markdown file, a table plus each answer) goes to E:/Temp/claude/ikvideo/suite_review/REPORT.md. Tests that are only numbers (solver maths, project checks) have no video.

Run:  python tools/video_review/review_tests.py [--only id1,id2] [--list] [--sheets 2]
Needs: the llama-server running (review.py's docstring), ffmpeg on PATH, E:/Temp/claude/stockbin/godot (the stock engine shim). Takes a while: do not run it while building the DLL.
"""
import argparse
import os
import subprocess
import sys
import time

PROJECT = "E:/repo/godot_projects/godot_test1"
GODOT = "E:/Godot/4.7.2/Godot_v4.7.2-stable_win64_console.exe"
OUT = "E:/Temp/claude/ikvideo/suite_review"
LAB = "res://tests/manual/playground/general_playground.tscn"
SNAP = "res://tests/manual/locomotion/transition_snap_lab.tscn"
RAGDOLL = "res://tests/manual/ragdoll/ragdoll_lab.tscn"
WEAPONS = "res://tests/manual/weapons/weapons_check.tscn"
SWEEP = "res://tests/manual/foot_ik_v2/foot_ik_v2_slope_sweep.tscn"

LAB_CONTEXT = "A third-person view of a human character in a test lab with a flat floor, ramps (15, 30 and 45 degrees) and stairs. "
IK = "The feet must stay planted on the surface (no floating, no sinking into it, no sliding while planted), the legs must bend naturally, the pelvis must not jerk."

# id, title, scene, args after `--`, frames, what the test is supposed to show
TESTS = [
    ("slope_sweep", "Slope sweep", SWEEP, ["--angles=15,30,44,60", "--yaws=0,90,180"], 5000,
     "The character stands on a ramp that changes angle and the character's facing changes. It must stand still or slide into place, never take walking steps. " + IK),
    ("lab_all_surfaces", "Lab: all surfaces", LAB, ["--foot-ik-v2-check"], 1600,
     LAB_CONTEXT + "The character walks over the flat floor, up and down the ramps and the stairs in turn. " + IK),
    ("lab_all_surfaces_player_walk", "Lab: all surfaces, the player's walk", LAB, ["--foot-ik-v2-check", "--temp-walk"], 1600,
     LAB_CONTEXT + "The same walk over every surface but with the walk animation the player really sees. " + IK),
    ("stairs_walk_run", "Stairs walk (run)", LAB, ["--foot-ik-v2-idle-check", "--stairs-walk=0"], 600,
     LAB_CONTEXT + "The character runs up a staircase. Each foot must land on a tread, no foot through a riser, no floating between steps."),
    ("stairs_walk_down", "Stairs walk down (run)", LAB, ["--foot-ik-v2-idle-check", "--stairs-walk=0:down"], 600,
     LAB_CONTEXT + "The character runs down a staircase. Each foot lands on a tread, no floating, no sinking."),
    ("stairs_walk_back", "Stairs walk backward", LAB, ["--foot-ik-v2-idle-check", "--stairs-walk=0:back:0.05"], 700,
     LAB_CONTEXT + "The character walks backwards on the stairs. The feet must land on treads, the body must stay upright."),
    ("ramp_strafe", "Ramp strafe", LAB, ["--foot-ik-v2-ramp-check"], 1200,
     LAB_CONTEXT + "The character walks sideways across a ramp (not up or down it). The feet must lift and step, stay on the slope surface and not slide."),
    ("idle_ramp", "Idle across a ramp slope", LAB, ["--foot-ik-v2-idle-check"], 1600,
     LAB_CONTEXT + "The character stands still across a ramp. Both feet must sit on the slope without floating or sinking and the legs must not twitch."),
    ("idle_ramp_30", "Idle across the 30 degree ramp", LAB, ["--foot-ik-v2-idle-check", "--ramp-index=1"], 1600,
     LAB_CONTEXT + "The character stands still across the 30 degree ramp. Feet on the slope, no floating, no sinking, no twitching."),
    ("idle_ramp_45", "Idle across the 45 degree ramp", LAB, ["--foot-ik-v2-idle-check", "--ramp-index=2", "--start-on-ramp"], 1600,
     LAB_CONTEXT + "The character stands still across the steep 45 degree ramp. Feet on the slope, legs not over-bent or twisted."),
    ("idle_up_45", "Idle facing up the 45 degree ramp", LAB, ["--foot-ik-v2-idle-check", "--ramp-index=2", "--uphill"], 1600,
     LAB_CONTEXT + "The character stands facing up the steep ramp. One foot is higher than the other; both rest on the surface."),
    ("idle_stairs", "Idle on stairs, tip against a riser", LAB, ["--foot-ik-v2-idle-check", "--stairs"], 900,
     LAB_CONTEXT + "The character stands on a staircase with a toe against a riser. The toe must not go through the riser, the feet rest on the treads."),
    ("idle_stairs_edge", "Idle on the stairs' edge", LAB, ["--foot-ik-v2-idle-check", "--stairs-edge"], 900,
     LAB_CONTEXT + "The character stands at the stairs' edge with one foot on the floor and one on a tread. Both feet must touch their surface."),
    ("jump_45", "Jump on the 45 degree ramp", LAB, ["--foot-ik-v2-idle-check", "--jump45"], 900,
     LAB_CONTEXT + "The character jumps on the steep ramp and lands. The pelvis must stay up after landing (the character must not collapse into a squat) and the legs must absorb the landing naturally."),
    ("jump_stairs", "Jump onto the stairs", LAB, ["--foot-ik-v2-idle-check", "--jump-stairs"], 900,
     LAB_CONTEXT + "The character jumps onto the stairs and lands. After landing it settles with both feet on treads, no sliding, no pop."),
    ("jump_turn", "Jump turned in the air", LAB, ["--foot-ik-v2-idle-check", "--jump-turn"], 900,
     LAB_CONTEXT + "The character jumps while turning in the air. The jump animation must match the direction the body travels, no leg twisting."),
    ("sprint_slope", "Sprint up a slope", LAB, ["--foot-ik-v2-idle-check", "--sprint-slope"], 900,
     LAB_CONTEXT + "The character sprints up a slope. It must slow down on the slope and play the slope clip: leaning forward, feet lifting onto the slope, no sliding."),
    ("crouch_ramp_45", "No crouching on the 45 degree ramp", LAB, ["--foot-ik-v2-idle-check", "--crouch-ramp"], 600,
     LAB_CONTEXT + "The character tries to crouch on the steep 45 degree ramp. It must NOT crouch (stays standing) because crouching is not allowed on that slope."),
    ("crouch_ramp_30", "No crouching on the 30 degree ramp", LAB, ["--foot-ik-v2-idle-check", "--crouch-ramp", "--ramp-index=1"], 600,
     LAB_CONTEXT + "The character tries to crouch on the 30 degree ramp. It must stay standing."),
    ("crouch_floor", "Crouching works on the floor", LAB, ["--foot-ik-v2-idle-check", "--crouch-ramp", "--on-floor"], 600,
     LAB_CONTEXT + "The character drops onto the floor, then crouches (the test first lands the character): after landing it must go down into a natural crouch (knees bent, torso lower) smoothly and hold it still."),
    ("turn_30", "Turn in place (30 degree ramp)", LAB, ["--foot-ik-v2-idle-check", "--turn-ramp"], 900,
     LAB_CONTEXT + "The character turns on the spot on a 30 degree ramp. It must step its feet as it turns (not spin on planted feet or twist the legs)."),
    ("turn_45", "Turn in place (45 degree ramp)", LAB, ["--foot-ik-v2-idle-check", "--turn-ramp", "--ramp-index=2"], 900,
     LAB_CONTEXT + "The character turns on the spot on the 45 degree ramp, stepping its feet, not twisting its legs."),
    ("turn_floor", "Turn in place (flat floor)", LAB, ["--foot-ik-v2-idle-check", "--turn-ramp", "--on-floor"], 900,
     LAB_CONTEXT + "The character turns on the spot on the flat floor, stepping its feet around, not twisting its legs or sliding."),
    ("turn_crouched", "Turn in place crouched", LAB, ["--foot-ik-v2-idle-check", "--turn-ramp", "--turn-crouch", "--on-floor"], 900,
     LAB_CONTEXT + "The character turns on the spot while crouched on the floor, stepping its feet, staying crouched."),
    ("turn_fast_30", "Fast turn (30 degree ramp)", LAB, ["--foot-ik-v2-idle-check", "--turn-ramp", "--turn-fast"], 900,
     LAB_CONTEXT + "The character turns quickly on the spot on the 30 degree ramp. The feet must step quickly with no leg flip or snap."),
    ("turn_fast_45", "Fast turn (45 degree ramp)", LAB, ["--foot-ik-v2-idle-check", "--turn-ramp", "--turn-fast", "--ramp-index=2"], 900,
     LAB_CONTEXT + "A quick turn on the 45 degree ramp: stepping feet, no leg flip or snap."),
    ("turn_fast_floor", "Fast turn (flat floor)", LAB, ["--foot-ik-v2-idle-check", "--turn-ramp", "--turn-fast", "--on-floor"], 900,
     LAB_CONTEXT + "A quick turn on the flat floor: stepping feet, no leg flip or snap."),
    ("sideways_45", "Sideways walk on the 45 degree ramp", LAB, ["--foot-ik-v2-idle-check", "--look-sides", "--ramp-index=2", "--look-limit=0.09"], 900,
     LAB_CONTEXT + "The character walks up and down the steep ramp while looking to the sides. Feet on the slope, steps lifting, no sliding."),
    ("sideways_floor", "Sideways walk on the flat floor", LAB, ["--foot-ik-v2-idle-check", "--look-sides", "--on-floor"], 900,
     LAB_CONTEXT + "The character walks while looking to the sides on the flat floor. A normal natural walk."),
    ("snap_lab", "Locomotion transitions", SNAP, [], 2400,
     "A character goes through locomotion transitions (idle, walk, run, sprint, crouch, turn, roll, stop). Each change of movement must blend smoothly: no limb may flip or snap between frames."),
    ("snap_pairs", "Locomotion blend pairs", SNAP, ["--pairs", "--limit=65"], 9000,
     "A character blends between pairs of locomotion clips. Every blend must be smooth: no limb flips, no sudden pose jumps."),
    ("stun_course", "Stun course", LAB, ["--stun-check", "--saved-character"], 3000,
     "A character stands on a platform where a long red bar sweeps round. The bar hits the character: it must go limp and fall like a real person (ragdoll, clothes following the body, no limbs through the floor), "
     "lie for a few seconds, then get up smoothly and walk away with its legs moving."),
    ("dummy_drops", "Dummy drops", LAB, ["--dummy-check", "--dummy-cam"], 3200,
     "Several dummy characters are shoved down a staircase, a ramp and off ledges (3 m and 5.5 m), one per station, again and again. Each must fall like a limp person and then get up; none may explode, spin wildly or sink through the floor."),
    ("hit_lanes", "Hit reactions: boxes at 5 speeds", LAB, ["--hit-check", "--hit-cam=lanes"], 700,
     "Five dummy characters stand side by side, each facing an orange-to-red box that slides towards it, at 1.5, 3, 5, 8 and 12 m/s (labelled above each dummy); all five boxes arrive together. Each dummy must go limp and be thrown forward "
     "(away from the box), arms covering the head at first, and the faster the box the farther and harder the dummy goes: the 1.5 m/s one hardly moves, the 12 m/s one is flung several metres. No dummy may explode, spin wildly or sink into the floor."),
    ("hit_cars", "Hit reactions: cars at 3 speeds", LAB, ["--hit-check", "--hit-cam=cars"], 700,
     "Three dummy characters stand in a row, each facing a red car that drives at it at 18, 36 and 65 km/h (labelled). Each dummy is hit, goes limp and is thrown forward; the faster the car the farther and harder it is thrown (the 65 km/h one flies many metres). "
     "The body must stay one connected human shape (no stretched or detached limbs), nothing explodes or sinks into the floor."),
    ("hit_brutes", "Hit reactions: big enemies", LAB, ["--hit-check", "--hit-cam=brutes"], 700,
     "Big enemies (about 2.6 m tall, boxy green and red-brown giants) attack dummy characters: two giants charge at 4 and 8 m/s into their dummies (shoulder charge), and a third giant, standing beside its dummy, swings an arm sideways and throws it. "
     "Each dummy must go limp and be thrown away from the blow, the faster the charge the farther; no exploding, no sinking into the floor."),
    ("hit_pad", "Hit reactions: launch pad", LAB, ["--hit-check", "--hit-cam=pad"], 800,
     "A dummy character stands on a round pad. The pad glows orange while it charges, then throws the dummy up and forward into a heap of crates in front of a wall: the dummy flies, hits the crates (they scatter), lands limp on the floor. "
     "No exploding, no sinking into the floor, the body keeps a human shape."),
    ("ragdoll_fall", "Ragdoll: fall", RAGDOLL, ["--scenario=fall", "--real"], 700,
     "A standing character goes limp and falls to the floor. It must crumple like a person (knees and hips folding, curling toward a fetal position), limbs within human range, nothing through the floor."),
    ("ragdoll_push", "Ragdoll: push", RAGDOLL, ["--scenario=push", "--real"], 700,
     "A standing character is pushed hard from behind, falls forward and ends curled up on the floor, limbs not bending the wrong way."),
    ("ragdoll_pushback", "Ragdoll: pushed backwards", RAGDOLL, ["--scenario=pushback", "--real"], 700,
     "A standing character is pushed hard from the front and falls backwards onto its back. The arms must react to the fall (thrown out and back, not the same pose as a forward fall), the clothes must stay on the body, and it ends curled up on the floor."),
    ("ragdoll_pushside", "Ragdoll: pushed sideways", RAGDOLL, ["--scenario=pushside", "--real"], 700,
     "A standing character is pushed hard from the side and falls sideways. The arms must react to the fall (the arm on the falling side reaches down, the other covers the head), the clothes stay on the body, and it ends curled up on the floor."),
    ("ragdoll_fast", "Ragdoll: hit by a car", RAGDOLL, ["--scenario=fast", "--real"], 700,
     "A standing character is hit very hard from behind (a car), is thrown several metres forward and tumbles to a rest on the floor. The arms must go to the head, the clothes must stay on the body, no limb may stretch or detach, nothing sinks into the floor."),
    ("ragdoll_stagger_small", "Stagger: small shove", RAGDOLL, ["--scenario=stagger2", "--real"], 420,
     "A standing character is shoved lightly from the front. It must NOT fall: it staggers backwards with a step or two, the chest leaning back, the arms flying out for balance, then it stands again. No ragdoll, no sliding feet."),
    ("ragdoll_stagger_side", "Stagger: sideways shove", RAGDOLL, ["--scenario=stagger_side", "--real"], 420,
     "A standing character is shoved lightly from the side. It must NOT fall: it side-steps to catch its balance (a wide stance), the arms out, then stands again."),
    ("ragdoll_stagger_fall", "Stagger that ends in a fall", RAGDOLL, ["--scenario=stagger3", "--real"], 520,
     "A standing character is shoved harder. It tries to keep its balance with a step or two, loses it and falls: the arms go to the head, it ends curled up on the floor."),
    ("ragdoll_wall", "Fall towards a wall", RAGDOLL, ["--scenario=wall", "--real"], 520,
     "A standing character is pushed towards a wall. It must put its hands out and hold on to the wall to soften the impact (arms against the wall), then slide down and lie at the foot of the wall. The clothes stay on the body."),
    ("ragdoll_getup", "Ragdoll: get up", RAGDOLL, ["--scenario=getup", "--real"], 520,
     "A character is knocked down, lies for about two seconds, then gets up. It must NOT pop upright: it rolls onto its knees, puts a hand on a knee, rises through a crouch and stands, the clothes staying on the body, no limb through the floor."),
    ("ragdoll_jump", "Ragdoll: jump", RAGDOLL, ["--scenario=jump", "--real"], 700,
     "A character goes limp in the air and lands on the floor like a person, ending curled up."),
    ("ragdoll_die", "Ragdoll: die", RAGDOLL, ["--scenario=die", "--real"], 700,
     "A character's health runs out and it collapses as a limp body onto the floor, curled up, limbs in human range."),
    ("weapons", "Weapons", WEAPONS, [], 1800,
     "A THIRD-PERSON view from behind a character that starts in a T-pose for a moment, then holds weapons in its right hand in turn: a pistol, a machine gun and a wooden stick (a long pole). "
     "Each weapon model must be visible in the hand, one at a time. (The test itself fires the weapons from the camera; only the held model and the character are visible.)"),
]


def run(cmd, env=None):
    return subprocess.run(cmd, env=env, capture_output=True, text=True)


def record(test, out_dir):
    tid, title, scene, args, frames, expect = test
    avi = os.path.join(out_dir, tid + ".avi")
    mp4 = os.path.join(out_dir, tid + ".mp4")
    if os.path.exists(avi):
        os.remove(avi)
    env = dict(os.environ) # (the recordings use the saved human character, the one the user plays: not the stock one the numeric checks were measured on)
    cmd = [GODOT, "--path", PROJECT, "--screen", "1", "--windowed", "--write-movie", avi, "--fixed-fps", "60", "--quit-after", str(frames), scene]
    if scene == LAB and "--saved-character" not in args:
        args = args + ["--saved-character"]
    if args:
        cmd += ["--"] + args
    start = time.time()
    result = run(cmd, env)
    lines = [line for line in (result.stdout + result.stderr).splitlines() if "RESULT" in line or "_CHECK PASS" in line or "_CHECK FAIL" in line or "SCRIPT ERROR" in line or "SWEEP PASS" in line or "SWEEP FAIL" in line]
    if not os.path.exists(avi):
        return None, lines, time.time() - start
    run(["ffmpeg", "-y", "-loglevel", "error", "-i", avi, "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "24", mp4])
    os.remove(avi)
    return mp4, lines, time.time() - start


def review(test, mp4, out_dir, sheets):
    tid, title, scene, args, frames, expect = test
    review_py = os.path.join(os.path.dirname(os.path.abspath(__file__)), "review.py")
    cmd = [sys.executable, review_py, mp4, "--sheets", str(sheets), "--cols", "4", "--rows", "3", "--expect", expect, "--out", os.path.join(out_dir, tid + "_review")]
    return run(cmd).stdout.strip()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", default="")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--sheets", type=int, default=2)
    options = ap.parse_args()
    if options.list:
        for test in TESTS:
            print(test[0], "-", test[1])
        return
    wanted = [name for name in options.only.split(",") if name]
    selected = [test for test in TESTS if not wanted or test[0] in wanted]
    os.makedirs(OUT, exist_ok=True)
    report_name = "REPORT.md" if not wanted else "REPORT_" + "_".join(wanted)[:60] + ".md" # a partial run must not replace the full report
    rows = []
    body = []
    for test in selected:
        tid, title = test[0], test[1]
        print("RECORD", tid, flush=True)
        mp4, lines, seconds = record(test, OUT)
        if mp4 is None:
            rows.append("| %s | no video | %s |" % (title, "; ".join(lines)))
            continue
        print("REVIEW", tid, flush=True)
        answer = review(test, mp4, OUT, options.sheets)
        rows.append("| %s | %s | %s |" % (title, "; ".join(lines) or "-", os.path.basename(mp4)))
        body.append("## %s (`%s`)\n\nExpected: %s\n\nTest output: %s\n\n%s\n" % (title, tid, test[5], "; ".join(lines) or "-", answer))
        with open(os.path.join(OUT, report_name), "w", encoding="utf-8") as f:
            f.write("# Video review of the suite\n\n| test | its own result | video |\n|---|---|---|\n" + "\n".join(rows) + "\n\n" + "\n".join(body))
    print("DONE", os.path.join(OUT, report_name))


if __name__ == "__main__":
    main()
