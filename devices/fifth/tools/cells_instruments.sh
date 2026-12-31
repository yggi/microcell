#!/usr/bin/env bash
# Rewrites src/cells/instruments.h with yggi/cells at microcell's pin (cells_instruments.py); --check fails where it is stale.
# Lifted from devices/protocell/tools/instruments.sh.
set -euo pipefail
dev="$(cd "$(dirname "$0")/.." && pwd)"
cells="$("$dev/../../tools/cells_vectors/fetch.sh")"
out="$(mktemp)"
trap 'rm -f "$out"' EXIT
python3 "$dev/tools/cells_instruments.py" "$cells" "$dev" > "$out"
if [ "${1:-}" = "--check" ]; then
  diff -u "$dev/src/cells/instruments.h" "$out" && echo "fifth's cells/instruments.h is current"
else
  cat "$out" > "$dev/src/cells/instruments.h" && echo "wrote src/cells/instruments.h"
fi
