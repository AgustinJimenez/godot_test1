#!/usr/bin/env bash
set -euo pipefail

# Compact analyzer for the Foot IK v2 lab trace (native, no Python). See ToolAnalyze (native/planet_crust/src/tool_trace*).
cd "$(dirname "$0")/.."
godot --headless --path . res://scripts/analyze_v2_trace.tscn -- "$@" 2>&1 \
	| grep -v -E "(WARNING|GDScript backtrace|at: built_in_strtod|\[[0-9]+\])"
