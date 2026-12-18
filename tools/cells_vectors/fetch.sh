#!/usr/bin/env bash
# Fetches yggi/cells at the tag in pin.txt (the release microcell's cells interpreter is held to) into
# .cache/cells, once: its native vectors (fixtures/native/) and the bytecode's dictionary come from there.
#   tools/cells_vectors/fetch.sh   (prints the checkout's path)
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
tag="$(tr -d '[:space:]' < "$here/pin.txt")"
dir="$root/.cache/cells-$tag"
if [ ! -f "$dir/fixtures/native/index.json" ]; then
  rm -rf "$dir"
  git -c advice.detachedHead=false clone --quiet --depth 1 --branch "$tag" https://github.com/yggi/cells.git "$dir" >&2
fi
echo "$dir"
