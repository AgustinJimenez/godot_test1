#!/usr/bin/env python3
"""Contact checks of a foot IK v2 lab trace (the stairs walks grade vibration only, not contact).

Usage: foot_ik_contact_check.py TRACE.jsonl|--check [max_flat_shift max_hops max_toe_pops]
--check reads the trace of the last headless lab run (user://foot_ik_v2_check.jsonl).
Prints CONTACT with the three counts; exit 1 when one is over its limit. With a fourth limit, max_surges, it also
counts speed surges.

  flat_shift  planted foot-frames on the floor still carrying a support shift over 1 cm
  hops        a foot that rises over 4 cm in a frame and drops over 4 cm in the next
  toe_pops    a planted toe whose clearance grows over 5 cm in a frame on the same tread
  surges      the walking speed rising over 0.2 m/s and falling back within 20 rows (the walk out of rhythm)
"""
import json
import math
import os
import sys

PLANTED = 0.9
SURGE = 0.2
SURGE_ROWS = 20
FLOOR_Y = 0.02


def counts(rows):
    flat_shift, hops, toe_pops = [], [], []
    for side in ("left", "right"):
        feet = [row["feet"][side] for row in rows]
        for i in range(1, len(feet)):
            now, before = feet[i], feet[i - 1]
            ground = (now.get("ground") or [0, 0, 0])[1]
            tread = (before.get("ground") or [0, 0, 0])[1]
            name = "%s%d" % (side[0], i)
            if now["plant_weight"] >= PLANTED:
                if ground < FLOOR_Y and abs(now.get("support_shift") or 0) > 0.01:
                    flat_shift.append(name)
                grew = (now.get("tip_clearance") or 0) - (before.get("tip_clearance") or 0)
                if grew > 0.05 and abs(ground - tread) < 0.01:
                    toe_pops.append(name)
            if i + 1 < len(feet):
                rise = now["foot_pos"][1] - before["foot_pos"][1]
                if rise > 0.04 and feet[i + 1]["foot_pos"][1] - now["foot_pos"][1] < -0.04:
                    hops.append(name)
    return flat_shift, hops, toe_pops


def surges(rows):
    speed = [math.hypot(row["velocity"][0], row["velocity"][2]) for row in rows]
    found, i = [], 1
    while i < len(speed):
        low = min(speed[max(0, i - SURGE_ROWS):i])
        after = speed[i + 1:i + 1 + SURGE_ROWS]
        if speed[i] - low > SURGE and after and speed[i] - min(after) > SURGE and speed[i] >= max(after):
            found.append(str(i))
            i += SURGE_ROWS  # one surge, one count
        i += 1
    return found


def check_trace():
    data = os.environ.get("APPDATA")
    folder = os.path.join(data, "Godot") if data else os.path.expanduser("~/.local/share/godot")
    return os.path.join(folder, "app_userdata", "SurvivalHorrorFps", "foot_ik_v2_check.jsonl")


def main():
    path = check_trace() if sys.argv[1] == "--check" else sys.argv[1]
    with open(path, encoding="utf-8") as trace:
        rows = [json.loads(line) for line in trace]
    found = counts(rows)
    found = list(found) + [surges(rows)]
    limits = [int(v) for v in sys.argv[2:6]]
    print("CONTACT frames=%d flat_shift=%d hops=%d toe_pops=%d surges=%d" % ((len(rows),) + tuple(map(len, found))))
    for name, events in zip(("flat_shift", "hops", "toe_pops", "surges"), found):
        if events:
            print("  %s: %s" % (name, " ".join(events[:12])))
    sys.exit(1 if any(len(e) > limit for e, limit in zip(found, limits)) else 0)


if __name__ == "__main__":
    main()
