#!/usr/bin/env bash
set -euo pipefail

# Compact trace analyzer wrapper for token-efficient logging via a native Godot tool
cd "$(dirname "$0")/.."
godot --headless --path . res://scripts/analyze_trace.tscn -- "$@" 2>&1 | grep -v -E "(WARNING|GDScript backtrace|at: built_in_strtod|\[[0-9]+\])"
