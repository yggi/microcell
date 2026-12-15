#!/usr/bin/env bash
# fifth's touches as the brain takes them (lib microcell/brain/surface.h's touch calls): what each
# changes in the pattern, the Euclid lanes and the banks. The brain runs natively on tools/companion_golden's stubs.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
golden="$root/tools/companion_golden"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
g++ -std=c++17 -O1 -w -DARDUINO=10800 -I"$golden/stub" -I"$golden" -I"$root/lib/microcell_core/src" \
  -I"$root/devices/fifth/src" "$here/touch.cpp" -o "$work/touch"
"$work/touch"
