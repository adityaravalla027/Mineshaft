# Mineshaft Native implementation audit

**Project version:** 0.22.1 (Android renderer startup hardening; crafting overlay retained)  
**Audit date:** 23 December 2026  
**Repository target:** `adityaravalla027/Mineshaft`  
**Native branch target:** `native-android-0.22.1` (branch/source publication is not yet verified)  
**Source of truth:** canonical Library project `/Projects/Mineshaft-Native/`; local verified working copy `/mnt/data/mineshaft_native_work/project/`.  
**Intended repository path:** `native-cpp/`  
**Remote synchronization:** NOT DONE; no remote native source tree, remote CI or APK artifact is claimed.  
**Release judgement:** improved native voxel prototype; not complete Minecraft parity and not release-ready.

## Current v0.22.1 verification snapshot

M6.10 adds a portable `CraftingSession` over the existing deterministic recipe book. It owns Closed, Player, Station, Recovery and Stashed modes; supports 2×2/3×3 grids; validates inventory-to-grid and grid-to-inventory transfers on copies before commit; exposes read-only recipe preview; and delegates craft output to the existing capacity-first transaction. A stale station returns ingredients to inventory and falls back to player mode. If inventory cannot accept them, station mode is closed into Recovery while preserving the complete grid. Recovery mode permits retrieval and blocks station-only crafting. If inventory is still full, the recovery grid can be stashed while gameplay resumes; reopening the crafting control restores the grid so the player can free inventory capacity and retrieve the retained items. Validated session snapshots preserve mode, grid dimension and all nine slots.

The Android NativeActivity source now contains a modal GLES crafting overlay, touch slot selection/transfer, recipe output preview/craft action, close/return handling, station target/reach/line-of-sight revalidation, and input isolation while the overlay is open. Save-v8 serializes the crafting mode, grid dimension and nine item stacks. Save-v7 remains the block-state registry boundary: v1–v6 only accept block states 0–7; v7–v8 accept registered states through 10. The Android code has not been built with an Android SDK/NDK or executed on an emulator/device, so these are source-level implementation claims only. v0.22.1 additionally routes every partial EGL/GLES initialization failure through common renderer teardown, resets the handles, and permits a later window-init event to retry. A supplemental Clang syntax-only check against temporary Android/EGL/GLES declarations passed with zero warnings; this is not a real NDK compile.

| Gate | Result | Evidence |
|---|---|---|
| GCC Debug | PASS | 3/3 CTest targets; 246 baseline + 84 crafting + 56 world-feature checks |
| GCC Release | PASS (inherited) | v0.22.0 core matrix; not rerun after v0.22.1 Android-only patch |
| GCC ASan/UBSan | PASS (inherited) | v0.22.0 core matrix; not rerun after v0.22.1 Android-only patch |
| Clang Debug | PASS (inherited) | v0.22.0 core matrix; not rerun after v0.22.1 Android-only patch |
| Clang Release | PASS (inherited) | v0.22.0 core matrix; not rerun after v0.22.1 Android-only patch |
| Headless smoke | PASS | `Mineshaft Native 0.22.1`; deterministic mesh and fixed-tick output |
| Android C++ syntax-only | PASS (supplemental) | Clang C++20; temporary minimal API declarations; zero warnings; not NDK validation |
| Catch2 v3 runtime | PENDING | Catch2 package unavailable locally; new Catch2 session tests are source-only until network-enabled CI |
| Android Gradle / NDK build | NOT RUN | Android SDK/NDK/Gradle unavailable in this workspace |
| Android emulator / physical device | NOT RUN | No APK/emulator execution; no genuine Android screenshot is claimed |
| SHA-256 | PASS | v0.22.1 manifest regenerated and verified after final sync (count recorded in checkpoint) |
| GitHub native branch / CI | NOT DONE | No remote native source tree, CI result or APK artifact is claimed |
| Gameplay parity | NOT RATED | No full reference-compatible playable build has been tested |

Host test runner totals are exact: `mineshaft_tests` 246/246, `mineshaft_crafting_tests` 84/84 and `mineshaft_world_features_tests` 56/56. The five-profile core matrix was green at v0.22.0; GCC Debug was rerun for v0.22.1. The other four profiles are inherited evidence and were not rerun after this Android-only patch. These host-core results do not prove Android compilation, GLES overlay behavior, device rendering or complete gameplay parity.

The native C++ application is the primary Mineshaft project line. The browser JavaScript/Three.js application remains separate and untouched. Authentic development images must be captured from a compiled native APK on an emulator or physical device; generated concept images and browser captures do not count as gameplay evidence.

## 1. Scope and separation

The browser Mineshaft application remains untouched. This native C++20 project is a separate codebase and has not replaced, relaunched, redeployed or modified the existing JavaScript/Three.js application. The v0.11.0 APK was built and package/signature/ABI-verified, but its emulator did not boot; it is not a v0.14.0 artifact. The v0.12.0 CI also exposed a truncated remote offline-test source file and Catch2 boolean-expression assertions. Those source and CI issues have been addressed in the v0.13.0 workspace; v0.14.0 remote CI and Android emulator execution remain unverified. No complete-game or commercial-ready claim is made.

## 2. Implemented systems

| System | Status | Evidence / boundary |
|---|---|---|
| C++20 / CMake 3.28+ / Ninja static core and headless executable | Implemented | `CMakeLists.txt`, `CMakePresets.json`, `src/main.cpp` |
| Fixed 20 Hz simulation clock | Implemented | `include/mineshaft/core/simulation_clock.hpp`, `src/core/simulation_clock.cpp` |
| Canonical 16-bit `BlockState` | Implemented | `include/mineshaft/core/types.hpp` |
| 64-byte aligned palette `SubChunk` handle and pool | Implemented | `include/mineshaft/world/subchunk.hpp`, `src/world/subchunk.cpp` |
| Uniform / 4-bit / 8-bit / direct-16 palette formats | Implemented | Palette promotion, read/write, compaction and live-state-preserving tests |
| Padded 18³ neighbour snapshot | Implemented | `ChunkSnapshot18` ABI plus revision-stamped 3×3 neighbourhood builder with face/edge/corner halos and vertical section crossing |
| 8-byte packed vertex and 64-bit-row greedy mesher | Implemented baseline | `greedy_mesher.hpp/.cpp`; opaque, cutout and translucent output separation |
| Amanatides–Woo voxel DDA | Implemented | `voxel_raycast.hpp/.cpp`; negative-axis and edge/corner tie tests |
| 24-byte network packet header ABI | Declared and statically checked | `include/mineshaft/network/packet_header.hpp`; no network stack yet |
| Camera-relative render-origin rebasing | Implemented CPU primitive | `core/world_origin.hpp/.cpp`; authoritative world data is unchanged |
| Timeline-retired staging ring allocator | Implemented CPU primitive | `render/staging_ring.hpp/.cpp`; caller supplies mapped memory; no Vulkan submission or flush code |
| Canonical negative-safe block addressing | Implemented | `world/coordinates.hpp`; int64 X/Z, 24 zero-based vertical sections, checked round trips |
| Local voxel index encoding/decoding | Implemented | `x + 16*(z + 16*y)`; all 4096 local indices tested |
| Deterministic generation task seed derivation | Implemented | `generation/seed.hpp/.cpp`; world seed, dimension, chunk X/Z, stage and feature salt; overflow-safe signed ZigZag coordinates |
| Task-local SplitMix64 stream | Implemented | Fixed reference vector, unbiased bounded rejection sampling and `[0,1)` double generation |
| 24-section chunk-column ownership | Implemented | `world/chunk_column.hpp/.cpp`; 24 stable `SubChunk` handles and bounded section lookup |
| Revision-stamped generation progress | Implemented CPU state primitive | 64-bit atomic word: revision bits 8–63, stage bits 0–7; ordered stage IDs 0–10; invalidation rejects stale tickets |
| Bounded generation worker executor | Implemented generic CPU scheduler | `generation/job_scheduler.hpp/.cpp`; dimension-aware job identity, exact next-stage ticket validation, priority/FIFO dispatch, bounded queued work, cooperative stop tokens, exception state and explicit terminal-record release; terrain/streaming integration remains open |
| Canonical column-state fingerprint | Implemented | Versioned 64-bit FNV-1a over dimension, signed coordinates and canonical block IDs; independent of palette representation; golden vector tested |
| Fixed-point climate fields and biome sampler | Implemented bootstrap | `generation/terrain_generator.hpp/.cpp`; six Q1.15 domains, five octaves, version-1 golden vector, eight deterministic prototype biomes |
| Base terrain and surface generation | Implemented bootstrap | Base stone fill, biome top/filler layers, sea-level water fill; advances Biomes→Noise→Surface on a single-writer column; golden whole-column hash tested |
| Revision-stamped neighbourhood snapshot capture | Implemented CPU primitive | `world/neighborhood_snapshot.hpp/.cpp`; 9 column pointers, 216 section revisions, non-mutating failure paths and stale stamp validation |
| FastNoise2 graphs, 3D density/caves/aquifers/ores/structures/dimensions | Not implemented | Target architecture only; adapter and full 3D terrain pipeline remain open |
| Per-section dual-channel reference lighting | Implemented CPU reference | `lighting/reference_lighting.hpp/.cpp`; 4-bit sky/block channels, direct sky, opacity-aware six-neighbour flood fills, no heap allocation, padded snapshot integration |
| Region and chunk-record codec v2 | Implemented CPU codec | `persistence/region_codec.hpp/.cpp`; v2 writes CRC32C over all 1,024 directory entries, v1 metadata remains readable, header CRC protects the directory checksum, explicit little-endian layout, bounds/overflow/overlap/schema checks and per-record header/payload CRCs; overlap-safe decode |
| Durable region file store | Implemented local persistence primitive | `persistence/region_file.hpp/.cpp`; bounded image assembly/reads, exclusive per-region writer lock, same-directory temporary files, file sync, atomic replacement, previous-valid `.bak`, complete chunk validation, backup fallback and optional primary repair; fault injection included |
| World snapshot manifest v1 | Implemented metadata codec only | `persistence/world_manifest.hpp/.cpp`; world UUID/seed/revision, fixed payload descriptors, canonical region-image directory, exact-size validation, CRC32C and non-mutating decode failures; serializers and world commit remain open |
| Bounded voxel-world runtime and Android block editing | Implemented in v0.12.0 | `game/voxel_world.hpp/.cpp`; 5×5 generated columns, inner 3×3 greedy-meshed window, DDA mining/placement and bounded edit restore. Fixed window; no streaming. |
| Android NativeActivity GLES voxel client | Implemented vertical slice in v0.12.0; hotbar extended in v0.13.0 | `android/app/src/main/cpp/android_main.cpp`; native voxel mesh, touch controls, short-tap mining, long-press placement, nine-slot touch hotbar and CRC32C save v3. Physical-device validation remains open. |
| Nine-slot item inventory and hotbar | Implemented in v0.13.0 | `game/inventory.hpp/.cpp`; 64-item stack cap, atomic add/remove, slot selection, selected-slot consumption, validated restore and stable block/item ID mapping; Catch2 and offline checks. |
| Voxel player AABB overlap query | Implemented in v0.13.0 | Half-open bounded overlap query checks solid voxel occupancy, treats non-occluding water as non-solid, and rejects non-finite/unbounded volumes. It is retained as a starting-state guard for the swept controller. |
| Voxel player swept collision | Implemented locally in v0.14.0 | `VoxelWorld::sweep_solid_aabb()` clips the first solid-voxel contact along the full requested path in deterministic X/Z/Y order; reports exact floor/ceiling contacts; allows axis-separated horizontal sliding; rejects invalid requests and initial overlap. Step/slope solving and moving-platform/entity collision are not included. |
| Minecraft gameplay parity reference | Specified and version-pinned | `docs/MINECRAFT_GAMEPLAY_PARITY_26.4.1.md`; 100-point weighted domain catalogue and 75–80% / 90–95% acceptance gates; no gameplay parity score claimed until reference scenarios run |
| Cross-section/chunk lighting, incremental updates and environment runtime | Not implemented | No border transactions, source removal/reseed scheduler, tick budget, day/night, atmosphere or weather runtime |
| Vulkan 1.3 device/context/swapchain/renderer | Not implemented | SDK headers/libraries and a device are unavailable in this container; no Vulkan backend is claimed |
| Survival state machine | Implemented in v0.15.0 core | `game/survival.hpp/.cpp`; health, food, saturation, exhaustion, difficulty, deterministic regen/starvation ticks, fall-damage rule, death and respawn. Food acquisition, armor/effects and hazard sources remain open. |
| Full player physics, ECS/AI | Partially implemented | Bounded axis-separated swept voxel AABB collision is present; step/slope solver, fluids, redstone and entities/AI remain open |
| World-level save integration, entity/block-entity persistence and migrations | Not implemented | Region-file primitive exists; world manifest, entity/block-entity serialization, compression and data-fixer runner remain open |
| Server and multiplayer transport | Not implemented | Packet header ABI only; no network stack, authority validation or replication |
| Audio, retained UI, modding and production release pipeline | Not implemented | Target architecture only |

## 3. Current coordinate, column and generation contract

- World Y is inclusive `[-64,319]`, exactly 384 blocks or 24 sections.
- `BlockAddress.section_y` is zero-based `[0,23]`; section 0 starts at -64 and section 23 starts at 304.
- Horizontal chunk addressing uses mathematical floor division by 16 and non-negative local remainders. X/Z remain signed 64-bit and round-trip at `INT64_MIN` and `INT64_MAX`.
- Local section indexing is `x + 16*(z + 16*y)` for X/Y/Z local coordinates in `[0,15]`.
- Each `ChunkColumn` owns 24 `SubChunk` handles. The supplied `SubChunkPool` must outlive the column; the pool is intentionally unsynchronized and requires single-thread ownership or external synchronization.
- Generation stage IDs are stable `uint8_t` values: Empty=0, StructureStarts=1, StructureRefs=2, Biomes=3, Noise=4, Surface=5, Carvers=6, Features=7, InitializeLight=8, Light=9, Full=10.
- Generation progress packs a 56-bit non-zero revision in bits 8–63 and completed stage in bits 0–7. A stage advance accepts only the next stage and matching ticket revision. Invalidation increments revision and resets Empty. The class guards progress. `GenerationJobScheduler` supplies bounded task execution and cooperative cancellation, but callers still own single-writer column access and revision-checked immutable result publication.

## 4. Local verification results

Environment: GCC 14.2.0, Clang 17.0.0, CMake 3.31.6, Ninja 1.12.1. The v0.14.0 swept-collision increment passed five local build/test profiles: GCC Debug, GCC Release, GCC ASan/UBSan, Clang Debug and Clang Release. Each dependency-free run reports 194/194 checks, and the sanitizer run reports no findings. The Android SDK/NDK/Gradle build and emulator gameplay have not been verified in this local container. Remote Catch2, Android APK and emulator gates remain pending.

| Profile | Build | CTest | Offline named checks |
|---|---|---|---:|
| GCC Debug (v0.14.0 out-of-tree) | PASS | PASS | 194/194 |
| GCC Release (v0.14.0 out-of-tree) | PASS | PASS | 194/194 |
| GCC ASan + UBSan (v0.14.0 out-of-tree) | PASS | PASS | 194/194; no sanitizer findings |
| Clang Debug (v0.14.0 out-of-tree) | PASS | PASS | 194/194 |
| Clang Release (v0.14.0 out-of-tree) | PASS | PASS | 194/194 |
| Headless smoke run | PASS | PASS | Version 0.14.0 banner |
| Catch2 v3.8.1 package suite | PENDING REMOTE CI | PENDING | Local runtime package unavailable; v0.14 Catch2 test source added. |
| Vulkan SDK/device validation | NOT RUN | NOT RUN | Vulkan headers/libraries and an exposed GPU device are absent |
| Android NDK/Gradle CI | PENDING REMOTE CI | PENDING | No v0.14.0 APK has been built or verified yet. |


## 5. Additional regression coverage

- Palette transitions 0→4→8→16-bit preserve values; compaction narrows 17 live values to 16, 257 live values to 256, and uniform data back to 0-bit mode.
- DDA rejects invalid directions and out-of-range hits, handles negative rays on exact voxel boundaries, advances all tied axes on exact corners, and does not hit zero-area corner-only contacts.
- Greedy meshing removes shared faces, respects all six neighbour halo faces, routes cutout materials separately and does not merge faces with different light values.
- Origin rebasing respects strict 192-block hysteresis, snaps to a 256-block lattice, subtracts in double precision before float conversion and rejects non-finite or inexact-range positions.
- Staging ring tests real mapped-address alignment, contiguous wrap, capacity, 512-record bound, monotonic timeline commit order, FIFO retirement, stale token rejection, LIFO cancellation and CPU-view closure after commit.
- World addressing tests negative coordinates, Y endpoints, invalid Y, all 4096 local indices and signed 64-bit horizontal extremes.
- Chunk columns test all 24 sections, invalid section lookup, atomic single-winner stage advance, skipped-stage rejection, revision invalidation and complete 11-stage progression.
- Seed tests verify deterministic task identity, domain separation across every tuple field, INT64_MIN coordinate handling, a known SplitMix64 output, unbiased bounded sampling and `[0,1)` doubles.
- Terrain tests pin a fixed-point sampling vector, verify signed 64-bit coordinate handling, validate stage order, inspect stone/surface/water output and reject unrepresentable chunk extents.
- Lighting tests verify transparent direct sky, opaque sky barriers, emission falloff, material attenuation, full-wall blocking, snapshot interior-only updates, nibble validation and randomized agreement with an independent priority-queue oracle.
- Neighbourhood snapshot tests verify center/face/diagonal halo reads, vertical section transitions, world top/bottom air, absent-neighbour air semantics, neighbour-load invalidation, per-section revision invalidation, wrong-coordinate rejection and non-mutating failure outputs.
- Region-codec tests verify CRC32C, fixed 32×32 slot addressing, signed 64-bit region coordinates, little-endian metadata and chunk-record round trips, v2 directory checksum rejection, backward reads of v1 metadata, payload generation preservation, record/payload checksum rejection, overlapping decode spans, malformed headers, overlapping extents, overflow and unchanged caller outputs.
- Region-file tests verify complete region write/read, bounded payload assembly, prior-valid backup creation, pre-commit fault behavior, primary corruption recovery, optional primary repair, duplicate slot rejection, configured size limits and expected identity validation.
- World-manifest tests verify deterministic little-endian round trips, world identity and seed/revision fields, fixed payload descriptor order, sorted signed region coordinates, header/directory CRC32C, exact input length, region revision bounds, nil-UUID rejection, unsupported raw-length mismatches, excess-count bounds and unchanged caller outputs on failure.
- Generation-scheduler tests verify configuration/stage validation, bounded pending capacity and slot reclamation, priority/FIFO order, job-ID cancellation, dimension-scoped stale revisions, cooperative running cancellation, safe stop-callback inspection, exception capture, explicit record forgetting and shutdown.

## 6. Known limitations and engineering debt

1. `SubChunkPool` is intentionally unsynchronized; use one pool per worker or serialize pool operations. A `SubChunk` is single-writer.
2. `SubChunk::compact()` exists and is tested, but compaction scheduling is not yet integrated with column residency or background maintenance.
3. The generic generation scheduler is implemented, but it is not yet wired to `TerrainGenerator`, chunk streaming or the full stage pipeline. Stage result payloads, immutable snapshots and transactional revision-checked publication remain open.
4. The current mesher applies packed per-cell AO to all four vertices of a face; corner-specific AO sampling remains future work.
5. Mesh output still uses standard vectors; move high-volume job output to bounded PMR/job arenas before profiling large residency counts.
6. Neighbour snapshot capture requires the caller to hold a shared world read lock across source reads and through final mesh publication. `SubChunk` revisions and payloads are not atomic; the stamp is a stale-result guard, not a substitute for synchronization.
7. `ChunkSnapshotStamp` stores nine non-owning pointers and 216 32-bit section revisions. Column lifetime must extend through stamp validation; 32-bit revision counters should be widened before long-term high-frequency mutation workloads.
8. DDA currently targets voxel cells; non-cubic selection/collision AABB intersection is a later player-interaction extension.
9. Camera-relative origin and staging-ring code are CPU primitives. No Vulkan object creation, mapped-buffer flush/invalidate, synchronization barrier, swapchain, device-loss or resize state machine exists.
10. The fixed-point terrain bootstrap is deterministic integer arithmetic; FastNoise2 graphs and volumetric terrain are not implemented. Cross-platform graph parity and versioned generated-world baselines remain open for the future adapter.
11. `TerrainGenerator` is a fixed-point value-noise bootstrap, not FastNoise2. It has no 3D density, cave carving, aquifers, ores, structures or dimension transfer.
12. `generate_noise()` and `apply_surface_rules()` mutate the live chunk under an exclusive single-writer precondition; transactional immutable output publication is still required before concurrent generation jobs are enabled.
13. The reference lighting solver recomputes one section synchronously; there is no cross-section/chunk propagation, incremental clear-and-reseed, or tick-budgeted worker queue.
14. Region-file durability is implemented with file sync and atomic same-directory replacement; compression, world-level save transactions, entity/block-entity serializers, data-fixer migrations, disk-full/process-kill/Windows filesystem testing and backup retention/compaction policies remain open.
15. The generation executor retains terminal metadata until `forget()` and requires cooperative callbacks; it does not guarantee callback termination, terrain result publication or streaming lifetime management.
16. Catch2 package execution, remote CI and native branch synchronization are pending. No source synchronization to GitHub has been performed.
17. World manifest v1 describes player/entity/block-entity payloads and region images but does not serialize, store or validate the referenced payload bytes. There is no world-level transaction/commit point, dirty-region epoch scheduler, backup retention policy or migration runner yet.

## 7. Per-change audit record — 0.8.0

This 0.8.0 increment upgrades region metadata writes to format v2 while retaining v1 read compatibility. The v2 header uses its former four reserved bytes for a CRC32C over the full 24,576-byte directory; the header CRC covers the stored directory checksum, so a directory mutation is detected before entries are trusted. Chunk record v1 remains unchanged. Region/chunk decoding remains allocation-free and preserves caller metadata, generation and payload buffers on validation failure; payload restoration uses `memmove` for overlapping spans. New regression checks cover directory corruption, v1 decoding and overlapping source/destination spans. The previous increment added a bounded `std::jthread` generation scheduler with stable priority/FIFO dispatch, dimension-aware stale-revision cancellation, cooperative job stop tokens, exception capture, terminal-state inspection and joined shutdown. Queued cancellation physically removes heap entries, and stop callbacks are invoked outside the scheduler state mutex. The scheduler deliberately does not mutate chunks or publish generation data. It carries forward the revision-stamped 3×3-neighbourhood snapshot builder, the versioned region/chunk codec, and the bounded dual-channel CPU lighting reference: 4-bit sky/block fields, direct vertical sky input, opacity-aware six-neighbour propagation, fixed-size queues with no heap allocation, and padded mesher-snapshot integration. Regression tests cover opaque barriers, emission attenuation, invalid nibble rejection and randomized equality with an independent priority-queue oracle. It also carries forward the fixed-point terrain bootstrap: six independently salted Q1.15 climate fields, five octaves per field, quintic Q16.16 interpolation, an eight-biome threshold classifier, bounded surface-height formula, base stone fill, biome top/filler rules and sea-level water fill. The generator advances Biomes→Noise→Surface using revision-checked tickets and rejects full-chunk signed-coordinate overflow. The increment corrects `ChunkColumn::try_advance()` compare-exchange ordering to valid acquire-release/acquire semantics. Version-1 terrain and column-hash golden vectors plus offline/Catch2 tests protect deterministic outputs. FastNoise2, 3D density and cave/structure systems remain future work.

| Gate | Command / method | Result |
|---|---|---|
| GCC Debug | Clean `cmake --build build/dev-offline --target clean`, build and CTest | PASS, 131/131 |
| GCC Release | Clean `cmake --build build/release-native --target clean`, build and CTest | PASS, 131/131 |
| GCC ASan/UBSan | Clean `cmake --build build/sanitized-offline --target clean`, build and CTest | PASS, 131/131; no reported findings |
| Clang Debug | Clean `cmake --build build/clang --target clean`, build and CTest | PASS, 131/131 |
| Catch2 syntax | Clang C++20 syntax-only compile of all ten Catch2 test translation units with an external temporary shim | PASS; not an actual Catch2 run |
| Repeatability | 30 consecutive executions of `build/dev-offline/mineshaft_tests` after a clean Debug rebuild | PASS; 131/131 on every run |
| Headless smoke | `./build/release-native/mineshaft_headless` | PASS |
| SHA-256 source integrity | `python3 tools/verify_integrity.py integrity/sha256-v0.8.0.json` | PASS after manifest generation |
| Vulkan/device | Vulkan 1.3 SDK + real GPU | NOT RUN; backend not implemented |
| Remote branch | GitHub source synchronization | NOT DONE; reserved branch only |

**Release decision: NOT RELEASE-READY.** The 0.8.0 deliverable is a verified CPU engine foundation with deterministic terrain bootstrap, seam-aware snapshot capture, a generic bounded generation scheduler and a metadata/record codec, not a playable voxel game. Every subsequent source, test, configuration, workflow, asset or documentation change must be followed by the local build matrix, audit update and SHA-256 manifest regeneration.


## 8. Per-change audit record — 0.9.0

This increment adds `RegionFileStore`. Writes validate unique 0–1023 slots and per-file/per-chunk caps, rebuild all directory offsets and CRC32Cs from input spans, serialize a complete immutable image, write it to an exclusive same-directory temporary file, sync it, preserve a previous primary only when the full image is valid and matches the target region identity, then atomically replace the primary. POSIX writes call `fsync` on the file and parent directory; Windows writes use `FlushFileBuffers` and `MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`. A non-blocking per-region OS lock prevents concurrent writer interleaving. The store also enforces monotonic saved revisions against both validated primary and backup copies: stale writes are rejected, exact same-revision retries are idempotent, same-revision content conflicts are rejected, and an identical retry restores a missing/corrupt primary when the backup is the newest valid copy. Reads validate the primary metadata and every chunk record before publishing a `LoadedRegion`; on failure they try the `.bak` image. Optional repair reacquires the writer lock and rechecks for a concurrent newer primary before restoring the backup. Deterministic fault hooks and offline tests cover the pre-commit failure path, backup recovery and repair. The Minecraft compatibility audit is pinned to Java Edition 26.4.1 with a 100-point weighted catalogue; the actual parity score remains unrated because no complete native playable gameplay loop exists.

| Gate | Command / method | Result |
|---|---|---|
| GCC Debug | `cmake -S . -B /mnt/data/Mineshaft-Native-build-v0.9-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug` + build + CTest | PASS, 143/143 |
| GCC Release | `cmake -S . -B /mnt/data/Mineshaft-Native-build-v0.9-release -G Ninja -DCMAKE_BUILD_TYPE=Release` + build + CTest | PASS, 143/143 |
| GCC ASan/UBSan | `cmake -S . -B /mnt/data/Mineshaft-Native-build-v0.9-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DMINESHAFT_ENABLE_SANITIZERS=ON` + build + CTest | PASS, 143/143; no findings reported |
| Clang Debug | `cmake -S . -B /mnt/data/Mineshaft-Native-build-v0.9-clang -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=clang++` + build + CTest | PASS, 143/143 |
| Catch2 v3 | Clang C++20 syntax-only compile of all 11 translation units with temporary macro shim | PASS syntax only; actual Catch2 runtime NOT RUN |
| SHA-256 | `python3 tools/verify_integrity.py integrity/sha256-v0.9.0.json` | PASS, 84/84 files |
| Windows filesystem | Native Windows build, atomic-replace and recovery tests | NOT RUN |
| Fault crash / disk full | Process-kill and full-volume tests on target filesystems | NOT RUN |
| Vulkan/device | Vulkan renderer and real GPU | NOT RUN; backend not implemented |
| Remote branch | GitHub native source sync | NOT DONE |

**Release decision: NOT RELEASE-READY.** Durable region persistence is one subsystem only. World-level serializers, gameplay, Vulkan rendering, full world generation, cross-chunk lighting, AI, networking, audio/UI and device validation remain major gaps. No 75–95% gameplay parity claim is made.


## 9. Per-change audit record — 0.10.0

This increment adds the allocation-free world snapshot manifest v1 codec as M7.2a. The 64-byte `MWLD` header stores the non-zero world UUID, seed, snapshot revision, generator version, world schema and fixed directory shape. Its directory contains three fixed 32-byte payload descriptors (Player, Entities, BlockEntities) followed by up to 16,384 40-byte region-image descriptors in strict `(dimension, region_z, region_x)` order. The format is explicit little-endian; stored/raw payload lengths must match in v1; empty optional payload descriptors use zero lengths and checksum; region revisions cannot exceed the enclosing snapshot revision. CRC32C covers the full directory and the header checksum protects the stored directory checksum. Decode requires exact canonical length and validates all output-capacity and descriptor constraints before publishing the manifest, region list or count. The codec is an index only: payload serializers, files, save scheduler, dirty-region epochs and the world-level atomic commit/recovery transaction are not implemented.

| Gate | Command / method | Result |
|---|---|---|
| GCC Debug | `cmake -S . -B /mnt/data/Mineshaft-Native-build-v0.10-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug` + build + direct offline test runner | PASS, 157/157 |
| GCC Release | `cmake -S . -B /mnt/data/Mineshaft-Native-build-v0.10-release -G Ninja -DCMAKE_BUILD_TYPE=Release` + build + direct offline test runner | PASS, 157/157 |
| GCC ASan/UBSan | `cmake -S . -B /mnt/data/Mineshaft-Native-build-v0.10-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DMINESHAFT_ENABLE_SANITIZERS=ON` + build + direct offline test runner | PASS, 157/157; no findings reported |
| Clang Debug | `cmake -S . -B /mnt/data/Mineshaft-Native-build-v0.10-clang -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=clang++` + build + direct offline test runner | PASS, 157/157 |
| Headless smoke | `/mnt/data/Mineshaft-Native-build-v0.10-debug/mineshaft_headless` | PASS, version 0.10.0 banner |
| Catch2 v3.8.1 | All 12 translation units syntax-only PASS with an external macro shim; Catch2 runtime not executed | BLOCKED | Package fetch unavailable in this environment |
| Vulkan/device | Vulkan backend and real GPU validation | NOT RUN; backend not implemented |
| Windows filesystem / crash / disk-full | Native Windows, process-kill and full-volume fault testing | NOT RUN |
| SHA-256 manifest | `python3 tools/verify_integrity.py integrity/sha256-v0.10.0.json` | PASS, 88/88 release-critical files |
| GitHub native branch | Push/PR to reserved `native-cpp20-vulkan-foundation` branch | NOT DONE |

**Release decision: NOT RELEASE-READY.** M7.2a supplies a validated world manifest format, not a complete world snapshot save/load system. Player/entity/block-entity serializers, payload storage, save scheduling, world commit transactions, migrations, gameplay, Vulkan rendering, multiplayer and production release validation remain open.


## 10. Per-change audit record — 0.11.0 (native Android client prototype)

This increment adds a renderer-neutral native `GameRuntime` on top of the existing deterministic terrain sampler and an Android `NativeActivity` application using EGL/OpenGL ES 3.0. The first client generates a biome-coloured terrain mesh from the native Q1.15 terrain sampler, supports first-person movement/look/jump with touch input, and persists world seed plus player pose in an internal app file protected by CRC32C and temporary-file replacement. The APK is intended to contain native C++/GLES libraries and no WebView or browser assets.

| Gate | Command / method | Result |
|---|---|---|
| GCC Debug | Clean out-of-tree build + CTest | PASS, 162/162 |
| GCC Release | Clean out-of-tree build + CTest | PASS, 162/162 |
| GCC ASan/UBSan | Separate build + CTest + direct runner | PASS, 162/162; no ASan/UBSan findings reported |
| Clang Debug | Clean out-of-tree build + CTest | PASS, 162/162 |
| Headless smoke | `mineshaft_headless` | PASS, 0.11.0 banner |
| Android NDK/Gradle | `assembleDebug` with NDK 27.2.12479018, CMake 3.31.6, AGP 8.9.2 | PENDING; Android SDK/NDK are not installed in the current container |
| Android emulator | Install/launch NativeActivity and inspect GLES startup log | PENDING |
| Physical device | Touch, save/restore, thermal and frame-time soak | NOT RUN |
| Vulkan/device validation | Vulkan backend | NOT RUN; no Vulkan renderer is implemented |
| Full gameplay parity | Version-pinned compatibility scenarios | NOT COMPLETE; no parity percentage claimed |
| SHA-256 | `python3 tools/verify_integrity.py integrity/sha256-v0.11.0.json` | PASS, 100/100 files |

**Release decision: NOT RELEASE-READY.** 0.11.0 is a native Android playable prototype milestone, not completion of the whole game. Voxel mining/placement, swept collision, world editing persistence, caves/structures, incremental cross-chunk lighting, player survival/inventory/crafting, entities/AI, networking, audio, complete UI, Vulkan renderer and production device certification remain open.


## 11. Per-change audit record — 0.13.0 (inventory and hotbar)

| Item | Result | Evidence / boundary |
|---|---|---|
| Inventory model | PASS locally | Nine slots, stable initial block/item IDs, stack limit 64, atomic add/remove, validated restore, selected slot. |
| Native mining/placement integration | Implemented locally | Mining only removes a supported block when the item can be collected; placement consumes the selected item only after a valid world edit and refunds on failure. |
| Save compatibility | Implemented locally; Android runtime test pending | Save v3 adds inventory slots and selected hotbar slot under CRC32C; readers accept v1/v2/v3. Writes use temporary file then rename; fsync/directory durability is not yet certified. |
| Hotbar HUD/touch | Implemented locally | Nine visual slots, selected highlight, item swatches, stack gauges and touch selection. Native emulator rendering still needs CI validation. |
| GCC Debug / Release | PASS | 182/182 checks each. |
| GCC ASan/UBSan | PASS | 182/182 checks; no sanitizer findings reported. |
| Clang Debug | PASS | 182/182 checks. |
| Catch2 v3 | PENDING REMOTE CI | The 0.12 remote failure came from Catch2 boolean-expression macros and is corrected in the 0.13 workspace. |
| Android APK build / package verification | PENDING REMOTE CI | No v0.13.0 APK has been built or downloaded yet. |
| Android emulator smoke / save-restore | PENDING REMOTE CI | v0.11 emulator failed before boot; v0.13 workflow moved to Ubuntu 22.04 and extended boot timeout. |
| Physical Android device | NOT RUN | Touch, rotation, background/foreground, storage, thermal and frame-time soak remain open. |
| SHA-256 | PENDING FINAL MANIFEST GENERATION | Regenerate after the final source/docs/workflow edits and verify every file. |

**Release decision: NOT RELEASE-READY.** v0.13.0 adds a working inventory/hotbar data model and local Android integration, but the Android source has not yet passed a v0.13 CI build or emulator test. This milestone still uses a fixed generated/rendered window; it is not a complete survival sandbox. Camera-centred streaming, swept voxel collision, transparent fluids, full terrain features, crafting/survival simulation, ECS/entities/AI, multiplayer, audio, full UI/accessibility, Vulkan, world-level transactional saves, physical-device validation and gameplay-parity scenarios remain open. The old v0.11 APK is not a v0.13 build and must not be distributed as one.


## 12. Per-change audit record — 0.14.0 (swept voxel collision)

| Item | Result | Evidence / boundary |
|---|---|---|
| Sweep contract | PASS locally | Half-open AABB; bounded finite displacement; deterministic X, Z, Y resolution; invalid input returns failure and the generated-window perimeter acts as a collision wall. |
| Solid voxel contact | PASS locally | First contacted solid face clips movement; exact end-of-step contact is reported; non-occluding water remains traversable. |
| Anti-tunnelling | PASS locally | Regression sweeps a player AABB across a multi-block displacement and verifies collision at the first wall face. |
| Horizontal wall sliding | PASS locally | X is clipped before Z is swept, preserving unblocked tangential displacement. |
| Vertical floor/ceiling handling | PASS locally | Downward sweep clips at the supporting block face; upward sweep uses the corresponding ceiling rule. |
| Invalid start state | PASS locally | Initial overlap sets `started_overlapping` and returns zero movement; Android restores the previous player state. |
| GCC Debug / GCC Release / GCC ASan+UBSan / Clang Debug / Clang Release | PASS | 194/194 offline checks in each profile; no sanitizer findings. |
| Catch2 v3 | PENDING REMOTE CI | Local source includes explicit `catch_approx.hpp`; previous remote suite exposed a staging-ring fixture expecting 300 bytes to fail despite 324 free bytes. Fixture now requests 400 bytes and preserves the intended out-of-space assertion. |
| Android APK and emulator | PENDING REMOTE CI | Build, signature/ABI verification, NativeActivity launch, collision exercise and save-v3 restore remain unverified. |
| Native CI workflow ordering | CORRECTED LOCALLY | Checkout now precedes commands that use the `native-cpp/` working directory in the synchronized workflow copy. The repository-root workflow still requires v0.14.0 synchronization. |
| GitHub source synchronization | BLOCKED | The remote v0.13 branch is behind the local source snapshot; the v0.14.0 branch and its complete source tree have not been pushed. No remote build is represented as a v0.14 result. |
| SHA-256 | PASS LOCALLY | `integrity/sha256-v0.14.0.json` regenerated from the final source, tests, docs and workflow files; verifier passed: 120/120 manifest entries. |

**Release decision: NOT RELEASE-READY.** The increment upgrades bounded player collision from destination overlap resolution to swept voxel collision, but the controller remains axis-separated and has no step-up/slope solver, moving-platform support, entity collision, or automatic chunk streaming. A prior Catch2 v3 run uncovered an incorrect staging-ring regression-test request size; the fixture has been corrected but requires a fresh remote Catch2 run. Full terrain generation, survival/crafting, ECS/AI, multiplayer, audio, complete UI, world-level transactional saves, Vulkan, physical-device profiling and gameplay-parity scenarios remain open. No APK is represented as built until remote NDK/Gradle and emulator gates pass.


## 13. Per-change audit record — 0.15.0 (survival simulation)

| Area | Result | Detail |
|---|---|---|
| Survival rules | IMPLEMENTED LOCALLY | Deterministic 20 TPS state machine; 214 offline checks pass in GCC Debug. |
| Movement exhaustion | IMPLEMENTED LOCALLY | Walking and sprint input use distinct exhaustion rates; jump adds exhaustion. |
| Fall damage / respawn | IMPLEMENTED LOCALLY | Android voxel controller reports fall distance at landing; jump tap respawns a dead player. |
| Android save migration | IMPLEMENTED IN SOURCE | Writes v4; parses v1–v3 and defaults survival for older saves; validates v4 snapshot before restore. Android compilation is still pending. |
| HUD | IMPLEMENTED IN SOURCE | Adds health and food meters to GLES immediate UI geometry. Device layout is not yet validated. |
| Release integrity | PENDING | Manifest is generated only after remaining compiler profiles and final doc changes. |
| Remote synchronization | NOT DONE | No 0.15.0 GitHub branch or CI run yet. |


## 14. Per-change audit record — 0.16.0 (timed mining)

| Area | Status | Evidence / limitation |
|---|---|---|
| Block hardness profiles | IMPLEMENTED IN CORE | `game/mining.hpp/.cpp`; six solid blocks have explicit hardness/minimum-tier profiles; water/unknown IDs are unbreakable. |
| Timed mining state | IMPLEMENTED IN CORE | Target identity, per-frame progress, tool-tier and speed inputs, damage stage, bounded delta and reset semantics. |
| Harvestability | IMPLEMENTED IN CORE | Bare hand harvests soft blocks; stone/sandstone require a wood-tier tool; the current Android caller supplies hand only. |
| Android held control | IMPLEMENTED IN SOURCE | Hold-to-mine raycasts every frame, displays progress, inserts drop before world edit and rolls back on edit failure. NDK compilation/device test pending. |
| Tool item progression | NOT IMPLEMENTED | No pickaxe inventory item, recipe, durability, enchantments or tool-choice UI yet. |
| Offline tests | PASS | 228/228 in GCC Debug, GCC Release, GCC ASan/UBSan, Clang Debug and Clang Release. |
| Remote synchronization | NOT DONE | No `native-android-0.16.0` branch or remote CI run yet. |

**Release decision: NOT RELEASE-READY.** This is a first timed mining interaction, not a complete block-breaking system: tool items and durability, crack textures, particle/audio feedback, drop tables, and device validation remain open.


## 15. Per-change audit record — 0.17.0 (block-specific survival drops)

| Area | Status | Evidence / boundary |
|---|---|---|
| Block-to-item drop mapping | PASS LOCALLY | Stone→cobblestone; dirt→dirt; grass→dirt; sand→sand; snow block→4 snowballs; sandstone→sandstone. Water/unknown and failed harvests produce no drop. |
| Inventory item validation | PASS LOCALLY | Cobblestone and snowball are valid inventory IDs; block placement conversion rejects both as non-placeable in the current block set. |
| Android mining transaction | IMPLEMENTED IN SOURCE | Adds the exact drop count before block removal; removes that count if the world edit fails. NDK/device execution pending. |
| Catch2 regression source | ADDED | `tests/test_inventory_catch2.cpp`; Catch2 runtime not locally available. |
| GCC Debug / Release / ASan+UBSan / Clang Debug / Release | PASS | 233/233 offline checks in each profile; no sanitizer findings. |
| Clang Debug / Release | PASS | 233/233 offline checks in each profile. |
| Android NDK / emulator / device | PENDING | No APK build or device capture. |
| Remote branch / CI | NOT DONE | `native-android-0.17.0` is a local target only. |
| SHA-256 | PENDING | Final manifest must include all changed source, tests and documentation. |

**Release decision: NOT RELEASE-READY.** The increment improves the mining reward loop but does not implement registered pickaxes, tool durability, silk touch, fortune, item entities, pickup merging, recipes, or a complete block registry.


## 16. Per-change audit record — 0.18.0 (registered pickaxe items)

| Area | Status | Evidence / limitation |
|---|---|---|
| Stable pickaxe item IDs | PASS LOCALLY | Wooden/stone/iron/diamond pickaxes append as IDs 9–12; previous IDs 1–8 are unchanged. |
| Tool stack constraints | PASS LOCALLY | Pickaxes have a maximum stack size of one; inventory add and snapshot restore enforce it. |
| Selected-tool mining | PASS LOCALLY | Android resolves the selected hotbar item into an explicit tier/speed profile; non-pickaxe items fall back to hand. |
| Native HUD | IMPLEMENTED IN SOURCE | Separate pickaxe swatches added for the four new IDs. GLES screen/device layout still requires emulator confirmation. |
| Save compatibility | SOURCE-COMPATIBLE | Save-v4 persists 16-bit item IDs; no field layout change. Validation rejects stacked pickaxe IDs. |
| Android emulator save check | CORRECTED IN WORKFLOW | Emulator workflow checks save-v4, matching `android_main.cpp`; workflow itself has not run. |
| GCC Debug / GCC Release / GCC ASan+UBSan / Clang Debug / Clang Release | PASS | 237/237 checks in each profile; CTest passed; no sanitizer findings. |
| Catch2 / Android APK / emulator / real screenshots | PENDING | No local SDK/NDK/emulator; no v0.18.0 remote branch/CI result. |
| SHA-256 | PASS | Final v0.18.0 manifest verified: 130/130 files. |

**Release decision: NOT RELEASE-READY.** Pickaxe identity, harvest tier and speed now connect to the live mining controller, but durability, recipes, tools beyond pickaxes, mobs, redstone, fluid simulation, full worldgen and the actual Android rendering gate remain open.


## 17. Per-change audit record — 0.19.0 (pickaxe durability and save-v5)

| Area | Status | Evidence / limitation |
|---|---|---|
| Material durability limits | IMPLEMENTED IN CORE | Wooden 59, gold 32, stone 131, copper 190, iron 250, diamond 1,561, netherite 2,031; Java Edition values. |
| Tool mining profiles | IMPLEMENTED IN CORE | Wood/gold share mining level 0; stone/copper share level 1; iron level 2; diamond level 3; netherite level 4. Mining speeds 2/12/4/5/6/8/9. |
| Inventory item state | IMPLEMENTED IN CORE | `ItemStack` includes remaining durability; live tools must be non-stackable and have durability in `[1, maximum]`; non-tools and empty slots require zero. |
| Wear and breakage | IMPLEMENTED IN CORE / ANDROID SOURCE | Selected pickaxe loses one durability after a successful world block edit; zero durability clears the slot and emits a break log. Failed edits do not wear the tool. |
| Hotbar durability HUD | IMPLEMENTED IN ANDROID SOURCE | Pickaxe slots display a green-to-red remaining-durability bar; ordinary items retain quantity gauges. GLES/device layout still requires emulator confirmation. |
| Save compatibility | IMPLEMENTED IN ANDROID SOURCE | Save-v5 writes item, count and durability; v1–v4 readers remain, migrating older pickaxes to full durability. Corrupt current snapshots are rejected. Android runtime migration remains untested. |
| Offline regression suite | PASS | GCC Debug/Release, GCC ASan/UBSan, Clang Debug/Release all pass 246/246 checks; CTest passed; no sanitizer findings. |
| Catch2 / Android APK / emulator / real screenshots | PENDING | Catch2 unavailable locally; Android SDK/NDK/emulator absent; remote branch not synchronized. |
| SHA-256 | PASS | Final v0.19.0 manifest verified: 132/132 files. |

**Release decision: NOT RELEASE-READY.** M6.7 adds meaningful tool wear and save compatibility, but does not yet include recipes, repairs, Unbreaking/Mending, axes/shovels/hoes, full item entities, broad block/tool compatibility, mob/AI systems, fluids/redstone, full terrain generation, or Android device validation.


## 18. Per-change audit record — 0.20.0 (deterministic crafting core and save-v6 registry)

| Area | Status | Evidence / limitation |
|---|---|---|
| Item registry extension | PASS LOCALLY | OakLog, OakPlanks, Stick and CraftingTable append as stable IDs 16–19; IDs 1–15 remain unchanged; stack limits and restore validation include the new entries. |
| 2×2 / 3×3 grid model | PASS LOCALLY | Fixed nine-slot storage; player mode exposes four slots; table mode exposes nine; assignment, restore, invalid IDs and consumption are bounds/state checked. |
| Recipe matching | PASS LOCALLY | Exact shaped matches require every non-pattern slot to be empty; deterministic search supports offsets and optional horizontal mirroring. |
| Recipe coverage | PASS LOCALLY | Oak Log→4 planks; 2 vertical planks→4 sticks; 2×2 planks→crafting table; planks/sticks→wooden pickaxe; cobblestone/sticks→stone pickaxe. Crafted pickaxes start at full registered durability. |
| Craft transaction | PASS LOCALLY | Preview is read-only; output capacity is checked before ingredient consumption; a full inventory leaves the grid unchanged; failed input commit rolls the output back. |
| Save compatibility | IMPLEMENTED IN ANDROID SOURCE | Save-v6 retains the save-v5 field layout and accepts v1–v5; the updated item registry validates IDs 16–19. Android runtime migration remains untested. |
| GCC Debug / GCC Release / GCC ASan+UBSan / Clang Debug / Clang Release | PASS | Every profile passes 246 baseline checks plus 44 crafting checks; CTest passes both offline targets; no sanitizer findings. |
| Catch2 v3 runtime | PENDING | Dedicated crafting Catch2 test cases are included but not compiled locally because Catch2 is unavailable and the environment is offline. |
| Android APK / emulator / real screenshots | PENDING | Android SDK/NDK/emulator are unavailable locally. No fabricated or generated image is represented as native gameplay evidence. |
| GitHub source synchronization | NOT DONE | Exact synchronization is blocked by lossy Files text pagination for the very large offline-test source; do not publish a byte-mismatched tree. |
| SHA-256 | PENDING FINAL REGENERATION | Build the final manifest after all v0.20.0 source/docs/workflow changes. |

**Release decision: NOT RELEASE-READY.** M6.8 is a tested engine-level recipe model, not a complete player-facing crafting feature. The Android crafting screen, inventory-to-grid input, crafting-table placement/interactions, tree/log world generation, log block drops, recipe unlocks, remainder items, broad recipe coverage, shapeless recipes, furnaces/fuel/smelting, stonecutter, anvil, enchanting and brewing remain open. No parity percentage is awarded for a core-only crafting API.


## 19. Per-change audit record — 0.21.0 (block registry and natural oak resources)

| Area | Status | Evidence / limitation |
|---|---|---|
| Stable block registry | PASS locally | BlockStateId 0–7 frozen; OakLog=8, OakLeaves=9, CraftingTable=10 append-only; definition metadata drives mining, drops, placement, collision, occlusion and render pass. |
| Item/block domain separation | PASS locally | Explicit item↔block conversion APIs; no numeric cast between ItemId and BlockStateId. |
| Deterministic oak features | PASS locally | Stable world-seed and signed chunk coordinate salt; Forest/Plains only; cross-chunk canopy writes and negative coordinates covered by regression tests. The generator remains a bounded prototype, not the full feature-stage pipeline. |
| Portable break transaction | PASS locally | Rejects stale/unmineable states, reserves the drop before the edit and rolls it back if the edit journal cannot commit; full inventory leaves the block intact. |
| Portable placement transaction | PASS locally | Explicit item lookup, replaceability validation and inventory refund on failed edit commit. |
| Crafting table station gate | PASS locally | Requires actual table state plus visible raycast target within reach before opening a 3×3 grid. Android UI is not implemented. |
| Save-v7 boundary | IMPLEMENTED IN SOURCE | Writes version 7; reads v1–v6 with legacy state range 0–7 and permits states 0–10 only in v7. The pure compatibility helper has six added offline regression checks. Field layout unchanged. Android compile/runtime pending. |
| GCC Debug / Release / ASan+UBSan | PASS | Each profile: 3/3 CTest targets; 246 + 44 + 56 named checks. No ASan/UBSan findings. |
| Clang Debug / Release | PASS | Each profile: 3/3 CTest targets; 246 + 44 + 56 named checks. |
| Headless smoke | PASS | `Mineshaft Native 0.21.0`. |
| Catch2 v3 | PENDING | Dedicated tests are present; Catch2 runtime not run locally. |
| Android APK / emulator / real screenshots | NOT RUN | No SDK/NDK/emulator in local runtime; no screenshot fabricated. |
| Remote native branch / CI | NOT DONE | Do not claim source sync or remote run until exact source tree is published and CI artifacts are checked. |
| Release integrity | PASS | v0.21.0 ZIP extracted and verified: 143/143 release-critical files; ZIP and TAR.GZ SHA-256 sidecars generated. |

**Release decision: NOT RELEASE-READY.** Save-v7 parser uses the tested pure compatibility helper but is not Android-compiled in this environment. The Android crafting UI, save/load world integration beyond the existing edit snapshot, complete block catalog, multi-type trees/saplings, streaming-aware generation, FastNoise2/3D density/caves/ores/structures, fluids, redstone, mobs/ECS/AI, cross-chunk lighting, Vulkan renderer, world-level save transaction, multiplayer and production device certification remain open.


## 20. Per-change audit record — 0.22.0 (crafting session, touch UI source and save-v8)

| Area | Status | Evidence / limitation |
|---|---|---|
| Crafting session state machine | PASS locally | Closed, Player, Station, Recovery and Stashed modes; 2×2/3×3 grids; validated snapshot restore. |
| Inventory/grid transfer | PASS locally | Transfers validate copied inventory and grid states before commit; failed transfers preserve both sides. |
| Recipe preview and craft | PASS locally | Preview remains read-only; craft delegates to capacity-first `craft_one`; Recovery mode refuses station crafting. |
| Station invalidation | PASS locally | Loss of visible target/reach exits Station mode; contents return to inventory or remain in Recovery without loss. |
| Android crafting overlay | IMPLEMENTED IN SOURCE ONLY | GLES modal overlay, touch selection, one-item transfer, preview/craft and close/return; Android compile and device behavior not verified. |
| Input isolation | IMPLEMENTED IN SOURCE ONLY | Modal touch events are consumed; movement/mining/placement update is paused while crafting is open. |
| Save-v8 | IMPLEMENTED IN SOURCE ONLY | Persists mode, dimension and nine grid slots. Save-v7 remains the appended block-state boundary; v1–v7 remain readable. Android parser/writer not compiled in this environment. |
| GCC Debug / Release / ASan+UBSan | PASS | Each profile: 3/3 CTest targets; 246 + 84 + 56 direct checks. |
| Clang Debug / Release | PASS | Each profile: 3/3 CTest targets; 246 + 84 + 56 direct checks. |
| Catch2 v3 runtime | PENDING | Catch2 session/snapshot tests added but not compiled or executed locally. |
| Android APK / emulator / real screenshots | NOT RUN | SDK/NDK/emulator absent. No APK or gameplay PNG is claimed. |
| GitHub native branch / CI | NOT DONE | Workflow targets updated locally only; no remote publication. |
| SHA-256 | PENDING FINAL REGENERATION | Must include final source, tests, workflows and docs before release archive. |

**Release decision: NOT RELEASE-READY.** The core session behavior is host-tested. Android UI source, save-v8 migration and modal input must pass an actual NDK/Gradle build and API 35 emulator scenario before the player-facing crafting loop can be called verified. Drag/split, shift-click, item remainders, furnaces, broader recipes and full container persistence remain open.


## 21. Per-change audit record — 0.22.1 (Android renderer startup hardening)

The NativeActivity renderer previously had failure returns that could leave an EGL display, surface, context or GLES program partially initialized. Since the main loop used the display handle as its readiness check, a partial failure could block retries or allow rendering to proceed with incomplete state. The updated code routes all initialization failure paths through `destroy_display`, which releases acquired resources and resets handles. It also makes matrix indexing and CRC input-byte conversion explicit, eliminating the Clang warning set in the translation unit.

The project version is 0.22.1 and Android versionCode is 23. Save-v8 is unchanged. Clang syntax-only validation against temporary API declarations passed with zero warnings; GCC Debug build and all three offline CTest targets passed. The Android NDK/Gradle build, APK, emulator and device behavior remain unverified. This is a lifecycle robustness patch, not a gameplay feature or a claim of Android runtime readiness.
