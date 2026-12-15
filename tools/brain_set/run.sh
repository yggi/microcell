#!/usr/bin/env bash
# Takes a set from the brain, writes it, reads it and gives it to a fresh brain: the same set comes
# back (lib microcell/brain/set_io.h). The brain runs natively on tools/companion_golden's stubs.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
golden="$root/tools/companion_golden"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
g++ -std=c++17 -O1 -w -DARDUINO=10800 -I"$golden/stub" -I"$golden" -I"$root/lib/microcell_core/src" \
  -I"$root/devices/fifth/src" "$here/roundtrip.cpp" -o "$work/roundtrip"
"$work/roundtrip"
