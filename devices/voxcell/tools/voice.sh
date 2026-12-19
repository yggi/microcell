#!/usr/bin/env bash
# Rewrites src/voice_cells.h from voice/vox.cells with yggi/cells at microcell's pin; --check fails where it is stale.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
dev="$(cd "$here/.." && pwd)"
cells="$("$dev/../../tools/cells_vectors/fetch.sh")"
out="$(mktemp)"
(cd "$dev" && node --experimental-transform-types --no-warnings --import "$cells/tools/node-ts.mjs" tools/voice.ts "$cells" voice/vox.cells) > "$out"
if [ "${1:-}" = "--check" ]; then
  diff -u "$dev/src/voice_cells.h" "$out" && echo "voice_cells.h is current"
else
  mv "$out" "$dev/src/voice_cells.h" && echo "wrote src/voice_cells.h"
fi
