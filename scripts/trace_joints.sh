#!/usr/bin/env bash
set -euo pipefail

# Snaps in a whole-skeleton joint trace (user://skeleton_joints.jsonl from `--joint-log=trace`, or user://animation_joints.jsonl
# from animation_joint_check `--trace`, via `--trace <path>`). See ToolAnalyze (native/planet_crust/src/tool_trace*).
cd "$(dirname "$0")/.."
godot --headless --path . res://scripts/analyze_joint_trace.tscn -- "$@" 2>&1 \
	| grep -v -E "(WARNING|GDScript backtrace|at: built_in_strtod|\[[0-9]+\])"
