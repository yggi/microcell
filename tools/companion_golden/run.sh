#!/usr/bin/env bash
# Plays one scripted session (session.h) on companion as it was at a commit and as it is now, and
# compares every byte each sends: to the Launchkey (pads, button LEDs, OLED) and to Bus A, B and C
# (notes, CCs, NRPNs, programs, clock), each stamped with the session's time. The check that
# splitting companion into components changed nothing it does.
#   tools/companion_golden/run.sh [commit]   (default f6fa047, companion before the split)
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
commit="${1:-f6fa047}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/old"
git -C "$root" archive "$commit" devices/companion/src lib/microcell_core/src | tar -x -C "$work/old"
flags=(-std=c++17 -O1 -w -DARDUINO=10800 -I"$here/stub" -I"$here")
g++ "${flags[@]}" -I"$work/old/lib/microcell_core/src" -I"$work/old/devices/companion/src" \
  "$here/old.cpp" -o "$work/old.bin"
g++ "${flags[@]}" -I"$root/lib/microcell_core/src" -I"$root/devices/companion/src" \
  "$here/new.cpp" -o "$work/new.bin"
"$work/old.bin" > "$work/old.txt"
"$work/new.bin" > "$work/new.txt"
sends="$(grep -vc '^#' "$work/new.txt" || true)"
if cmp -s "$work/old.txt" "$work/new.txt"; then
  echo "identical: $sends sends ($(grep -c ' lk\.' "$work/new.txt") to the Launchkey, $(grep -Ec ' [ABC]\.' "$work/new.txt") to the buses)"
else
  echo "DIFFERENT from $commit:"
  diff "$work/old.txt" "$work/new.txt" | head -60 || true
  exit 1
fi
