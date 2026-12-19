# Mineshaft engine evaluation — browser voxel platform

Status: **evaluation branch only**. This document does not change the production engine or deployment.

## Decision

Do not attempt to reproduce Mojang's proprietary Minecraft source or redistribute Minecraft code, textures, models, sounds, or other protected assets. Minecraft's EULA restricts redistribution and commercial use of its software and content without permission: https://www.minecraft.net/en-us/eula

Evaluate a browser build based on:

- **Luanti** as the voxel runtime and engine (LGPL-2.1): https://github.com/luanti-org/luanti
- **Mineclonia** as a Minecraft-like survival game codebase (GPL-3.0): https://github.com/mineclonia-mirror/mineclonia
- **Luanti WebAssembly port** as the browser delivery path: https://github.com/paradust7/luanti-wasm

Mineclonia's own project description states that it aims to clone gameplay while using different graphics and sounds. Its current README describes a beta game with survival, creative mode, crafting, armor, mobs, ores, water/lava, weather and biome coverage. It is not feature-complete and its user interface is only roughly imitated. Treat it as a much broader starting point, not as finished Minecraft.

## Why evaluate this path

The current Mineshaft 0.6.23 engine is a small, hand-built Three.js/WebGL prototype. Its release audit records that actual Three.js integration and real browser/GPU validation were not completed. It also lists major gameplay gaps: armor, repair/anvil systems, enchantments, more ores, multiplayer authority and a complete progression loop.

The target requirement is far beyond a renderer/CSS polish pass. An existing voxel engine and an established Minecraft-like game codebase may provide substantially more gameplay breadth than extending the current prototype one feature at a time.

## Browser delivery risks

The Luanti WebAssembly repository describes its port as experimental. Its README says it has only been tested on Ubuntu 20.04 and requires server headers for cross-origin isolation. The current build script enables pthreads, an offscreen canvas, WebGL2 and a large initial WebAssembly memory allocation. Do not assume it will run smoothly on Android until it is built and tested on actual devices.

The browser port documents persistent OPFS/volume storage and a WebSocket/WebTransport proxy for browser network play. Multiplayer hosting therefore needs a separately operated, security-reviewed proxy/service; Vercel static hosting alone is not the multiplayer server.

References:
- Luanti WebAssembly README: https://github.com/paradust7/luanti-wasm
- Luanti WebAssembly isolation headers: https://github.com/paradust7/luanti-wasm/blob/main/static/htaccess_release
- Mineclonia gameplay and completion notes: https://github.com/mineclonia-mirror/mineclonia

## Licensing and assets gate

Before bundling Mineclonia content:
1. Preserve GPL-3.0 source notices, attribution, and corresponding-source obligations for distributed derivatives.
2. Audit each media file and each mod's own README/license. Do not assume the whole repository shares one media license.
3. Prefer replacing any asset whose origin or license is ambiguous with original Mineshaft assets.
4. Do not use Mojang/Microsoft game binaries, source, logos, sounds, or textures without authorization.
5. Keep Mineshaft clearly identified as an independent, unofficial project.

Mineclonia's LEGAL.md declares GPL-3.0 for source and CC BY-SA / other per-file licenses for media. It also notes that many textures are based on Minecraft resource-pack derivatives. That provenance must be reviewed asset-by-asset rather than blindly copied: https://github.com/mineclonia-mirror/mineclonia/blob/main/LEGAL.md

## Required proof-of-concept gates

Do not replace the live Mineshaft site until all gates pass:

1. **Reproducible build** — pin Luanti WASM commit, Emscripten SDK, Mineclonia revision, pack revisions and every downloaded dependency checksum.
2. **Web runtime** — build and load the actual WASM client on Vercel with COOP/COEP and required MIME/cache headers.
3. **Android performance** — test boot memory, frame time, touch input, orientation changes, WebGL context loss and sustained play on a physical Android device.
4. **World persistence** — create/edit/reload worlds using OPFS; verify save durability after refresh, tab close and offline/online transitions.
5. **Gameplay** — verify terrain, biomes, caves, ores, trees, liquids, mining, crafting, survival, inventory, armor, mobs, dimensions and progression against a feature checklist.
6. **Networking** — validate the browser WebSocket/WebTransport proxy and a self-controlled deployment; do not rely on a third-party test proxy for production.
7. **Legal/attribution** — ship all required source notices and asset attributions with a clear unofficial-project disclaimer.
8. **Release** — only after preview QA, promote the new runtime to production. Keep the current Three.js release available as rollback until the new runtime is stable.

## Production safety

- Current `main` branch and its Vercel production alias remain the fallback.
- This branch is an isolated evaluation; it is not ready to deploy.
- Do not delete the existing Three.js source, its tests, the v0.6.23 archive, or the current production deployment.
- Do not claim Minecraft parity or mark the project complete based solely on a successful WASM build.
