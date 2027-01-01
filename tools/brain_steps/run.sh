#!/usr/bin/env bash
# fifth's own sequencer and cells' Sequencer play the same steps alike (compare.cpp, lib brain/track_cells.h).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
golden="$root/tools/companion_golden"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
g++ -std=c++17 -O1 -w -DARDUINO=10800 -DMC_CELLS_STEPS_MOST=96 -I"$golden/stub" -I"$golden" -I"$root/lib/microcell_core/src" \
  -I"$root/devices/fifth/src" "$here/compare.cpp" -o "$work/compare"
[ -n "${KEEP:-}" ] && cp "$work/compare" "$KEEP"
"$work/compare"
