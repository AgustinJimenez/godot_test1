#!/bin/sh
# v2 foot IK suite. One command, run as v2 grows:
#   1. project checks (lint/import/parse)
#   2. the pure two-bone solver regression (no scene)
#   3. the lab acceptance scene (walks every surface: flat, ramps 15/30/45, stairs 0.10/0.20/0.35)
set -eu

project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
log=$(mktemp "${TMPDIR:-/tmp}/foot-ik-v2.XXXXXX")
trap 'rm -f "$log"' EXIT
status=0

run() {
	label=$1
	pattern=$2
	shift 2
	if ! "$@" >"$log" 2>&1; then
		cat "$log"
		printf 'FAIL %s\n' "$label"
		status=1
		return 0
	fi
	if ! grep -q "$pattern" "$log"; then
		cat "$log"
		printf 'FAIL %s (missing "%s")\n' "$label" "$pattern"
		status=1
		return 0
	fi
	grep "$pattern" "$log"
}

# Leg vibration as numbers (the live "the stairs shake" reports): per surface+animation of the LAST
# headless run's trace, per-frame motion from `trace_v2.sh --check --snaps`. Limits sit just above
# today's values, so a change that makes a walk shakier turns this red. Args: label surface animation
# max-foot-jump(m) max-knee-turn-p95(deg) max-knee-turn(deg) max-reversals(% of frames)
# max-ik-jerk-p95(m) max-ik-jerk(m): the per-frame change of what the IK ADDED to the animated foot.
# If the body moves it must be walking: frames of the last idle-check trace where the root moves over 0.6 m/s under an idle / landing clip (analyze_v2_trace.gd --still).
# The spawn's few-cm drop held the landing clip (19 frames, the body walking off at up to 3.2 m/s: it skated); now it hands over to the walk once its blend is done (4 frames).
still_check() {
	row=$("$project_dir/scripts/trace_v2.sh" --check --still 2>&1 | awk '/^STILL_CLIP_MOVING/ { print; exit }')
	n=$(echo "$row" | sed -n 's/.*frames=\([0-9]*\).*/\1/p')
	if [ -z "$n" ]; then
		printf 'FAIL %s (no STILL_CLIP_MOVING line)\n' "$1"
		status=1
	elif [ "$n" -le "$2" ]; then
		printf 'PASS %s: %s\n' "$1" "$row"
	else
		printf 'FAIL %s: %s (limit %s frames)\n' "$1" "$row" "$2"
		status=1
	fi
}

# Contact on the last headless run's trace (the stairs walks grade no contact themselves): see foot_ik_contact_check.py.
# Limits are today's counts (a surge: the walk speeding up and back, out of rhythm). Args: label max-flat-shift max-hops max-toe-pops max-surges
contact_check() {
	if row=$(python "$project_dir/scripts/foot_ik_contact_check.py" --check "$2" "$3" "$4" "$5" 2>&1); then
		printf 'PASS %s: %s\n' "$1" "$(echo "$row" | head -1)"
	else
		printf 'FAIL %s (limits %s/%s/%s/%s): %s\n' "$1" "$2" "$3" "$4" "$5" "$row"
		status=1
	fi
}

snap_check() {
	row=$("$project_dir/scripts/trace_v2.sh" --check --snaps 2>&1 | awk -v s="$2" -v a="$3" \
		'$1 == s && $2 == a { print $3, $8, $11, $13, $14, $(NF - 2), $NF; exit }')
	if [ -z "$row" ]; then
		printf 'FAIL %s (no %s %s frames in the trace)\n' "$1" "$2" "$3"
		status=1
		return 0
	fi
	if echo "$row" | awk -v f="$4" -v p="$5" -v k="$6" -v r="$7" -v jp="$8" -v jm="$9" \
		'{ exit !($2 <= f && $3 <= p && $4 <= k && 100 * $5 / $1 <= r && $6 <= jp && $7 <= jm) }'; then
		printf 'PASS %s: n=%s foot_max=%s knee_p95=%s knee_max=%s reversals=%s ik_jerk=%s/%s\n' "$1" $row
	else
		printf 'FAIL %s: n=%s foot_max=%s knee_p95=%s knee_max=%s reversals=%s ik_jerk=%s/%s (limits %s m, %s, %s deg, %s%%, jerk %s/%s)\n' \
			"$1" $row "$4" "$5" "$6" "$7" "$8" "$9"
		status=1
	fi
}

# The checks' limits were measured on the profile's catalog character (the default MotusMan mesh sinks its soles 3.7 cm below the origin and fails ~9 of them): only the saved
# parametric human (HumanAvatar) is switched off, so the results do not depend on whether this machine has one. PLAYER_STOCK_CHARACTER=1 forces the default mesh.
export PLAYER_HUMAN_CHARACTER=

# A stale script-class cache (a class_name added since the editor last ran) makes the avatar fail to compile and the whole suite silently runs on the fallback player.
godot --headless --path "$project_dir" --import >/dev/null 2>&1 || true

run "Project checks" "Project checks passed" \
	"$project_dir/scripts/check.sh"

# Standing on a ramp of every angle (5-70 degrees), facing six ways, no input: it must stay still up to the
# player's floor_max_angle and slide (only downhill, never walking) past it. The old 25 cm "void" test made
# the ledge nudge walk the body up a 44 degree ramp (1.8 m, walk clip, feet re-stepping).
run "Foot IK v2 slope sweep (still or slide, never walk)" "FOOT_IK_V2_SLOPE_SWEEP PASS" 	godot --headless --fixed-fps 60 --path "$project_dir" 	res://tests/manual/foot_ik_v2/foot_ik_v2_slope_sweep.tscn

run "Foot IK v2 solver regression" "FOOT_IK_V2_SOLVER_CHECK PASS" \
	godot --headless --path "$project_dir" --script \
	res://tests/manual/foot_ik_v2/foot_ik_v2_solver_check.gd

run "Torch arm hold (stays up while the chest twists; switches on from influence 0)" "TORCH_ARM_CHECK PASS" 	godot --headless --path "$project_dir" --script 	res://tests/manual/player/torch_arm_check.gd

run "Foot IK v2 native maths (matches the GDScript; SKIP when not built)" "FOOT_IK_V2_NATIVE_CHECK \(PASS\|SKIP\)" \
	godot --headless --path "$project_dir" --script \
	res://tests/manual/foot_ik_v2/foot_ik_v2_native_check.gd

# (the lab on the UAL walk was dropped: the game plays the temp walk, and the stairs' walk pace is now the clip's own, AGENT_TASKS/113: the UAL walk on stairs is a clip nobody sees at a pace nobody uses. The lab below walks the real one)

# The walk the player really sees in a window is the Mixamo temp walk; headless uses the UAL one unless --temp-walk (AGENT_TASKS/098).
# Printed, not graded yet: the right toe sinks ~8 cm into stair step 3 and the sole clip is 3-5 cm on the stairs with it.
idx=0
for lane in flat ramp15 ramp30 ramp45 stair010 stair020; do
	printf 'INFO real walk %s: %s\n' "$lane" "$(godot --headless --fixed-fps 60 --quit-after 600 --path "$project_dir" \
		res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-check --temp-walk --spot="$idx" 2>&1 |
		grep -o 'ankle_err=[^ ]* \|clip=[0-9.]*@[a-z0-9]* \|tip_clip_max=[0-9.]* tip_float_max=[0-9.]*' | tr '\n' ' ')"
	idx=$((idx + 1))
done

run "Foot IK v2 lab (all surfaces, the walk the player sees)" "FOOT_IK_V2_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 1600 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-check --temp-walk

snap_check "Foot IK v2 floor walk vibration" floor unarmed_walk 0.20 11.0 30.0 4.0 0.036 0.20

# The same replay at other physics rates (the rates were written for 60; AGENT_TASKS/098 tick-rate check).
for hz in 30 120; do
	run "Foot IK v2 idle replay at $hz Hz (run)" "FOOT_IK_V2_IDLE_CHECK PASS" \
		godot --headless --fixed-fps "$hz" --path "$project_dir" \
		res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --ticks="$hz"
	# The video-review replay (stopping on the 45 degree ramp, AGENT_TASKS/113): at 120 Hz the foot hung 6.6 cm up for ~4 frames right after the stop.
	run "Foot IK v2 hop-ramp replay at $hz Hz (run)" "FOOT_IK_V2_IDLE_CHECK PASS" \
		godot --headless --fixed-fps "$hz" --path "$project_dir" \
		res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --ticks="$hz" --hop-ramp2
done

# A continuous walk up the 0.10 m stairs (the live stairs): see snap_check.
run "Foot IK v2 stairs walk (run)" "FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 600 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --stairs-walk=0
snap_check "Foot IK v2 stairs walk vibration" stairs unarmed_walk 0.25 8.5 25.0 5.5 0.055 0.19

# The walk the player sees: the game plays the Mixamo walk (--temp-walk; headless otherwise keeps the UAL walk, another clip: the lab never showed the live stairs shake).
# Limits from the live log's reproduction (AGENT_TASKS/113): at the stair clip's pace (1.37) the same walk gave jerk 0.109/0.120, reversals 27/444 and a planted ankle sliding 1.17 m/s.
run "Foot IK v2 stairs walk, the walk the player sees (run)" "FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --stairs-walk=0 --walk-frames=420 --temp-walk
snap_check "Foot IK v2 stairs walk, the walk the player sees" stairs unarmed_walk 0.28 11.5 24.0 7.5 0.08 0.15
contact_check "Foot IK v2 stairs walk up contact" 3 3 15 1
still_check "Foot IK v2 the body moves only while a walk plays (spawn landing, up)" 8

# The same stairs walked DOWN from the top tread (a stuck foot used to snap forward on release).
run "Foot IK v2 stairs walk down (run)" "FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 600 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --stairs-walk=0:down --temp-walk
snap_check "Foot IK v2 stairs walk down vibration" stairs unarmed_walk 0.18 10.0 26.0 5.5 0.04 0.17
contact_check "Foot IK v2 stairs walk down contact" 7 0 14 1
still_check "Foot IK v2 the body moves only while a walk plays (spawn landing, down)" 8

# The live log of a leg shake: idle on the top tread, then walk BACKWARD down while the speed builds
# (0.05 m further along the treads gave a 45 deg knee snap at the idle -> walk switch; now 22 deg).
run "Foot IK v2 stairs walk backward (run)" "FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 700 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --stairs-walk=0:back:0.05
snap_check "Foot IK v2 stairs walk backward vibration" stairs unarmed_walk 0.30 11.0 28.0 5.5 0.045 0.28

# Strafing sideways along a tread and climbing at 45 degrees (the keys the live play used on the
# stairs): the IK jerk is the number that was 3x the flat floor's in the live log.
# (sidedown jerk limit 0.065 since the height spring, AGENT_TASKS/098: the typical per-frame change rose 0.034 -> 0.060 because a hop is spread over
# several frames, while the worst frame fell 0.107 -> 0.079)
for mode in sidel:unarmed_walk_left:0.32:16.0:36.0:6.5:0.08:0.25 \
	sider:unarmed_walk_right:0.26:15.0:33.0:6.5:0.05:0.14 \
	diagl:unarmed_walk:0.20:11.5:20.0:6.5:0.11:0.15 \
	diagr:unarmed_walk:0.17:11.0:23.0:6.5:0.06:0.15 \
	sideup:unarmed_walk_left:0.30:13.0:36.0:15.0:0.10:0.29 \
	sidedown:unarmed_walk_right:0.24:14.5:31.0:9.5:0.065:0.20; do
	IFS=: read -r name anim foot knee knee_max rev jerk jerk_max <<EOT
$mode
EOT
	run "Foot IK v2 stairs walk $name (run)" "FOOT_IK_V2_IDLE_CHECK PASS" \
		godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
		res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check \
		--stairs-walk=0:$name --temp-walk
	snap_check "Foot IK v2 stairs walk $name vibration" stairs "$anim" "$foot" "$knee" "$knee_max" \
		"$rev" "$jerk" "$jerk_max"
done

# The same animation with the IK off next to v2 on a flat pad (foot_ik_v2_viewer.tscn): the worst
# distance of any leg or body bone between the two. On flat floor the animation must look the same.
# Limits sit just above today's values, except idle (0.04): its right knee is bent a different way.
cmp_out=$(godot --headless --fixed-fps 60 --quit-after 400 --path "$project_dir" \
	res://tests/manual/foot_ik_v2/foot_ik_v2_viewer.tscn 2>&1 | grep V2_COMPARISON || true)
for pair in unarmed_idle:0.04 unarmed_walk:0.17 unarmed_sprint:0.045 unarmed_walk_left:0.08 \
	unarmed_walk_right:0.09 unarmed_walk_fwd_left:0.16 unarmed_walk_fwd_right:0.14 \
	unarmed_crouch_walk:0.055 unarmed_crouch_idle:0.18; do
	anim=${pair%%:*}
	limit=${pair##*:}
	row=$(printf '%s\n' "$cmp_out" | awk -v a="moves/$anim" '$2 == a { print $4, $5; exit }')
	diff=${row%% *}
	diff=${diff#max_diff_m=}
	bone=${row##* }
	bone=${bone#bone=}
	if [ -n "$diff" ] && awk -v d="$diff" -v l="$limit" 'BEGIN { exit !(d <= l) }'; then
		printf 'PASS Foot IK v2 same as the animation (%s): worst bone %s %.1f cm (limit %.1f)\n' \
			"$anim" "$bone" "$(awk -v d="$diff" 'BEGIN { print d * 100 }')" "$(awk -v l="$limit" 'BEGIN { print l * 100 }')"
	else
		printf 'FAIL Foot IK v2 same as the animation (%s): worst bone %s %s m (limit %s)\n' \
			"$anim" "${bone:-?}" "${diff:-?}" "$limit"
		status=1
	fi
done

# Foot turn: how far the IK turns each foot away from the animation on flat floor (mean over the
# run, degrees). A turned sole lifts the heel or toe off the floor even when every bone is within a
# few cm (the user's "foot does not touch the floor with F6 on" report). Limits sit just above
# today's values (the foot keeps the animation's pitch on a level floor). Run twice: with
# the original UAL walks (the headless default) and with the walks the player really uses
# (--temp-walk: the Mixamo walk and the ALS side walks).
foot_turn_check() {
	local label=$1 out=$2
	shift 2
	local pair anim limit row deg
	for pair in "$@"; do
		anim=${pair%%:*}
		limit=${pair##*:}
		row=$(printf '%s\n' "$out" | awk -v a="moves/$anim" '$2 == a { print $6; exit }')
		deg=${row#foot_deg_mean=}
		if [ -n "$deg" ] && awk -v d="$deg" -v l="$limit" 'BEGIN { exit !(d <= l) }'; then
			printf 'PASS Foot IK v2 foot turn %s (%s): mean %s deg (limit %s)\n' "$label" "$anim" "$deg" "$limit"
		else
			printf 'FAIL Foot IK v2 foot turn %s (%s): mean %s deg (limit %s)\n' "$label" "$anim" "${deg:-?}" "$limit"
			status=1
		fi
	done
}
foot_turn_check "UAL walks" "$cmp_out" unarmed_crouch_idle:0.2 unarmed_idle:0.2 unarmed_walk:0.2 unarmed_sprint:0.2 \
	unarmed_walk_left:0.2 unarmed_walk_right:0.2 unarmed_walk_fwd_left:0.2 \
	unarmed_walk_fwd_right:0.2 unarmed_crouch_walk:0.2
temp_out=$(godot --headless --fixed-fps 60 --quit-after 400 --path "$project_dir" \
	res://tests/manual/foot_ik_v2/foot_ik_v2_viewer.tscn -- --temp-walk 2>&1 | grep V2_COMPARISON || true)
foot_turn_check "player walks" "$temp_out" unarmed_crouch_idle:0.2 unarmed_idle:0.2 unarmed_walk:0.2 unarmed_sprint:0.2 \
	unarmed_walk_left:0.2 unarmed_walk_right:0.2 unarmed_walk_fwd_left:0.2 \
	unarmed_walk_fwd_right:0.2 unarmed_crouch_walk:0.2

# Pelvis drop: on flat floor the animation's own height must stand (the crouch idle used to sink
# 0.40 m: its thigh is swung past the old 100 deg hip limit, the foot looked unreachable). Worst drop
# after the start-up, per animation, in metres.
pelvis_drop_check() {
	local label=$1 out=$2 limit=$3 anim row drop
	for anim in unarmed_idle unarmed_walk unarmed_sprint unarmed_walk_left unarmed_walk_right \
		unarmed_walk_fwd_left unarmed_walk_fwd_right unarmed_crouch_idle unarmed_crouch_walk; do
		row=$(printf '%s\n' "$out" | awk -v a="moves/$anim" '$2 == a { print $10; exit }')
		drop=${row#pelvis_drop_m=}
		if [ -n "$drop" ] && awk -v d="$drop" -v l="$limit" 'BEGIN { exit !(d <= l) }'; then
			printf 'PASS Foot IK v2 pelvis drop %s (%s): %s m (limit %s)\n' "$label" "$anim" "$drop" "$limit"
		else
			printf 'FAIL Foot IK v2 pelvis drop %s (%s): %s m (limit %s)\n' "$label" "$anim" "${drop:-?}" "$limit"
			status=1
		fi
	done
}
pelvis_drop_check "UAL walks" "$cmp_out" 0.05
pelvis_drop_check "player walks" "$temp_out" 0.05

# Standing at the side of the 15 degree ramp with the right foot over a 65 cm drop (live log): no foot
# may hover. The player slides in (PlayerLedgeNudge) until both feet are planted; the idle after the
# landing must have both feet at_target and none released.
godot --headless --fixed-fps 60 --quit-after 400 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --spawn=ramp-edge >"$log" 2>&1 || true
edge_idle=$("$project_dir/scripts/trace_v2.sh" --check --segments 2>&1 | grep -E "^f[0-9]+-[0-9]+ unarmed_idle" | tail -1)
if [ -n "$edge_idle" ] && ! printf '%s' "$edge_idle" | grep -q "released"; then
	printf 'PASS Foot IK v2 standing at the ramp side: both feet planted after the slide\n'
else
	printf 'FAIL Foot IK v2 standing at the ramp side: a foot hovers (%s)\n' "${edge_idle:-no idle segment}"
	status=1
fi

# The user's report as a test: stand on the closest ramp and strafe left/right while a ray cast
# from above compares the sole/toe against the REAL ramp surface (independent of the modifier).
run "Foot IK v2 ramp strafe (user scenario)" "FOOT_IK_V2_RAMP_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 1200 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-ramp-check

# The same ramp strafe with the walk the player really sees in a window (the Mixamo temp walk; the headless one is the UAL walk): the foot of a part-planted step must lie on
# the slope (align_foot's slope boost in foot_ik_core_native.cpp). It floated 9.5 cm over the 15 degree ramp before (limit 8 cm).
run "Foot IK v2 ramp strafe, the walk the player sees" "FOOT_IK_V2_RAMP_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 1200 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-ramp-check --temp-walk

# The last frame of a live session as a test: idle across the ramp slope after a run, a jump onto
# the ramp and two walk/stop cycles. Both toe tips must be on the floor (the downhill foot used to
# hang 4-8 cm up). Fails with --foot-ik-v2-no-pelvis-drop.
run "Foot IK v2 idle across ramp slope (live regression)" "FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 1600 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check

# Same history on the 30 degree ramp (the "next ramp" from the live log): the downhill foot's
# ankle sits >25 cm above the slope, which used to read as a swing foot and was never corrected.
run "Foot IK v2 idle across 30 deg ramp (live regression)" "FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 1600 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --ramp-index=1

# And the 45 degree ramp, which the replay's jump cannot reach, so the character starts on it. The
# downhill foot's floor is ~1.1 m from the hip there: only a deep (~0.36 m) pelvis drop reaches it.
run "Foot IK v2 idle across 45 deg ramp (live regression)" "FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 1600 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check \
	--ramp-index=2 --start-on-ramp

# Facing UP the 45 degree ramp (the live log's last frame): the rear foot's floor is out of reach even
# after a deep pelvis drop, so at rest the foot is also brought in toward the body. Toe tip AND heel
# are graded.
run "Foot IK v2 idle facing up the 45 deg ramp (live regression)" "FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 1600 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check \
	--ramp-index=2 --uphill

# Idle on the 0.10 m stairs with the shoe tip against the next riser (live log): the clearance pass
# used to lift the whole foot onto the higher tread (heel floating 10.6 cm); now it slides back.
run "Foot IK v2 idle on stairs, tip against a riser (live regression)" "FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --stairs

# 0.38 m below (live log). No foot may hover: the body slides to a safe zone where both feet have
# ground (PlayerLedgeNudge, like Uncharted 4), it does not squat. Float limit 0.04 m.
# 0.38 m below (live log). That foot used to hang 30 cm up; it now squats to put it on the floor.
run "Foot IK v2 idle on the stairs' edge, one foot on the floor (live regression)" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --stairs-edge

# A jump on the 45 degree ramp (live log): the standing-still squat used to fire in the air and on
# landing, pushing the pelvis 0.2-0.4 m down and back up. It must stay within 0.10 m for the jump.
run "Foot IK v2 jump on the 45 deg ramp keeps the pelvis up (live regression)" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --jump45

# A jump forward onto the stairs (live log): the standing pose after the landing is graded (no toe clip or float, pelvis in place).
run "Foot IK v2 jump onto the stairs settles (live regression)" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --jump-stairs

# Run, jump, turn about 230 degrees in the air (live log): the body lands sliding backward while the keys say forward; the clip must follow the body (not walk the wrong way for more than a few frames).
run "Foot IK v2 jump turned in the air plays the clip of the way the body goes (live regression)" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --jump-turn

# Sprinting up a 30 degree ramp (live report): the sprint used to hold 5.8 m/s and its clip; it must end, slow to the climb pace and play the slope clip.
run "Foot IK v2 sprint up a slope slows down and plays the slope clip (live regression)" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --sprint-slope

# Crouching is disabled on the 30 and 45 degree ramps (user request) and still works on the floor.
run "Foot IK v2 no crouching on the 45 degree ramp" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 600 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --crouch-ramp
run "Foot IK v2 no crouching on the 30 degree ramp" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 600 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --crouch-ramp --ramp-index=1
run "Foot IK v2 crouching still works on the floor" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 600 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --crouch-ramp --on-floor

# A mouse turn in place (live log: the feet slid with the body): the planted feet stay fixed and step at the twist limit, on the flat floor and on the 30 and 45 degree ramps.
run "Foot IK v2 turn in place steps the feet (30 degree ramp)" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --turn-ramp
run "Foot IK v2 turn in place steps the feet (45 degree ramp)" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --turn-ramp --ramp-index=2
run "Foot IK v2 turn in place steps the feet (flat floor)" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --turn-ramp --on-floor
# Crouched: the stance stands wider than the lock's FAR, the foot was released and re-pinned every 6 frames (a 4.7 cm hop each: 59 slide frames).
run "Foot IK v2 turn in place crouched steps the feet (flat floor)" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --turn-ramp --turn-crouch --on-floor
# A mouse flick (360 deg/s, a full circle each way): the animated ankle moves 4 cm a frame, the lock used to give up (SETTLED 0.04) and the feet rode the body: 62-72 slide frames.
run "Foot IK v2 fast turn in place steps the feet (30 degree ramp)" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --turn-ramp --turn-fast
run "Foot IK v2 fast turn in place steps the feet (45 degree ramp)" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --turn-ramp --turn-fast --ramp-index=2
run "Foot IK v2 fast turn in place steps the feet (flat floor)" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --turn-ramp --turn-fast --on-floor

# Walking up and down a steep ramp with the body turned sideways (live report): the sideways pace is capped like the slope walk and the pelvis sinks for a foot out of reach.
# The limits are today's measured worst hang of a planted foot (target 0.08 m): they only catch a regression.
# KNOWN OPEN, not graded here: the 30 degree ramp (--look-sides --ramp-index=1): the right foot's correction swings 0.28 m sideways and 0.3 m up in 5 frames at the start of the strafe down, and the leg reaches an impossible pose (TURN_FAULT, foot_step 9.9). Present before the strafe pace cap and the sink option.
run "Foot IK v2 sideways walk up and down the 45 degree ramp (no worse than today)" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --look-sides --ramp-index=2 --look-limit=0.09
run "Foot IK v2 sideways walk up and down the flat floor" \
	"FOOT_IK_V2_IDLE_CHECK PASS" \
	godot --headless --fixed-fps 60 --quit-after 900 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check --look-sides --on-floor

# Turn in place on the stairs, 2 degrees at a time through a full circle (v1's rotation-snap idea).
# A resting foot turned toward the next riser used to be lifted 10 cm onto it (heel 8 cm under the
# tread) and popped 0.28 m when a turn crossed a riser (now a step). Each offset along the treads
# puts the riser under the foot at a different spot; -1.41:-0.39 is the live pose of a reported pop.
# (dz=0.24 is KNOWN OPEN: the riser retreat gives up after 4 tries and lifts the foot 10 cm onto the
# next tread; more retreats only moved the failure to other offsets - see AGENT_TASKS/035 item 8.)
for dz in 0 0.12 -0.12 -1.41:-0.39; do
	run "Foot IK v2 turn in place on the stairs, dz=$dz (regression)" "FOOT_IK_V2_IDLE_CHECK PASS" \
		godot --headless --fixed-fps 60 --quit-after 2800 --path "$project_dir" \
		res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check \
		--stairs-turn=$dz
done

# The default live spawn standing still for 700 frames (headless, so it writes the CHECK trace and
# never a live session's): no joint may rotate more than 15 degrees in one frame. The idle loop made
# the knee's bend direction hover around the rest pole and a hard switch flipped it 47 degrees with
# the foot not moving (a leg pop the foot / floor checks cannot see).
godot --headless --fixed-fps 60 --quit-after 700 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn >"$log" 2>&1
knee=$("$project_dir/scripts/trace_v2.sh" --check --snaps --from 40 2>&1 |
	awk '$1 == "stairs" && $2 == "unarmed_idle" { print $13; exit }')
if [ -n "$knee" ] && awk -v k="$knee" 'BEGIN { exit !(k <= 15.0) }'; then
	printf 'PASS Foot IK v2 idle leg pop: max joint rotation in one frame %s deg\n' "$knee"
else
	printf 'FAIL Foot IK v2 idle leg pop: max joint rotation in one frame %s deg (limit 15)\n' "${knee:-?}"
	status=1
fi


# The knee's sideways offset over the same idle run (frames 100+) must stay steady: it used to swing
# 0.00 .. 0.115 m side to side because the animated knee swayed with the hips (limit 4 cm spread).
trace=$(ls "$HOME/Library/Application Support/Godot/app_userdata/"*/foot_ik_v2_check.jsonl \
	"$HOME/.local/share/godot/app_userdata/"*/foot_ik_v2_check.jsonl \
	"${APPDATA:-/nonexistent}/Godot/app_userdata/"*/foot_ik_v2_check.jsonl 2>/dev/null | head -1)
spread=$(jq -r '.feet.right.pose.final.knee_offset_right_m // empty' "$trace" | tail -n +100 |
	awk 'NR == 1 { lo = hi = $1 } { if ($1 < lo) lo = $1; if ($1 > hi) hi = $1 } END { print hi - lo }')
if [ -n "$trace" ] && [ -n "$spread" ] && awk -v s="$spread" 'BEGIN { exit !(s <= 0.04) }'; then
	printf 'PASS Foot IK v2 idle knee sway: side offset spread %s m\n' "$spread"
else
	printf 'FAIL Foot IK v2 idle knee sway: side offset spread %s m (limit 0.04)\n' "${spread:-?}"
	status=1
fi

# The pelvis through the replay's landings (AGENT_TASKS/098): it used to stop dead from fall speed in one frame (a snap) and now eases down,
# so it must neither jump between frames nor dip past the landing dip (LANDING_ABSORB / MAX_LANDING_DIP 0.10 + the usual 0.02-0.05 drop).
godot --headless --fixed-fps 60 --path "$project_dir" res://tests/manual/playground/general_playground.tscn -- --foot-ik-v2-idle-check >"$log" 2>&1 # its own 60 Hz replay: the trace is of this run
landing=$(jq -r '.body.pelvis_drop // empty' "$trace" | awk 'NR > 1 { d = $1 - prev; if (d < 0) d = -d; if (d > step) step = d } { prev = $1; if ($1 > top) top = $1 } END { printf "%.3f %.3f", top, step }')
if [ -n "$trace" ] && awk -v s="$landing" 'BEGIN { split(s, v, " "); exit !(v[1] > 0 && v[1] <= 0.13 && v[2] <= 0.035) }'; then
	printf 'PASS Foot IK v2 landing: pelvis drop max / largest one-frame change %s m\n' "$landing"
else
	printf 'FAIL Foot IK v2 landing: pelvis drop max / largest one-frame change %s m (limits 0.13 / 0.035)\n' "${landing:-?}"
	status=1
fi

# Turning in place on open floor and at the ramp side: the worst poses, printed to compare (no limits yet).
for spot in flat-turn ramp-edge-turn; do
	godot --headless --fixed-fps 60 --quit-after 1300 --path "$project_dir" \
		res://tests/manual/playground/general_playground.tscn -- --spawn="$spot" >"$log" 2>&1 || true
	printf "INFO %s: %s\n" "$spot" "$("$project_dir/scripts/edge_turn_report.sh" 2>/dev/null || true)"
	# Limits (AGENT_TASKS/113: the video review found these two had none), just above today's values. The stepper works in world space, so the 45 degree one-frame snap turns
	# no longer slide a planted foot 0.32 m (foot_max 0.03-0.05 m); the knee turn (46-50 deg) and the IK jerk max are the leg following that one-frame body turn.
	if [ "$spot" = flat-turn ]; then
		snap_check "Foot IK v2 turn in place, open floor (idle trace)" floor unarmed_idle 0.05 5.0 50.0 0.5 0.032 0.32
	else
		snap_check "Foot IK v2 turn in place, ramp side (idle trace)" ramp unarmed_idle 0.07 4.0 52.0 0.8 0.032 0.32
	fi
done

# The ragdoll (AGENT_TASKS/003): knocked down on a flat floor it goes limp like a person: no explosion, every joint inside its human range (soft limits: +25 deg for a few
# frames after an impact), nothing through the floor, at rest, lying, and curled up (the knees and hips well bent) instead of lying in a T.
for ragdoll_scenario in fall push jump die; do
	run "Ragdoll lab: $ragdoll_scenario (human joint ranges, comes to rest curled up)" \
		"RAGDOLL_RESULT PASS" \
		godot --headless --fixed-fps 60 --quit-after 800 --path "$project_dir" \
		res://tests/manual/ragdoll/ragdoll_lab.tscn -- --scenario=$ragdoll_scenario
done
# Through the game's own path (Player.stun: the cloth taps, the capsule following the body): a push from every side, a car's blow, and a fall towards a wall (the hands hold on to it).
for ragdoll_scenario in push pushback pushside fast wall; do
	run "Ragdoll lab, the game's path: $ragdoll_scenario" 		"RAGDOLL_RESULT PASS" 		godot --headless --fixed-fps 60 --quit-after 800 --path "$project_dir" 		res://tests/manual/ragdoll/ragdoll_lab.tscn -- --scenario=$ragdoll_scenario --real
done
# A blow on a character that is down, or getting up, throws it again, from the pose on screen (the stun course cylinders too).
run "Second blow: a fallen or rising character reacts to another hit" \
	"REHIT_RESULT PASS" \
	godot --headless --fixed-fps 60 --quit-after 6000 --path "$project_dir" \
	res://tests/manual/ragdoll/rehit_check.tscn
# A small blow is a stagger (the body keeps its feet), a medium one a stagger that ends in a fall, a hard one a fall at once (Player.hit).
run "Stagger: small blows only stagger, medium ones stagger then fall, hard ones fall" 	"STAGGER_RESULT PASS" 	godot --headless --fixed-fps 60 --quit-after 2000 --path "$project_dir" 	res://tests/manual/ragdoll/stagger_check.tscn

# Locomotion transitions (idle, walk, sprint, stop, back, strafes, diagonal, crouch, jump, roll): the largest rotation any joint makes in ONE frame of the final pose.
# The limit is today's measured worst (a regression guard); the per-segment table printed by the lab lists the snaps that are still there (AGENT_TASKS/099).
run "Locomotion transitions: no joint turns more than the measured worst in one frame" \
	"SNAP_RESULT PASS" \
	godot --headless --fixed-fps 60 --path "$project_dir" \
	res://tests/manual/locomotion/transition_snap_lab.tscn

# The same sequence on a slope, up and down (limits: today's worst plus a margin; the 30 deg uphill 72 deg is a jump's foot, the clip's own).
for slope_run in "15 62" "-15 62" "30 62" "-30 62"; do
	set -- $slope_run
	run "Locomotion transitions on a $1 degree slope" \
		"SNAP_RESULT PASS" \
		godot --headless --fixed-fps 60 --path "$project_dir" \
		res://tests/manual/locomotion/transition_snap_lab.tscn -- --slope="$1" --limit="$2"
done

# The same sequence walked from a flat floor onto a slope (up and down): the edge is crossed during the walk / sprint (limits: today's worst plus a margin; the jump's foot is the clip's own).
for edge_run in "15 62" "-15 66" "30 75" "-30 62"; do
	set -- $edge_run
	run "Locomotion transitions across a slope edge of $1 degrees" \
		"SNAP_RESULT PASS" \
		godot --headless --fixed-fps 60 --path "$project_dir" \
		res://tests/manual/locomotion/transition_snap_lab.tscn -- --ramp-edge="$1" --limit="$2"
done

# The mouse: slow turns, flicks, spins, walking and sprinting while turning (head and body yaw): no joint (the spine, neck and head included) turns more than the measured worst in one frame.
for look_run in "0 45" "30 45" "-30 45"; do
	set -- $look_run
	run "Mouse look transitions on a $1 degree slope" \
		"SNAP_RESULT PASS" \
		godot --headless --fixed-fps 60 --path "$project_dir" \
		res://tests/manual/locomotion/transition_snap_lab.tscn -- --look --slope="$1" --limit="$2"
done

# The stun lab: platforms with sliding pillars and a sweeper bar; the character walks into a cylinder, is knocked down (ragdoll) for a few seconds and gets up (Player.stun).
run "IK lab stun course (x = 30): a hit by a cylinder stuns the character (ragdoll) and it recovers" \
	"STUN_RESULT PASS" \
	godot --headless --fixed-fps 60 --quit-after 2400 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --stun-check
run "IK lab stun course: a sliding (orange) pillar passing through the character stuns it" 	"STUN_RESULT PASS" 	godot --headless --fixed-fps 60 --quit-after 3000 --path "$project_dir" 	res://tests/manual/playground/general_playground.tscn -- --stun-check --stun-pillar

# Every ordered pair of 8 locomotion states (56 transitions): the worst one-frame joint turn of any transition. The roughest are the exits from the sprint (60 deg: the sprint's own leg speed plus a blend start, AGENT_TASKS/099).
run "Locomotion blend pairs: no transition turns a joint more than the measured worst in one frame" \
	"SNAP_RESULT PASS" \
	godot --headless --fixed-fps 60 --path "$project_dir" \
	res://tests/manual/locomotion/transition_snap_lab.tscn -- --pairs --limit=65

# The weapons (AGENT_TASKS/103): the stick, the pistol and the machine gun through the real Player: exclusive equipping, reloading from the shared 9mm ammo, a semi-automatic pistol,
# an automatic machine gun, their damage, and the stick's melee blow (aimed from the chest along the look direction).
run "Weapons: stick, pistol (semi-automatic) and machine gun (automatic) equip, reload, fire and hit" \
	"WEAPONS_RESULT PASS" \
	godot --headless --fixed-fps 60 --quit-after 1800 --path "$project_dir" \
	res://tests/manual/weapons/weapons_check.tscn

# The dummy drops of the IK v2 lab (task 003): four stations (stairs, ramp, 3 m and 5.5 m ledges) where dummy characters are shoved down in a loop: each one is knocked down and gets up,
# no NaN, no explosion, none through the floor.
run "IK v2 lab dummy drops (ragdoll falls in a loop)" \
	"DUMMY_RESULT PASS" \
	godot --headless --fixed-fps 60 --quit-after 3200 --path "$project_dir" \
	res://tests/manual/playground/general_playground.tscn -- --dummy-check

exit "$status"
