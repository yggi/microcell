#!/usr/bin/env bash
# fifth's face played by a finger without a Tab5 (tools/fifth_face/touch.cpp): taps, holds and drags on
# each kind of control, and what each asks of the brain. Fails when one asks the wrong thing.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
g++ -std=c++17 -w -I"$here/stub" -I"$root/devices/fifth/src" -I"$root/lib/microcell_core/src" "$here/touch.cpp" -o "$work/touch"
"$work/touch" > "$work/out.txt" || { grep -E "^(ok|FAIL)" "$work/out.txt"; exit 1; }
grep -E "^(ok|FAIL)" "$work/out.txt"
