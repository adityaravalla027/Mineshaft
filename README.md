# Mineshaft — Living Worlds

Version 0.6.26 — adds Capacitor 9 Android packaging, an automated debug-APK workflow and a corrected offline install shell. It retains the original pixel-art texture pack for every registered block face and every current inventory item, with offline caching and a catalog; existing gameplay and world-port contracts remain compatible. Mineshaft is evolving from a voxel sandbox into a full survival-adventure game set in an Indian monsoon frontier.

## 0.6.25 — complete pixel texture pack

- Added 78 hand-authored 16×16 block-face tiles covering all 26 registered block IDs: top, side and bottom. Textures include grass cap and soil, layered dirt, stone and ore seams, cobble joints, log rings and bark, leaves, water highlights, workbench/furnace details, snow, sandstone, monsoon mud, furrowed farmland, crop stages, hay and torch details.
- Added 41 original item sprites covering blocks, materials, food, seeds, ingots and wooden/stone/iron tools.
- Wired the sprite sheet into hotbar and inventory icons through the HUD presentation layer; gameplay item IDs and inventory data remain unchanged.
- Added `public/textures/texture-pack.json` with exact block-face UV and item-icon coordinates.
- Updated offline precache for the block atlas, item atlas and catalog. Added asset-coverage tests and refreshed the SHA-256 release manifest.

## 0.6.24 — original pixel texture atlas

- Added a dedicated 8-column, 10-row original SVG pixel-art atlas covering the current 26 block IDs and their top/side/bottom faces.
- Updated the presentation-only `createBlockAtlas()` adapter to load the SVG while preserving its `texture` and `tileUV(blockId, face)` contract; world chunk meshing and gameplay systems remain unchanged.
- Added nearest-neighbour filtering, sRGB texture color handling and offline cache coverage for the atlas asset.
- Updated app identity and install metadata to Mineshaft.

## 0.6.23 — installable offline shell and responsive polish

- Added a web app manifest and 192/512 px MAATI launcher icons for supported install surfaces.
- Added a same-origin service worker that precaches the production HTML and built JS/CSS assets, refreshes navigations when online, and falls back to the cached shell offline.
- Added safe-area-aware touch controls, separate compact landscape sizing, visible keyboard focus, reduced-motion support and small-screen inventory sizing.
- Removed the third-party Google Fonts stylesheet dependency; system font fallbacks keep the interface self-contained and avoid an external font request.
- Kept the gameplay and engine modules unchanged. World saves still live in browser-local IndexedDB/localStorage; offline caching is not cloud sync.

## 0.6.22 — persistent crop growth

- Partial wheat growth time is now saved alongside the visible crop-stage edits and restored after loading.
- Progress restoration validates coordinate keys and elapsed time, rejects malformed data, and caps the restored list at 10,000 entries.
- Stale progress is discarded when a crop is removed or its farmland is removed. Older save versions remain compatible.

## 0.6.18 persistence connection safety

IndexedDB connections are now closed through a `finally` path after both successful and failed transactions. Storage transaction aborts are surfaced, existing object stores are not recreated during upgrades, and malformed fallback records are ignored. The localStorage fallback writes the same `id`/`savedAt` envelope as IndexedDB.

## 0.6.17 persistence consistency

- All save requests pass through one serialized writer. If several autosave/lifecycle requests arrive while a write is active, only the newest pending snapshot is retained.
- Snapshots are cloned at request time so later mutation cannot change data already queued for persistence.
- `pagehide` and hidden-tab lifecycle events request a final snapshot; browser lifecycle events are best-effort and are not a substitute for periodic autosave.
- Save queue unit tests cover ordering, coalescing, immutable snapshots, failures and writer exceptions.

## Run locally

```bash
npm install
npm run dev
```

## Production build

```bash
npm run test
npm run build
npm run preview
```

## Texture pack

- Block atlas: `public/textures/mineshaft-atlas.svg` (128×160; 8×10 tiles at 16×16).
- Item atlas: `public/textures/items.svg` (128×96; 8 columns of 16×16 icons).
- Catalog and coordinate map: `public/textures/texture-pack.json`.
- Release integrity: `integrity/sha256-v0.6.25.json`.

## Current systems

- Deterministic seeded terrain with monsoon grassland, dry grassland, dense forest and highland biomes.
- Chunked typed-array voxel storage, greedy face meshing in resumable axis-plane jobs, separate translucent water geometry, chunk streaming and boundary rebuilds.
- Procedural hills, caves, coal and iron ore, tree canopies crossing chunk boundaries, a generated starter settlement, huts, well and crop plots.
- First-person controls, mouse look, pointer lock, collision, jumping, sprinting, mining, block placement and mobile touch controls.
- Hotbar, inventory, crafting recipes, selected-hotbar mining profiles, persistent wooden/stone/iron tool and sword durability, furnace-gated smelting, hunger, health, fall damage and respawn.
- Villagers with contextual dialogue, wandering livestock and night creatures.
- Five-stage wheat farming with hoe tilling, seed planting, water-dependent growth, harvest yields and partial growth progress saved across reloads.
- Day/night cycle and local IndexedDB persistence with localStorage fallback.

## Architecture

- `src/engine/`: authoritative coordinate, fixed-step, collision-shape, selection-shape, seeded-RNG, voxel DDA, voxel-ID and versioned renderer-neutral world contracts.

- `src/core/config.js`: world configuration and block registry.
- `src/world/generator.js`, `noise.js`: seeded terrain and biome generation.
- `src/world/chunk.js`: chunk storage, decoration, resumable greedy-mesh plane jobs and atomic geometry replacement.
- `src/world/world.js`: chunk lifecycle, edits, deterministic terrain/collision caches, fair generation scheduling and time-budgeted mesh scheduling.
- `src/world/structures.js`: procedural starter settlement.
- `src/player/player.js`: first-person input, collision and target-ray construction. The engine resolves it against authoritative voxel data.
- `src/entities/life.js`: villagers, animals and night creatures.
- `src/systems/crafting.js`: recipes and crafting rules.
- `src/systems/mining.js`: selected-hotbar mining profiles, tool tiers, break duration and selected weapon damage.
- `src/systems/item-durability.js`: wooden/stone/iron durable item rules, validation and wear/break state.
- `src/systems/survival.js`: hunger, health, fall damage, eating and respawn.
- `src/systems/farming.js`: wheat growth stages, hydration checks and validated progress save/restore.
- `src/persistence/save.js`: IndexedDB persistence with localStorage fallback.
- `src/persistence/save-queue.js`: serialized, latest-snapshot save queue to prevent stale asynchronous writes from overwriting newer world state.
- `src/ui/hud.js`: hotbar, inventory and crafting UI.
- `src/main.js`: application composition and game loop.

## Controls

Desktop: WASD move, mouse look, Space jump, Shift sprint, left click mine/attack, right click place, E inventory, Q talk, R attack nearby animals, F eat.

Touch: left movement pad, drag right side to look, and on-screen jump/mine/place/talk/eat controls.

## Reference-game integration status

The Blockcraft reference is a feature specification, not a second game runtime. Existing Mineshaft modules already implement terrain, mining, placement, crafting, survival, day/night, local persistence, villagers, livestock and basic night-creature pursuit. Do not duplicate these systems with a standalone per-block-mesh scene. The next major work is deeper creature state machines and combat, authored exploration/progression, dungeons and server-authoritative multiplayer. Multiplayer is not currently implemented. A browser client must use secure same-origin `wss:` on HTTPS, and a server must validate movement, block edits, inventory and combat; never trust client-authored world state.

## Known limitations

This is a playable alpha, not a finished commercial release. Multiplayer, advanced NPC schedules/economy, additional crop species, animal breeding, robust combat/animation, audio, accessibility review, performance profiling across devices, security review and browser end-to-end QA remain outstanding. The current world is procedurally regenerated from its seed; player block edits and progression are saved locally to the device.

## Controls and interaction baseline (0.3.0)
- Desktop: WASD, mouse look, hold left mouse to mine, right mouse to place, Space to jump, Shift to sprint.
- Mobile: left movement pad, drag the right side to look, hold MINE, and use the touch action buttons.
- Survival interaction currently uses a Java-style 4.5-block reach and tuned walking/sprinting speeds. Mining progress is continuous and resets when the button is released or the target block changes.
- Mobile and desktop share the same world simulation and local save format.

This paragraph records the original 0.3.0 interaction baseline and is historical. In 0.6.19, mining is simulation-tick quantized, voxel picking uses authoritative grid traversal, collision uses registered block shapes, and grounded movement has a tested 0.6-block step-up approximation. The current implementation is still an alpha and does not claim full Minecraft Java Edition parity; armor, enchantments/status effects, repair systems, fluid and ladder physics, exact collision edge-case parity, crack-stage rendering, armor, enchantments/status effects, repair systems, fluid and ladder physics, crack-stage rendering, complete combat, lighting propagation and browser/device conformance remain incomplete.

## 0.4.0 visual/performance pass

The renderer now uses an original procedural pixel-art atlas (16×16 tiles), nearest-neighbour sampling, face-specific block tiles, reduced shadow/render costs and queued chunk rebuilds. Villagers use a clearer voxel humanoid silhouette. This is a performance-oriented alpha pass; performance still needs profiling on representative Android and laptop hardware.


## 0.5.0 player-physics refactor

- Player position is defined in world block coordinates: X/Z are the horizontal centre and Y is the feet plane. Camera eye position is derived from the physical position (1.62 blocks above the feet).
- Player velocity is stored in blocks per simulation tick, not render-frame-dependent units. The player simulation advances at a fixed 20 Hz while rendering may run at any frame rate.
- Horizontal movement uses a discrete acceleration/friction model. With acceleration `0.098 blocks/tick` and ground friction `0.546`, terminal speed is `0.098 / (1 - 0.546) × 20 = 4.317 blocks/second`; sprint input uses a 1.3 multiplier.
- Vertical motion uses a `0.42 blocks/tick` jump impulse, `0.08 blocks/tick²` gravity and `0.98` vertical drag as a Java-style reference approximation.
- Player collision uses a 0.6 × 1.8 block AABB and bounded axis substeps to reduce tunnelling. Leaves are solid for collision.
- This is a measured approximation of selected Java Edition movement constants, not exact source-level parity. Step-up handling, block-specific slipperiness, swimming, ladders, status effects, knockback, exact floating-point operation ordering and complete collision-shape support remain outstanding.
- Automated unit tests cover the movement equations and invariants. A production build and in-browser gameplay test still require dependency installation and browser QA.


## 0.6.0 — engine migration research and boundary

This milestone does **not** replace the active renderer. It preserves the 0.5.0 Three.js implementation as a rollback baseline while adding a versioned `WorldPort` contract, canonical coordinate helpers, adapter tests, a source architecture map, and a research-backed candidate evaluation.

- Recommended vertical-slice candidate: `@divinevoxel/vlox` + `@divinevoxel/vlox-babylon`, pending source/package/license inspection and desktop + Android browser tests.
- Voxolith is not the default because it is WebGPU-only and its published setup instructions describe a Bun workspace checkout rather than a normal npm package install.
- Luanti remains a mature native alternative, not a browser-first drop-in engine.
- No third-party engine source or assets were copied into this update.

Read `ENGINE_RESEARCH.md`, `DVE_SOURCE_REVIEW_0.6.1.md`, `docs/VLOX_COMPATIBILITY_REVIEW_0.6.7.md`, `ENGINE_MIGRATION_PLAN.md`, `THIRD_PARTY_NOTICES.md`, `docs/ARCHITECTURE_MAP.md`, and the versioned guides under `docs/ENGINE_CODE_STUDY_GUIDE_*.md` before changing runtime ownership. The new `src/engine/world-port.js` currently adapts only the existing `VoxelWorld`; it is not a DVE integration.

Run regression checks with `npm test`. A production build still requires the declared Vite/Three.js dependencies to be installed with the project lockfile strategy.


## 0.6.1 — gameplay routed through the engine boundary

- Expanded `maati.world-port/2` into the gameplay-facing world contract: block reads/writes, breaking, surface-height queries, chunk streaming, normalized block picking, edit persistence and lifecycle disposal. Its synchronous access semantics are explicit and validated.
- Routed the application composition root, player collision/targeting, settlement generation and entity ground queries through the world port. The active Three.js `VoxelWorld` remains the only chunk/edit owner.
- Moved renderer-specific ray picking into `VoxelWorld.pickBlock()`. It returns a normalized `BlockHit` record; gameplay no longer inspects Three.js chunk meshes.
- Added strict coordinate, block-ID and `BlockHit` validation at the boundary.
- Added a versioned, bijective mapping layer between permanent MAATI block IDs and opaque engine-specific voxel IDs. This prepares save-safe Vlox integration without assuming the upstream engine's ID type.
- Kept the Vlox adapter intentionally unimplemented until the actual upstream package exports and initialization source can be inspected and pinned.
- Verification: 31 Node tests pass and all project JavaScript files pass `node --check`. Production build/browser QA remain blocked because dependencies are not installed in this environment.


## 0.6.1 project integrity and dependencies

- Direct runtime/build dependencies are pinned to the versions already declared by this project (`three@0.180.0`, `vite@7.1.12`).
- A lockfile has not been generated because the npm registry is unreachable in the current workspace. Do not treat this source snapshot as a clean-install/production-build verification.
- Run `npm test` for the dependency-free contract, physics, world-generation and project-integrity suite.
- `tests/project-integrity.test.js` checks relative source imports, HTML/JS DOM IDs, the single Vite entry point and the rule that gameplay does not read concrete renderer chunk/generator internals.

- Vlox worker-memory caveat: its `useSharedMemory: false` mode makes world data accessible only in the World thread. The Vlox adapter must prove how it satisfies the synchronous `WorldPort` access contract, or deliberately introduce a new asynchronous contract; do not pretend worker calls are synchronous.


## 0.6.2 — budgeted chunk generation

- Changed chunk construction to lightweight allocation. Terrain and decoration now advance in deterministic column slices instead of generating an entire chunk synchronously in the constructor.
- Added a round-robin, soft time-budget scheduler. The current configuration targets 2 ms per streaming call and advances four columns per task slice; at least one slice is always allowed so work cannot starve.
- Made pending-chunk reads deterministic: generated chunk buffers are used only after generation completes; before then, reads use the seed generator and overlay the authoritative queued edit map.
- Player/settlement edits targeting a not-yet-generated chunk are recorded immediately and applied after terrain and decoration, so generation cannot overwrite them.
- Kept mesh rebuilding separate from generation. At that milestone, generation ran each active frame while mesh rebuilds were throttled to one per approximately 120 ms. This was later replaced by the incremental mesh scheduler in 0.6.13.
- Added neighbor remesh invalidation when a chunk completes, covering tree foliage that crosses chunk boundaries.
- Added scheduler tests and source-integrity checks. This is a soft CPU budget, not proof of target FPS. One meshing operation remains synchronous; production build and Android/laptop performance profiling remain outstanding.
- Vlox is still not integrated. The upstream worker access model must be proven against MAATI's read/write consistency requirements before an adapter is implemented.
- Verification: 39 dependency-free Node tests and JavaScript syntax checks are the current source-level gates; production build and browser QA require a dependency-complete environment.


## 0.6.3 runtime-integrity audit
- Corrected the authoritative block-registry import used by world mutation and save restoration.
- Added regression coverage for block registry binding, safer pointer-lock target handling and typed inventory rows.
- 40 dependency-free Node tests pass. Production build and browser QA remain unverified until the exact dependencies can be installed.


## 0.6.4 fixed-tick render interpolation
- The player simulation remains authoritative at 20 Hz. Rendering linearly interpolates the camera between the previous and current physics state; it does not alter collision or saved position.
- Interpolation resets after spawn and saved-position restoration.
- 41 dependency-free tests pass, including interpolation math.


## 0.6.5 — simulation timing contract

- `src/engine/fixed-step-clock.js` is the composition-root simulation clock. The authoritative simulation rate is 20 ticks/second.
- `src/player/player.js` exposes `advanceFixedTick()` for authoritative movement and `render(alpha)` for presentation-only interpolation. Its `update(dt)` wrapper remains for isolated use/tests, but the main game loop does not call it.
- Mining progress, life simulation, survival clocks and day/night advance inside `simulateGameTick(stepSeconds)`. Chunk generation/mesh work remains render-frame budgeted because it is background world-streaming work rather than a gameplay clock.
- Frame deltas are capped at 0.25 seconds with a maximum of five ticks in one render frame. Excess elapsed time is dropped and counted; this intentionally avoids a spiral of death after tab suspension or severe stalls.
- Fixed-step equivalence is covered at 30, 60 and 144 FPS. This establishes deterministic tick scheduling, not complete Java Edition physics parity.


## Unified simulation timing (0.6.5)

The game composition root uses `src/engine/fixed-step-clock.js` as a single 20 Hz authoritative clock. Player physics, mining, NPC AI and attacks, hunger/health/fall-distance, and day/night progress inside fixed ticks. Player camera and NPC model transforms are interpolated for rendering only. See `docs/SIMULATION_CLOCK_0.6.5.md` for the full state/time contract and known determinism limits.


## Deterministic entity decisions (0.6.6)

NPC initial phases and night-creature spawn coordinates use `src/engine/seeded-rng.js`, with a simulation RNG stream derived from the world seed. This keeps entity random decisions reproducible for a given initialization and event sequence without coupling them to the terrain generator's random/noise functions. Actor lifecycle and RNG state are not yet serialized, so save/reload does not currently reproduce an uninterrupted session exactly.


## Explicit collision geometry (0.6.7)

Player collision now queries `src/engine/collision-shapes.js` rather than assuming every `solid` block is a full cube. Collision boxes are block-local AABBs translated into world coordinates for player-AABB intersection. Farmland is 15/16 block high; water, air, wheat crops and torches have no player collision volume. Other solid blocks currently default to full cubes. This is the extension point for slabs, stairs, fences, doors and other non-cube geometry; those shapes are not implemented yet.


## 0.6.8 — cached collision-column queries

- Added `getCollisionSurface(x, z)` at the historical `/3` milestone; the current contract is `/5`, which additionally requires synchronous-authoritative block picking. It returns the highest collision-shape top under the exact sample point in the requested voxel column, or `null` when there is no support.
- Added a 512-entry LRU cache of vertical block-ID columns. It stores the full column rather than a single height, preserving correct X/Z tests for partial block shapes.
- Cache entries are invalidated when a block in the column is edited, the edit journal is restored, a chunk finishes terrain/decor generation, or the world is disposed.
- Pending-chunk column reads precompute terrain height and biome once per column and then apply the authoritative edit journal.
- `LifeSimulation.ground()` now uses the world-port query instead of scanning all 64 vertical cells on every NPC simulation tick.
- Added tests for collision-surface shape selection, deep-edit fallback, cache reuse, LRU eviction, invalidation and the v3 world-port contract.
- The cache reduces repeated procedural reads; device frame-time improvement has not yet been benchmarked. Production build and browser QA remain blocked until dependencies can be installed.


## 0.6.9 — world-column caching and survival reset correctness

- Added a 2,048-entry LRU terrain-column cache. Procedural height and biome are computed once per X/Z column and the 64 block IDs are reused by repeated `getBlock()` calls. Player edits remain an overlay and do not mutate the deterministic base column.
- NPC collision support uses the separate 512-entry full-column collision cache from WorldPort v3. The cache stores all block IDs and evaluates the collision-shape registry against the actor's exact local X/Z point.
- Runtime smoke testing against the real `VoxelWorld` module with a temporary Three.js test double verified cache reuse, block placement, break invalidation and restoration of the original collision surface. The test double was removed and is not shipped.
- Corrected survival fall tracking to accumulate every downward fixed-step displacement and apply `floor(fallDistance - 3)` after a fall greater than three blocks.
- Respawn now resets jump/ground state, the player interpolation snapshots, last-Y reference, fall distance and damage/recovery clocks to prevent phantom falls after death.
- Added survival regression tests and extended collision-column/WorldPort source-contract checks.
- Tests: 80 passing. Syntax checks pass. Production build and browser QA still require a clean install of the pinned dependencies.


## 0.6.10 — height-aware collision support and cached generation priority

- Extended `getCollisionSurface(x, z, maxY = Infinity)` with an inclusive Y ceiling. The highest point-covered collision box above the ceiling is skipped, including partial-block tops inside the same integer Y cell.
- Routed NPC grounding through the current simulated feet height plus a one-block rise allowance, preventing actors below roofs/bridges from snapping onto overhead surfaces.
- Added a runtime integration test that automatically exercises the actual `VoxelWorld` constructor/query/place/break/dispose path when Three.js is installed; it is intentionally skipped in dependency-free test environments.
- Cached generation-task priority order and rebuild it only when the pending task set changes or the player enters a different chunk. The time-budget scheduler remains round-robin and deterministic.
- Updated upstream Vlox research: the latest visible release checked on 18 December 2026 is Alpha 1.3.1; old Beta 0.0 / 0.0.x package numbers are historical. Current `main` submodule pointers are not assumed to be the release-tag SHAs.
- Declared the supported Node runtime range and npm package-manager version.
- Verification: 86 tests pass, one real-Three.js runtime test is skipped because dependencies are absent; all project JavaScript syntax checks pass. Production build and browser QA remain blocked by unavailable npm registry access.

See `docs/ENGINE_CODE_STUDY_GUIDE_0.6.10.md` and `DVE_SOURCE_REVIEW_0.6.10.md`.


## 0.6.11 — actor-grounding fallback correctness and Vlox source review

- NPC terrain fallback no longer snaps actors upward when the highest valid collision surface lies above their one-block step ceiling. If no real shape is found, the fallback may use a lower procedural terrain surface or hold the actor's current Y; it cannot invent an elevated support plane.
- Added the pure `resolveGroundFallback()` rule and numeric validation tests.
- Expanded the Vlox source-tree map and the exact source-reading path for core and Babylon modules. The module descriptions are inspection prompts, not guessed APIs.
- Documented shared-memory and versioned-snapshot integration alternatives. No Vlox source has been cloned or integrated; Three.js remains the fallback.
- Current source test result: 87 passed, 0 failed, 1 conditional runtime test skipped because `three` is not installed in this workspace. Production build and browser QA are not verified.

See `docs/ENGINE_CODE_STUDY_GUIDE_0.6.11.md`, `DVE_SOURCE_REVIEW_0.6.11.md` and `RUNTIME_AUDIT_0.6.11.md`.


## 0.6.13 — incremental mesh construction

- Greedy meshing is now resumable by axis plane. A standard 16×64×16 chunk has 99 non-preemptible plane slices; each frame advances a fair round-robin queue under a soft 2 ms mesh budget.
- The previous opaque/water meshes remain visible while replacement geometry is built. New geometries are attached before the old pair is removed and disposed, preventing partially built chunks from flashing or disappearing.
- A voxel edit invalidates the active mesh job by revision. The next slice restarts from the new authoritative block buffer; stale geometry cannot be published.
- Boundary neighbour invalidation now uses the same revision-aware dirty path. Unloaded jobs are removed from the active scheduler.
- `updateStreaming` now accepts a finite non-negative millisecond budget and the WorldPort contract is `/4`; zero means queue/synchronise work but process no mesh planes.
- Added reusable stub-based runtime smoke tests for real `Chunk`/`VoxelWorld` logic and mesh lifecycle; these test geometry-buffer assembly and swapping, not WebGL rendering.
- Verification: 94 Node tests pass, one actual-Three.js test is skipped because dependencies are absent; two runtime smoke scripts pass with a test-only Three.js stand-in. Production build and browser/device QA remain blocked.

See `docs/INCREMENTAL_MESHING_DESIGN_0.6.13.md` and `docs/VOXEL_DDA_DESIGN_0.6.14.md`.

## 0.6.12 — shape-aware player step-up

- Added the Java-style `0.6`-block step height, represented as the widened float32 value (`Math.fround(0.6)`).
- Horizontal collision can now query actual collision surfaces across the target player's foot area and attempt a step only while grounded.
- The raised AABB must fit at both its current and target horizontal positions, so low roofs block stepping. Full one-block obstacles remain too high for automatic stepping.
- The step selection math is pure and tested; this remains an independent approximation, not a verified copy of Mojang's collision code. Complex edge/multipart/multi-axis collision conformance still needs runtime tests.
- Source tests: 93 passed, 0 failed, 1 actual-Three.js runtime test skipped because dependencies are absent. Build and browser/device QA are not verified.

See `docs/ENGINE_CODE_STUDY_GUIDE_0.6.12.md` for the step calculation and execution order.


## 0.6.14 — authoritative voxel-grid picking

- Added `src/engine/voxel-raycast.js`, a renderer-independent Amanatides–Woo 3D DDA traversal over integer block cells. The direction is normalized internally; origin, reach and returned hit point/distance use world block units.
- `VoxelWorld.pickBlock()` now reads the authoritative `getBlock()` interface one crossed cell at a time. It no longer raycasts the chunk mesh list, so targeting works before a chunk has a mesh and immediately reflects edits while the previous visible mesh is retained during a rebuild.
- The current target policy selects solid blocks and plant blocks, excludes fluids, and uses a 4.5-block survival reach from the player controller. The `BlockHit` includes integer cell coordinates, stable MAATI block ID, entered face normal, hit point and distance.
- Exact grid-plane origins moving in a negative direction begin in the cell being entered. Exact edge/corner ties advance all tied axes together; X/Y/Z ordering chooses a deterministic single normal for the current BlockHit contract. This is a documented deterministic tie policy, not a claim that every corner case matches Mojang's internal implementation.
- Increased `maati.world-port` contract metadata to require authoritative-state picking semantics. Future Vlox adapters may use DDA or a native selection API, but must pass the same BlockHit conformance tests and must not depend on stale render meshes.
- Added DDA tests for positive/negative travel, exact boundaries, maximum reach, fluid pass-through, inside-block starts, diagonal ties and malformed numeric input.
- Verification: see `BUILD_STATUS.md` for this exact source snapshot. Actual WebGL rendering and device frame-time testing remain release gates.


## 0.6.15 — selected-tool mining and hotbar consistency

- Added `src/systems/mining.js` as the single source for tool categories, tiers, preferred block tools, harvest eligibility, break-time calculations and selected-weapon damage.
- Mining speed and harvest tier now come only from the selected hotbar item. A pickaxe hidden in the backpack no longer grants a mining bonus or ore drops.
- Wooden pickaxe can harvest stone and coal ore; stone-tier pickaxe is required for iron ore. Axes accelerate logs, planks and crafting tables; wrong tools do not silently inherit speed.
- Corrected hotbar assignment so crafted tools and weapons can occupy an available slot. Inventory entries can also be tapped/clicked after selecting a hotbar slot; an already-slotted item swaps positions without duplicate item keys. This makes digit keys and touch hotbar buttons useful for tools, not just placeable blocks.
- Attack damage now uses the selected hotbar weapon rather than any sword merely owned in the backpack.
- Added tests for tool tier, preferred tool speed, non-harvestable break time, selected weapon damage and tool hotbar assignment.
- At the historical 0.6.15 checkpoint, this Minecraft-style baseline did not yet include tool durability. Version 0.6.19 adds basic persisted durability; enchantments, haste/mining-fatigue effects, underwater/aerial mining penalties and exact Java block tags remain unimplemented.



## 0.6.16 — tick-quantized mining and complete basic tool families

- Replaced rounded `1 / breakTicks` work increments with exact per-simulation-tick damage: `speed / (hardness × 30)` when the selected tool meets the harvest tier, and `speed / (hardness × 100)` when it does not. Completion still occurs on the first 20 Hz simulation tick whose accumulated damage reaches 1.
- Derived `breakTicks` as `ceil(1 / damagePerTick)` and `breakSeconds` as `breakTicks / 20`. For example, stone (hardness 1.5) with a stone pickaxe (speed 4) requires 12 ticks (0.60 s); coal ore (hardness 3) with a wooden pickaxe (speed 2) requires 45 ticks (2.25 s).
- Added wooden/stone shovel and hoe profiles plus crafting recipes and inventory labels. Shovels accelerate grass/dirt/sand/clay/farmland/snow/mud; hoes accelerate leaves and hay; existing pickaxe and axe rules remain keyed by permanent block ID.
- Corrected the snow-block hardness baseline to 0.2. These common block hardness values are independently sourced reference data, not copied game code.
- Added regression coverage for per-tick damage, mid-break tool switching, zero-hardness plants, common block hardness and the new craftable tool recipes.
- See `docs/MINING_CODE_STUDY_0.6.16.md` and `RUNTIME_AUDIT_0.6.16.md`.

This describes the historical 0.6.16 checkpoint. Version 0.6.19 adds persisted basic tool durability; per-instance material data, enchantments/effects, airborne/water penalties, block-state tags, exact crack-stage rendering and full Java Edition conformance remain incomplete.


## 0.6.19 — persistent item durability
- Added durability for wooden and stone pickaxes, axes, shovels, hoes and swords.
- Mining wears the selected tool once per block broken; successful sword hits wear the selected sword.
- Broken tools are unequipped and remain at zero durability until replaced; crafting another copy is blocked while a working copy is already owned.
- Durability is shown in hotbar item tooltips, hotbar bars and the inventory, and is persisted through the existing save format.
- Older saves without durability fields restore tools at full durability.
- Automated regression tests cover wear, breakage, crafting restrictions, hotbar/backpack synchronization and save/restore.

This is an alpha durability model. Armor, enchantments, repair/anvil systems and exact Minecraft durability parity are not implemented.


## 0.6.20 — iron equipment progression
- Added iron pickaxe, axe, shovel, hoe and sword recipes using smelted iron ingots and sticks at a crafting table.
- Iron tools use tier 3 and speed 6 in the existing mining-profile system; iron pickaxes can harvest iron ore and all lower-tier pickaxe materials.
- Added 250 durability to each iron tool and sword. Existing persistence, hotbar bars, breakage and duplicate-crafting restrictions apply automatically.
- Added an iron sword damage profile and regression tests for iron tool speeds, ore harvesting, crafting and durability.

This remains an alpha progression tier. Armor, repair/anvil systems, enchantments, additional ores and exact Java Edition parity are not implemented.

## Farming progression (0.6.21)
- Obtain wheat seeds from the world ecosystem, equip them, and use the place action on farmland.
- Equip a hoe and use the place action while targeting grass or dirt to till it.
- Keep water within four horizontal blocks of farmland. Wheat grows through five visible block stages while the player is near the farm.
- Harvest early crops for seeds; mature wheat yields wheat and additional seeds. Crop stage is saved as a voxel edit.

## 0.6.26 — Cloudflare production deployment

- Added a Wrangler configuration for the Vite production bundle using Cloudflare Workers Static Assets and SPA fallback routing.
- Added a production GitHub Actions workflow that runs `npm ci`, the full test and SHA-256 verification suite, and `npm run build` before deploying.
- Deployment is triggered on pushes to `main` or manually through GitHub Actions. Configure repository Actions secrets `CLOUDFLARE_API_TOKEN` and `CLOUDFLARE_ACCOUNT_ID` before enabling deployment.
- The deployment workflow deliberately fails closed when Cloudflare credentials are absent; it does not publish an unverified build.


## 0.6.26 — Android packaging and gameplay audit

- Added Capacitor 9.2.0 for Android WebView packaging. The native wrapper loads the same Vite production build from `dist`; it does not fork or replace the gameplay JavaScript.
- Added `capacitor.config.json` with the stable Android application ID `com.adityaravalla027.mineshaft`, app label Mineshaft and HTTPS Android scheme.
- Added `.github/workflows/android-apk.yml`. It installs Node 24 and JDK 21, installs Android SDK API 37, runs the complete Node test and SHA-256 suite, builds Vite, generates/synchronises the Android project, assembles a debug APK and uploads the APK as a workflow artifact.
- Fixed the PWA icon references: HTML, manifest and offline worker now use the checked-in `public/icons/mineshaft.svg`. The worker cache version is 0.6.26 and removes both the previous MAATI cache prefix and stale Mineshaft caches.
- Added gameplay regression coverage for fixed-step timing, bounded catch-up, movement equations, step-up limits, voxel DDA selection, seeded terrain determinism and core hunger/respawn logic.
- Added Android packaging and offline-shell consistency tests.
- Added `docs/GAMEPLAY-PARITY-AUDIT.md` to distinguish implemented, partial and missing Survival mechanics and list the release gates.

### Android build

The Android build workflow produces an **unsigned-by-owner debug/test APK** signed by the CI debug key for device testing. It is not a Play Store release. To produce a public release APK or AAB, the owner must supply and protect a release keystore and signing credentials, then run the release build and test installation/upgrade on real devices.

Local Android build prerequisites: Node 24+, JDK 21, Android SDK API 37 and Android build tools. Commands:

```bash
npm install
npm run build
npx cap add android      # one-time project generation
npx cap sync android
cd android
./gradlew assembleDebug
```

See `docs/GAMEPLAY-PARITY-AUDIT.md` for the current release-readiness assessment and required gameplay/device QA. A successful CI APK build is a packaging milestone, not proof of commercial-quality game completeness.
