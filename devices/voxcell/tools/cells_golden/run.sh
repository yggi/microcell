#!/usr/bin/env bash
# The saw bass played by cells (at the commit cell-universe pins) and by src/cells_note.h, compared.
# Usage: run.sh [cells clone]; without one, yggi/cells is cloned at CELLS_COMMIT into a temp dir.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
CELLS_COMMIT=366d5b30  # cell-universe package.json's @yggi/cells pin
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cells="${1:-}"
if [ -z "$cells" ]; then
  git clone -q https://github.com/yggi/cells "$work/cells"
  git -C "$work/cells" checkout -q "$CELLS_COMMIT"
  cells="$work/cells"
fi
node "$here/ref.mjs" "$cells" "$work"
g++ -std=c++17 -O2 -o "$work/golden" "$here/golden.cpp"
"$work/golden" "$work"
