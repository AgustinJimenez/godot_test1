#!/usr/bin/env bash
set -euo pipefail

readonly PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
readonly PARSE_LOG="$(mktemp)"
trap 'rm -f "${PARSE_LOG}"' EXIT

cd "${PROJECT_ROOT}"

# gdlint keeps GDScript under 1000 lines (.gdlintrc); the same ceiling for the native sources. The listed files are older than the rule
# (FastNoiseLite.h is third party): take one off the list when it is split.
echo "==> Native source size"
readonly OVERSIZE_ALLOWED=" FastNoiseLite.h plant_mesh_native.cpp human_hair_native.cpp planet_crust_native.cpp foot_ik_core_native.cpp tree_archetypes_native.cpp procedural_walk_native.cpp planet_scatter_native.cpp planet_map_ui_native.cpp "
oversize=0
for source_file in native/planet_crust/src/*.cpp native/planet_crust/src/*.h native/planet_crust/src/*.inc; do
	lines="$(wc -l <"${source_file}")"
	if ((lines > 1000)) && [[ "${OVERSIZE_ALLOWED}" != *" ${source_file##*/} "* ]]; then
		echo "${source_file}: ${lines} lines (max 1000)" >&2
		oversize=1
	fi
done
((oversize == 0)) || exit 1

if [[ -x "${PROJECT_ROOT}/.venv/bin/gdlint" ]]; then
	readonly GDLINT="${PROJECT_ROOT}/.venv/bin/gdlint"
elif command -v gdlint >/dev/null 2>&1; then
	readonly GDLINT="$(command -v gdlint)"
else
	echo "gdlint is required. Install development tools with:" >&2
	echo "  python3 -m venv .venv" >&2
	echo "  .venv/bin/python -m pip install -r requirements-dev.txt" >&2
	exit 1
fi

if ! command -v godot >/dev/null 2>&1; then
	echo "godot 4.8 is required and must be available on PATH." >&2
	exit 1
fi

echo "==> Linting GDScript"
"${GDLINT}" .

echo "==> Parsing Python"
# One run as a scene, so the autoloads (PlayerProfile, GraphicsSettings...) exist: `--check-only --script`
# per file cannot resolve them and failed on every script that names one.
if ! godot --headless --path . res://scripts/parse_all.tscn >"${PARSE_LOG}" 2>&1; then
	echo "GDScript parse failed:" >&2
	grep -a "PARSEFAIL\|SCRIPT ERROR" "${PARSE_LOG}" >&2
	exit 1
fi

echo "Project checks passed."
