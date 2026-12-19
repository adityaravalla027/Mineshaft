#!/usr/bin/env bash
set -euo pipefail

# Vercel publishes only a verified artifact produced by GitHub Actions.
# Resolve the latest engine workflow SHA, then wait for that exact release.
api_url="https://api.github.com/repos/adityaravalla027/Mineshaft/actions/workflows/luanti-wasm-spike.yml/runs?branch=engine%2Fluanti-wasm-spike&per_page=20"
run_json="$(curl --fail --location --silent --show-error "$api_url")"
build_sha="$(node -p 'JSON.parse(require("fs").readFileSync(0, "utf8")).workflow_runs.sort((a, b) => a.created_at.localeCompare(b.created_at)).at(-1)?.head_sha || ""' <<< "$run_json")"
if [ -z "$build_sha" ]; then
  echo "No Luanti WASM build run is available for the engine branch."
  exit 1
fi

short_sha="${build_sha:0:12}"
release_tag="engine-spike-$short_sha"
asset_url="https://github.com/adityaravalla027/Mineshaft/releases/download/$release_tag/mineshaft-web-engine.tar.gz"

tmp_dir="$(mktemp -d)"
trap 'rm -rf "$tmp_dir"' EXIT
archive="$tmp_dir/mineshaft-web-engine.tar.gz"

# The publisher waits for the exact workflow run and uploads this immutable tag.
downloaded=false
for attempt in $(seq 1 180); do
  if curl --fail --location --silent --show-error "$asset_url" --output "$archive"; then
    downloaded=true
    break
  fi
  sleep 10
done

if [ "$downloaded" != true ] || [ ! -s "$archive" ]; then
  echo "Verified engine artifact $release_tag was not published."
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

echo "Mineshaft browser bundle $release_tag extracted successfully."
du -sh www
