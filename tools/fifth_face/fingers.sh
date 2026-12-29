#!/usr/bin/env bash
# Whether a finger finds everything on fifth's face: each target measured in millimetres on the Tab5's
# 5" screen (tools/fifth_face/fingers.cpp). Fails when one is smaller than mc::ui::FINGER_MM.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
g++ -std=c++17 -O1 -w -I"$here/stub" -I"$root/devices/fifth/src" -I"$root/lib/microcell_core/src" "$here/fingers.cpp" -o "$work/fingers"
"$work/fingers" > "$work/out.txt" || { grep -E "^(ok|FAIL)" "$work/out.txt"; exit 1; }
grep -E "^(ok|FAIL)" "$work/out.txt"
