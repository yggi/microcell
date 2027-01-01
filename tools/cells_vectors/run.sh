#!/usr/bin/env bash
# yggi/cells' native vectors at the pinned tag (pin.txt) against microcell's cells interpreter (yggi/microcell#61):
# the bytecode read and written back as its core, and the core parser's tree against cells' own, for every example
# (those it reads) and seed instrument (all of them), and their renders of a key; then the same for r2.json's cases,
# rendered by cells at the tag here. Also checks that
# dictionary.h is the one the tag writes. The examples of profile 1 or less are laid by the planner against their
# events, and played live against cells' own player (pieces.ts).
#   tools/cells_vectors/run.sh
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
cells="$("$here/fetch.sh")"
tag="$(tr -d '[:space:]' < "$here/pin.txt")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
header="$root/lib/microcell_core/src/microcell/cells/dictionary.h"
cp "$header" "$work/dictionary.h"
(cd "$root" && node --experimental-transform-types --no-warnings --import "$cells/tools/node-ts.mjs" "$here/dictionary.ts" "$cells" "$tag" > /dev/null)
if ! diff -q "$work/dictionary.h" "$header" > /dev/null; then
  cp "$work/dictionary.h" "$header"
  echo "dictionary.h is not the one cells $tag writes: run tools/cells_vectors/dictionary.ts (see run.sh)"; exit 1
fi
# vox-cell's Cells check plays instruments from these vectors: its header must be the one this tag writes
if ! python3 "$root/devices/voxcell/tools/cells_instruments.py" "$cells/fixtures/native" | diff -q - "$root/devices/voxcell/src/cells_instruments.h" > /dev/null; then
  echo "devices/voxcell/src/cells_instruments.h is not the one cells $tag writes: run devices/voxcell/tools/cells_instruments.py"; exit 1
fi
# the pieces the live stage plays (profile 1 or less), as cells' own player plays them (pieces.ts)
node --experimental-transform-types --no-warnings --import "$cells/tools/node-ts.mjs" "$here/pieces.ts" "$cells" "$work/pieces" > /dev/null
export CELLS_PIECES="$work/pieces"
# every vector's header (its parameters and controls) as cells reads it, for the runner to hold bytecode.h to
node --experimental-transform-types --no-warnings --import "$cells/tools/node-ts.mjs" "$here/headers.ts" "$cells" "$cells/fixtures/native" "$work/headers.txt" > /dev/null
# (no fused multiply-adds, -ffp-contract=off: cells is JavaScript, which rounds each product, and a compiler that fuses
# some of them, as one targeting x86-64-v3 does, rounds the same sum two ways where it inlines it twice)
g++ -std=c++17 -O2 -ffp-contract=off -Wall -Wextra -I"$root/lib/microcell_core/src" "$here/runner.cpp" -o "$work/runner"
CELLS_HEADERS="$work/headers.txt" "$work/runner" "$cells/fixtures/native"
# the same as a board builds it (float, its pitch and level drawn per block: render.h MC_CELLS_FAST), to -70 dB
g++ -std=c++17 -O2 -ffp-contract=off -Wall -Wextra -DMC_CELLS_REAL=float -DMC_CELLS_FAST=1 -I"$root/lib/microcell_core/src" "$here/runner.cpp" -o "$work/fast"
CELLS_HEADERS="$work/headers.txt" "$work/fast" "$cells/fixtures/native"
# microcell's own cases (r2.json): the forms no seed instrument uses, rendered by cells at the tag and checked the same way
node --experimental-transform-types --no-warnings --import "$cells/tools/node-ts.mjs" "$here/r2.ts" "$cells" "$work/r2" > /dev/null
"$work/runner" "$work/r2"
"$work/fast" "$work/r2"
# the forms between the examples: 800 of them with a step or two changed at random (altered.ts, two seeds of 400, written
# side by side), at least 350 of each 400 laid, every one as cells lays it but those altered.known.txt lists
altered() {
  node --experimental-transform-types --no-warnings --import "$cells/tools/node-ts.mjs" "$here/altered.ts" "$cells" "$work/altered$1" 400 "$1" > /dev/null
  "$work/runner" "$work/altered$1" --notes 350 "$here/altered.known.txt" > "$work/altered$1.txt"
}
altered 2 & first=$!
altered 3 & second=$!
ok=0; wait "$first" || ok=1; wait "$second" || ok=1
cat "$work/altered2.txt" "$work/altered3.txt"
[ "$ok" = 0 ] || exit 1
# microcell's own live cases (live.json: MIDI on channels and slots, bends, velocities, a kit), played live the same way
node --experimental-transform-types --no-warnings --import "$cells/tools/node-ts.mjs" "$here/live.ts" "$cells" "$work/live" > /dev/null
CELLS_PIECES="$work/live" "$work/runner" "$work/live"
CELLS_PIECES="$work/live" "$work/fast" "$work/live"
# resonators moved by knobs, coupled, with an echo and a room (bodies.json), struck by keys, to -70 dB
node --experimental-transform-types --no-warnings --import "$cells/tools/node-ts.mjs" "$here/bodies.ts" "$cells" "$work/bodies" > /dev/null
g++ -std=c++17 -O2 -ffp-contract=off -Wall -Wextra -I"$root/lib/microcell_core/src" "$here/bodies.cpp" -o "$work/bodies-runner"
"$work/bodies-runner" "$work/bodies"
g++ -std=c++17 -O2 -ffp-contract=off -Wall -Wextra -DMC_CELLS_REAL=float -DMC_CELLS_FAST=1 -I"$root/lib/microcell_core/src" "$here/bodies.cpp" -o "$work/bodies-fast"
"$work/bodies-fast" "$work/bodies"
