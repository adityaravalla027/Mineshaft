#!/usr/bin/env bash
set -euo pipefail

# Vercel publishes only a verified artifact produced by GitHub Actions.
# Vercel does not run the C++/Emscripten build; the browser bundle is compiled
# in GitHub Actions and downloaded here by its immutable release tag.
api_url="https://api.github.com/repos/adityaravalla027/Mineshaft/actions/workflows/luanti-wasm-spike.yml/runs?branch=engine%2Fluanti-wasm-spike&per_page=20"
build_sha="$(curl --fail --location --silent --show-error "$api_url" | node -e 'let d="";process.stdin.on("data",x=>d+=x);process.stdin.on("end",()=>{const runs=JSON.parse(d).workflow_runs||[];runs.sort((a,b)=>(a.created_at||"").localeCompare(b.created_at||""));process.stdout.write(runs.length?runs[runs.length-1].head_sha||"":"");});')"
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

# Mobile browsers otherwise use a 980px layout viewport, which makes the
# game canvas and touch controls render at desktop scale on narrow phones.
node <<'NODE'
const fs = require('fs');
const file = 'www/index.html';
let html = fs.readFileSync(file, 'utf8');
const viewport = '<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">';
if (!html.includes('name="viewport"')) {
  const needle = '<meta charset="utf-8">';
  if (!html.includes(needle)) throw new Error('Could not find charset meta tag; refusing an unsafe HTML patch.');
  html = html.replace(needle, needle + '\\n    ' + viewport);
}
fs.writeFileSync(file, html);
NODEfrom pathlib import Path
page = Path("www/index.html")
html = page.read_text()
viewport = '<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">'
if 'name="viewport"' not in html:
    needle = '<meta charset="utf-8">'
    if needle not in html:
        raise SystemExit("Could not find charset meta tag; refusing an unsafe HTML patch.")
    html = html.replace(needle, needle + "\n    " + viewport, 1)
page.write_text(html)
PY

# Ship upstream notices with the browser bundle. The Mineclonia game pack also
# retains its own LEGAL.md, LICENSE.txt and per-mod notices internally.
mkdir -p www/licenses
curl --fail --location --silent --show-error \
  "https://raw.githubusercontent.com/paradust7/luanti/27e23e447ba6e0d0c67bd9e63aac19c703d1f3c0/LICENSE.txt" \
  --output www/licenses/LUANTI-LICENSE.txt
curl --fail --location --silent --show-error \
  "https://raw.githubusercontent.com/paradust7/luanti-wasm/9d33f63176aa4d46c069274610b148a13b03c00f/LICENSE" \
  --output www/licenses/LUANTI-WASM-LICENSE.txt
curl --fail --location --silent --show-error \
  "https://raw.githubusercontent.com/mineclonia-mirror/mineclonia/0104c4cc730b114280a990bf6c5fc94c3ca6c9e5/LICENSE.txt" \
  --output www/licenses/MINECLONIA-GPL-3.0.txt
curl --fail --location --silent --show-error \
  "https://raw.githubusercontent.com/mineclonia-mirror/mineclonia/0104c4cc730b114280a990bf6c5fc94c3ca6c9e5/LEGAL.md" \
  --output www/licenses/MINECLONIA-LEGAL.md

cat > www/THIRD_PARTY_NOTICES.md <<'EOF'
# Mineshaft — third-party notices

Mineshaft is an independent, unofficial voxel game. It is not Minecraft and is not
developed, approved, or endorsed by Mojang or Microsoft. No Mojang/Microsoft
proprietary game source, binaries, textures, sounds, or logos are included.

## Luanti engine
The browser runtime includes Luanti, licensed under GNU LGPL version 2.1 or later.
Its full license and third-party component notices are in
[licenses/LUANTI-LICENSE.txt](licenses/LUANTI-LICENSE.txt).
Source revision:
https://github.com/paradust7/luanti/tree/27e23e447ba6e0d0c67bd9e63aac19c703d1f3c0

## Luanti WebAssembly wrapper
The browser port wrapper is MIT-licensed. Its license is in
[licenses/LUANTI-WASM-LICENSE.txt](licenses/LUANTI-WASM-LICENSE.txt).
Source revision:
https://github.com/paradust7/luanti-wasm/tree/9d33f63176aa4d46c069274610b148a13b03c00f

## Mineclonia game
The bundled Mineclonia game source is licensed under GNU GPL version 3 or later,
except where individual mods declare another license. The license and legal
information are in [licenses/MINECLONIA-GPL-3.0.txt](licenses/MINECLONIA-GPL-3.0.txt)
and [licenses/MINECLONIA-LEGAL.md](licenses/MINECLONIA-LEGAL.md). The game pack
also retains its LEGAL.md, LICENSE.txt, and individual mod notices.
Corresponding source at the exact bundled revision:
https://github.com/mineclonia-mirror/mineclonia/tree/0104c4cc730b114280a990bf6c5fc94c3ca6c9e5

## Additional bundled components
The browser bundle contains xterm.js and addon-fit.js; their upstream license
files are included in the xterm/ directory.

## Media and attribution
Mineclonia declares most game media under CC BY-SA 3.0 or CC BY-SA 4.0, with
specific mod/media exceptions and attribution recorded in its LEGAL.md and
individual mod directories. Luanti base media has the licensing and attribution
details in LUANTI-LICENSE.txt. Preserve these notices when redistributing.

## Warranty
The upstream components are provided under their respective licenses and
warranties. See the linked license files for their full terms.
EOF

test -s www/index.html
release_dir="$(find www -mindepth 1 -maxdepth 1 -type d | head -1)"
test -n "$release_dir"
test -s "$release_dir/luanti.js"
test -s "$release_dir/luanti.wasm"
test -s "$release_dir/packs/mineclonia.pack"
test -s www/licenses/LUANTI-LICENSE.txt
test -s www/licenses/LUANTI-WASM-LICENSE.txt
test -s www/licenses/MINECLONIA-GPL-3.0.txt
grep -q 'name="viewport"' www/index.html

echo "Mineshaft browser bundle $release_tag extracted, mobile viewport applied, and notices installed."
du -sh www
