#!/usr/bin/env bash
# The cells bench's checks on the computer: src/instruments.h (and protocell's and fifth's) is the one cells writes at microcell's pin, and the
# board's code runs (built as a board builds the library, timed by this computer's clock; its numbers are a reference).
#   tools/cells_bench/run.sh
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
cells="$("$root/tools/cells_vectors/fetch.sh")"
if ! python3 "$here/instruments.py" "$cells/fixtures/native" | diff -q - "$here/src/instruments.h" > /dev/null; then
  echo "tools/cells_bench/src/instruments.h is not the one cells at the pin writes: run tools/cells_bench/instruments.py"; exit 1
fi
if ! python3 "$here/pieces.py" "$cells/fixtures/native" | diff -q - "$here/src/pieces.h" > /dev/null; then
  echo "tools/cells_bench/src/pieces.h is not the one cells at the pin writes: run tools/cells_bench/pieces.py"; exit 1
fi
"$root/devices/protocell/tools/instruments.sh" --check
if ! python3 "$root/devices/fifth/tools/cells_instruments.py" "$cells/fixtures/native" | diff -q - "$root/devices/fifth/src/cells/instruments.h" > /dev/null; then
  echo "devices/fifth/src/cells/instruments.h is not the one cells at the pin writes: run devices/fifth/tools/cells_instruments.py"; exit 1
fi
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
g++ -std=c++17 -O2 -Wall -Wextra -Werror -DMC_CELLS_REAL=float -DMC_CELLS_FAST=1 -pthread -I"$root/lib/microcell_core/src" "$here/desktop.cpp" -o "$work/bench"
"$work/bench"
