#!/usr/bin/env bash
# Plays songs on the brain (lib microcell/brain/song_player.h) and hears each note: the songs of the family's contract
# (test/test_song/vectors.json) as they say, a scene's controls, what is edited while a song plays, scenes and their order
# made, recorded and cut while it plays, a song taken, written,
# read and played again, an old set as a song, and the scenes on the controller's pads. The brain runs natively on tools/companion_golden's stubs.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
golden="$root/tools/companion_golden"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
g++ -std=c++17 -O1 -w -DARDUINO=10800 -I"$golden/stub" -I"$golden" -I"$root/lib/microcell_core/src" \
  -I"$root/devices/fifth/src" "$here/songs.cpp" -o "$work/songs"
"$work/songs" "$root/test/test_song/vectors.json"
