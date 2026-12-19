#!/usr/bin/env bash
set -euo pipefail

# The browser engine build is produced by GitHub Actions. Vercel only downloads
# and publishes that already-tested static bundle; it does not compile C++.
ENGINE_RELEASE_TAG="${MINESHAFT_ENGINE_RELEASE_TAG:-engine-spike-${VERCEL_GIT_COMMIT_SHA:-547887a8f35d}}"
ASSET_URL="https://github.com/adityaravalla027/Mineshaft/releases/download/${ENGINE_RELEASE_TAG}/mineshaft-web-engine.tar.gz"

tmp_dir="$(mktemp -d)"
trap 'rm -rf "$tmp_dir"' EXIT
archive="$tmp_dir/mineshaft-web-engine.tar.gz"

# The Vercel preview can start before the GitHub Actions publisher finishes.
# Retry the immutable release URL for up to 30 minutes.
downloaded=false
for attempt in $(seq 1 180); do
  if curl --fail --location --silent --show-error "$ASSET_URL" --output "$archive"; then
    downloaded=true
    break
  fi
  sleep 10
done

if [ "$downloaded" != true ] || [ ! -s "$archive" ]; then
  echo "The engine bundle release $ENGINE_RELEASE_TAG was not published."
  exit 1
fi

mkdir -p www
tar -xzf "$archive" -C www

test -s www/index.html
release_dir="$(find www -mindepth 1 -maxdepth 1 -type d | head -1)"
test -n "$release_dir"
test -s "$release_dir/luanti.js"
test -s "$release_dir/luanti.wasm"
test -s "$release_dir/packs/mineclonia.pack"

echo "Mineshaft browser bundle extracted successfully."
du -sh www
