#!/usr/bin/env bash
set -euo pipefail

release_id="\${1:?build_www.sh must pass the release UUID}"
: "\${MINECLONIA_DIR:?MINECLONIA_DIR must point to a checked-out Mineclonia source tree}"

target="$PWD/www/$release_id/packs/mineclonia.pack"
mkdir -p "$(dirname "$target")"

# The pack root contains games/mineclonia/.
tar --exclude=.git -C "$(dirname "$MINECLONIA_DIR")" \
  -cf - "$(basename "$MINECLONIA_DIR")" \
  | zstd --ultra -19 -T0 -o "$target"

test -s "$target"
echo "Created Mineclonia pack:"
du -h "$target"
