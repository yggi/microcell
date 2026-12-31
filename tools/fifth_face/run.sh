#!/usr/bin/env bash
# fifth's face as PNGs, one a page, and the Library, without a Tab5: devices/fifth/src/face_view.h compiled against a
# stand-in M5Unified that prints each drawing call, then drawn by render.py (Pillow).
#   tools/fifth_face/run.sh [out dir]   (default /tmp/fifth_face)
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
out="${1:-/tmp/fifth_face}"
mkdir -p "$out"
g++ -std=c++17 -w -I"$here/stub" -I"$root/devices/fifth/src" -I"$root/lib/microcell_core/src" "$here/sim.cpp" -o "$out/sim"
for page in $(python3 -c "import json,sys; print(' '.join(c['id'] for c in json.load(open(sys.argv[1]))['choices']))" "$root/devices/fifth/layouts/face.json"); do
  "$out/sim" "$root/devices/fifth/layouts/face.json" "$page" > "$out/$page.txt"
  python3 "$here/render.py" "$out/$page.txt" "$out/$page.png"
  echo "$out/$page.png"
done
# fifth's own screens: the Library, a tab each, its question before a load, the keyboard for a name, Settings
for own in songs load name scenes patterns instruments touchpresets settings; do
  "$out/sim" "$root/devices/fifth/layouts/face.json" "@$own" > "$out/$own.txt"
  python3 "$here/render.py" "$out/$own.txt" "$out/$own.png"
  echo "$out/$own.png"
done
