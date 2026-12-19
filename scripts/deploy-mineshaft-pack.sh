#!/usr/bin/env bash
set -euo pipefail

release_id="\${1:?build_www.sh must pass the release UUID}"
: "\${MINECLONIA_DIR:?MINECLONIA_DIR must point to a checked-out Mineclonia source tree}"

target="$PWD/www/$release_id/packs/mineclonia.pack"
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT

mkdir -p "$stage/games/mineclonia" "$(dirname "$target")"

# Export the exact pinned Git tree (not its .git metadata) to the expected
# Luanti virtual-filesystem path.
git -C "$MINECLONIA_DIR" archive --format=tar HEAD \
  | tar -xf - -C "$stage/games/mineclonia"

test -s "$stage/games/mineclonia/game.conf"
test -s "$stage/games/mineclonia/LEGAL.md"
test -s "$stage/games/mineclonia/LICENSE.txt"

tar -C "$stage" -cf - . | zstd --ultra -19 -T0 -o "$target"

test -s "$target"
echo "Created Mineclonia game pack:"
du -h "$target"
