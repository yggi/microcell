#!/usr/bin/env bash
# Replays one scripted session (demo arp and beat, scenes, notes, sustain, CCs, drums, mappings,
# colour orders, gamma, the test pattern, the boot rainbow) on ChromaField's engine as it was at
# a commit and as it is now, on several geometries, and compares every frame: the logical frame
# and the bytes sent to the LEDs. Host floats: the same compiler on both sides.
#   tools/chroma_golden/run.sh [commit]   (default 5fb2eb9, the last with the engine in the device)
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
commit="${1:-5fb2eb9}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
git -C "$root" show "$commit:devices/chromafield/src/engine.h" > "$work/old_engine.h"
cp "$here/old.cpp" "$here/session.h" "$work/"
fail=0
for geo in 20x20 8x8 60x1 16x9 32x8; do
  w="${geo%x*}"; h="${geo#*x}"
  flags=(-std=c++17 -O2 -I"$here/stub" -I"$root/lib/microcell_core/src" -DMATRIX_W="$w" -DMATRIX_H="$h")
  g++ "${flags[@]}" "$work/old.cpp" -o "$work/old"
  g++ "${flags[@]}" "$here/new.cpp" -o "$work/new"
  for mode in "" rainbow; do
    if diff <("$work/old" $mode) <("$work/new" $mode) > /dev/null; then
      echo "$geo ${mode:-plain}: identical ($("$work/new" $mode | tail -1))"
    else
      echo "$geo ${mode:-plain}: DIFFERENT"; diff <("$work/old" $mode) <("$work/new" $mode) || true; fail=1
    fi
  done
done
exit $fail
