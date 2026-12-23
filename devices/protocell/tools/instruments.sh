#!/usr/bin/env bash
# Rewrites src/instruments.h with yggi/cells at microcell's pin (tools/instruments.py); --check fails where it is stale.
set -euo pipefail
dev="$(cd "$(dirname "$0")/.." && pwd)"
cells="$("$dev/../../tools/cells_vectors/fetch.sh")"
out="$(mktemp)"
python3 "$dev/tools/instruments.py" "$cells" "$dev" > "$out"
if [ "${1:-}" = "--check" ]; then
  diff -u "$dev/src/instruments.h" "$out" && echo "instruments.h is current"
else
  cat "$out" > "$dev/src/instruments.h" && echo "wrote src/instruments.h"
fi
