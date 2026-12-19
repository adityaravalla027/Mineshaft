# Blockcraft reference integration plan

This document maps the supplied Blockcraft prototype to the existing Mineshaft engine. It is an implementation boundary, not a claim that every feature is already shipped.

## Preserve the existing runtime

Mineshaft's current composition is in `src/main.js`. Its world-port abstraction and simulation modules are already the stable integration surface. Do not paste the Blockcraft script into `index.html`, create a second Three.js renderer, or introduce one mesh per voxel.

Existing systems and their owners:

| Capability | Existing owner | Current state |
|---|---|---|
| Seeded biomes, caves, streamed chunks, greedy meshing | `src/world/*`, `src/engine/*` | Implemented |
| First-person movement, collision, touch input | `src/player/player.js` | Implemented |
| Block targeting, mining, placement | `src/main.js`, `src/systems/mining.js` | Implemented |
| Inventory, recipes, tool durability, furnace gating | `src/ui/hud.js`, `src/systems/crafting.js`, `src/systems/item-durability.js` | Implemented |
| Hunger, health, fall damage, respawn | `src/systems/survival.js` | Implemented |
| Villagers, livestock, night creatures | `src/entities/life.js` | Basic simulation implemented |
| Day/night and local persistence | `src/main.js`, `src/persistence/*` | Implemented |
| Complete pixel-art texture pack | `public/textures/mineshaft-atlas.svg`, `public/textures/items.svg`, `public/textures/texture-pack.json`, `src/world/texture-atlas.js`, `src/ui/hud.js` | 78 block faces for 26 IDs and 41 HUD item icons; block ID, tile UV and inventory key contracts preserved |

## What the prototype contributes

The reference suggests useful design directions: richer enemy roles, combat feedback, crafting progression, a live world clock, and networked co-op. Its current implementation is not production multiplayer: the client sends edits directly, trusts remote payloads, and constructs an insecure `ws://` URL even when served over HTTPS. Its flat per-block mesh strategy also bypasses Mineshaft's chunk mesh scheduler.

## Implementation sequence

1. **Creature AI:** define explicit states (roam, investigate, stalk, attack, retreat, return-to-home), perception radius, line-of-sight checks, cooldowns and deterministic per-world random streams. Keep authoritative decisions on fixed simulation ticks; interpolate only visuals.
2. **Combat:** add weapon reach, attack cooldown, hit validation, enemy health/telegraphs, knockback and loot tables. Keep damage and drops in systems, not HUD event handlers.
3. **Adventure progression:** add quest definitions, dialogue conditions, world landmarks, dungeon entrances, keys, boss encounters and reward flags. Serialize only versioned player/world progression data.
4. **World content:** author structures and biome-specific points of interest through chunk/structure APIs. Never mutate chunk mesh buffers directly from UI code.
5. **Multiplayer:** deploy a dedicated persistent WebSocket service; use `wss:` on HTTPS. Authenticate sessions, validate origin and message schema, rate-limit inputs, and make the server authoritative for block edits, inventory, combat, player movement and save ownership. Send snapshots/deltas with sequence numbers and bounded payloads. Do not use Vercel serverless functions as a long-lived socket game server.
6. **Texture integration:** the 0.6.24 presentation adapter now loads the SVG atlas while preserving block IDs, face ordering and the `tileUV(blockId, face)` contract. Future art updates must preserve atlas dimensions, UV padding, mip/filter policy and texture color-space handling.

## Verification gates

- Unit tests for state transitions, combat cooldowns, loot determinism and save migration.
- Runtime smoke tests for chunk boundaries, world edits, player collision and lifecycle saves.
- Browser QA on touch and desktop, including offline launch and low-memory devices.
- Multiplayer adversarial tests: invalid coordinates, impossible movement, spoofed inventory, duplicate events, oversized frames, reconnect/replay and stale sequence numbers.
- Build, test and SHA-256 verification must pass before a release is promoted.

## Research basis

- Three.js `InstancedMesh` reduces draw calls for repeated geometry; Mineshaft's chunk/greedy-mesh architecture is a stronger fit for dense voxel terrain than one standalone mesh per block. See the [Three.js InstancedMesh documentation](https://threejs.org/docs/pages/InstancedMesh.html).
- Three.js `Raycaster` returns nearest intersections and face information for picking; Mineshaft already uses a voxel-target abstraction for authoritative block selection. See [Three.js Raycaster](https://threejs.org/docs/pages/Raycaster).
- Browser WebSocket has no built-in backpressure. Bound inbound message sizes and rates, and avoid unbounded per-frame sends. See [MDN WebSocket API](https://developer.mozilla.org/en-US/docs/Web/API/WebSocket).
- Secure browser connections should use `wss:`; WebSocket server guidance also highlights handshake and security validation. See [MDN Writing WebSocket servers](https://developer.mozilla.org/en-US/docs/Web/API/WebSockets_API/Writing_WebSocket_servers).

This plan deliberately separates current implemented features from future work. It does not label local saves as cloud sync or basic night-creature pursuit as advanced tactical AI.
