# Mineshaft Native — C++20 / Vulkan voxel engine

This directory is a **new native engine project**. It is intentionally separate from the existing Mineshaft JavaScript/Three.js application. It does not replace, relaunch or redeploy that application.

> **Status (20 December 2026):** Mineshaft Native 0.11.0 carries forward the 0.10.0 CPU voxel foundation and adds the first native Android client slice: C++20 NativeActivity, OpenGL ES 3.0 terrain rendering, deterministic biome terrain sampling, first-person movement/jump, touch look/movement and CRC32C-checked local player/world-seed saves: bounded image assembly/reads, same-directory atomic replacement, a validated previous-save backup, backup fallback recovery, optional primary repair, monotonic revision protection and deterministic I/O fault injection. The dependency-free suite now contains 162 named checks. The compatibility reference is pinned to Minecraft: Java Edition 26.4.1; the gameplay parity audit is defined, but the native game is not yet feature-complete and no parity percentage is claimed. Catch2 runtime CI and Android NDK/Gradle CI and emulator validation are pending; Vulkan device validation remains outstanding. The existing browser/Capacitor application is untouched. The local native source tree has not yet been synchronized to the reserved GitHub branch.

## Current milestone

**M2.4 — Native Android GLES client prototype** is implemented as a separate Android NativeActivity target. The browser/Three.js project is not used by the APK. The first client renders a deterministic biome-coloured terrain surface and supports touch movement, camera look, jumping and local save/restore. This is a playable client prototype, not yet the complete feature set or a release-ready game.

**CPU foundation**, the terrain bootstrap, per-section lighting reference and first persistence codec increment are implemented:

- C++20 / CMake 3.28+ / Ninja static library and headless demo.
- Fixed 20 Hz clock with a 250 ms frame clamp, five-step catch-up cap and interpolation alpha.
- 64-byte aligned `SubChunk` handle backed by a pool, with uniform 0-bit, 4-bit, 8-bit and direct 16-bit representations.
- Chunk-column ownership of 24 vertical sub-chunks, with revisioned atomic generation-stage tickets.
- Bounded `std::jthread` generation executor with dimension/chunk/revision-scoped jobs, priority/FIFO dispatch, cooperative cancellation and inspectable terminal states.
- A bounded `std::jthread` generation scheduler with stable priority/FIFO ordering, dimension-aware revision cancellation, cooperative stop tokens and inspectable job results.
- Versioned canonical column-state fingerprinting that is independent of palette width and allocator representation.
- Fixed-point Q1.15 multi-octave climate sampler for continentalness, erosion, peaks/valleys, temperature, humidity and weirdness.
- Deterministic eight-biome classification, base stone fill, biome surface/filler rules and sea-level water fill, with revision-checked Biomes→Noise→Surface stage transitions.
- Per-section 4-bit sky/block-light reference solver with direct skylight, material opacity, six-neighbour propagation and padded-mesher snapshot integration.
- Versioned 32×32 region metadata and raw chunk-record codec: v2 writes a CRC32C over the complete directory, reads legacy v1 metadata, and validates 64-bit region coordinates, explicit little-endian fields, bounds, overflow, overlap and chunk payload/header checksums.
- Durable region-file store: bounded complete-image assembly/reads, exclusive per-region writer lock, same-directory temporary file, file sync, atomic replace, previous-valid backup, primary/backup validation, fallback recovery, optional repair and fault injection.
- Canonical world-manifest v1 codec: world UUID/seed and snapshot revision, versioned player/entity/block-entity payload descriptors, strictly sorted region-image descriptors, exact-length validation and header/directory CRC32C; allocation-free encode/decode with unchanged outputs on failure.
- Revision-stamped 18×18×18 padded neighbour snapshot built from a 3×3 column neighbourhood, including face, edge and corner halos.
- 64-bit occupancy-row greedy mesher with Opaque/Cutout/Translucent output separation.
- Explicit 8-byte `PackedVertex` encoding and decoding.
- Amanatides–Woo 3D DDA raycast.
- Compile-time ABI assertions for `BlockState`, `SubChunk`, `PackedVertex`, `ChunkSnapshot18` and the 24-byte network packet header.
- Offline developer tests and Catch2 v3 tests for CI.

The Vulkan renderer/device shell, Android voxel block editing and swept voxel collision, FastNoise2 graph adapter, 3D density/cave/carver pipeline, structures, cross-chunk/incremental lighting, complete survival/inventory/crafting simulation, ECS/AI, multiplayer server, player/entity/block-entity serializers, world-level multi-file commit/recovery, schema migrations, compression, audio, full HUD/menu UI and modding are **specified module boundaries**, not yet implemented features. The M7.2a manifest codec is only a checksummed index for future snapshot files; it does not serialize or commit those payloads. Durable region-file I/O and atomic region replacement are implemented as a file-level primitive; they are not yet connected to complete world/player/entity save snapshots. The snapshot builder is a CPU-side consistency primitive; the generation scheduler is a separate bounded task executor, not yet wired into streaming or transactional terrain publication, and neither is a Vulkan publication path. The CPU foundation includes camera-relative origin rebasing, a timeline-retired staging-ring allocator, negative-safe world-coordinate addressing, deterministic task-local seed/RNG utilities, revision-safe column generation progression, canonical versioned column hashes and the first fixed-point terrain/surface stages, all independently testable without a Vulkan SDK.

## Build locally (no network required)

Requirements: CMake 3.28+, Ninja, C++20 compiler. The current environment used GCC 14.2 and CMake 3.31.6.

```bash
cmake --preset dev-offline
cmake --build --preset dev-offline -j2
ctest --preset dev-offline
./build/dev-offline/mineshaft_headless
```

`dev-offline` uses the dependency-free test runner because Catch2 cannot be downloaded in an offline environment. The current dependency-free suite reports 162 named checks. GCC Debug, GCC Release, GCC ASan/UBSan and Clang Debug are the validation matrix for version 0.10.0. The GitHub Actions workflow builds the corresponding Catch2 v3 suite on a network-enabled runner.

## Sanitizers and release build

```bash
cmake -S . -B build/sanitized -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DMINESHAFT_BUILD_TESTS=ON \
  -DMINESHAFT_ENABLE_SANITIZERS=ON
cmake --build build/sanitized -j2
ctest --test-dir build/sanitized --output-on-failure

cmake --preset release-native
cmake --build --preset release-native -j2
ctest --preset release-native
```

## Catch2 CI profile

```bash
cmake --preset ci-catch2
cmake --build --preset ci-catch2 -j2
ctest --preset ci-catch2
```

This profile fetches Catch2 v3.8.1 and therefore requires network access; it has not been executed in this offline container. No Vulkan SDK is required for the CPU foundations. Vulkan SDK/device validation remains a separate gate.

## Project documents

- `docs/ARCHITECTURE.md` — full target architecture, exact layouts, interfaces, state machines and module tree.
- `docs/BUDGETS.md` — 60 FPS, 20 TPS, host memory and VRAM budgets.
- `docs/FAILURE_MODES.md` — eight failure classes and prevention/test controls.
- `docs/MILESTONE_2_4_ANDROID_GLES_CLIENT.md` — the first native Android client, controls, renderer boundary and test status.
- `docs/MILESTONE_1_CONTRACT.md` — Phase 1 scope and acceptance tests.
- `docs/MILESTONE_2_FOUNDATION.md` — CPU-side render-origin and staging allocator contracts implemented ahead of Vulkan SDK integration.
- `docs/MILESTONE_2_1_WORLD_FOUNDATION.md` — canonical coordinate mapping and deterministic generation task seeds.
- `docs/MILESTONE_2_2_CHUNK_COLUMN.md` — 24-section column ownership and revision-stamped generation stage transitions.
- `docs/MILESTONE_2_3_COLUMN_HASH.md` — versioned, palette-independent canonical column-state fingerprints.
- `docs/MILESTONE_4_1_WORLDGEN_BOOTSTRAP.md` — fixed-point climate fields, biome classification, and the first two terrain-generation stages.
- `docs/MILESTONE_5_1_LIGHTING_REFERENCE.md` — synchronous per-section dual-channel lighting reference solver.
- `docs/MILESTONE_4_2_GENERATION_SCHEDULER.md` — bounded worker scheduling, priorities, revision-aware cancellation and lifecycle contracts.
- `docs/MILESTONE_6_1_REGION_CODEC.md` — versioned region metadata and raw chunk-record codec, including CRC32C and validation rules.
- `docs/MILESTONE_6_2_REGION_CODEC_V2.md` — v2 directory CRC32C, v1 backward reads, and overlap-safe payload decoding.
- `docs/MILESTONE_7_1_DURABLE_REGION_STORAGE.md` — bounded region-file writes/reads, atomic replace, backup/recovery and fault injection.
- `docs/MILESTONE_7_2_WORLD_MANIFEST.md` — canonical world snapshot manifest v1 and remaining M7.2 work.
- `docs/MINECRAFT_GAMEPLAY_PARITY_26.4.1.md` — version-pinned weighted gameplay parity requirements, acceptance bands and reference scenarios.
- `docs/MILESTONE_3_1_NEIGHBOR_SNAPSHOT.md` — revision-stamped 3×3 column neighbourhood capture for seam-safe immutable 18³ mesher inputs.
- `docs/PROMPT_MILESTONE_1.md` — self-contained continuation prompt for a fresh session.
- `docs/AUDIT.md` — current implementation and verification record.
- `integrity/sha256-v0.11.0.json` — release-critical SHA-256 manifest.

## Branch and ownership boundaries

Native project branch: `native-cpp20-vulkan-foundation`  
Project root within the repository: `native-cpp/`  
Existing browser game: left unchanged.

Every milestone must update code, tests, documentation, audit and SHA-256 manifest together. Do not call the native project commercial-ready until all runtime, gameplay, device, multiplayer, persistence and release gates are independently verified.