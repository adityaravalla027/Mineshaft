# Mineshaft Native — C++20 / Vulkan Architecture Contract

**Document version:** 0.15.0  
**Target:** 64-bit desktop native client + headless authoritative server  
**Coordinate contract:** right-handed; +X east, +Y up, +Z south; one world unit = one metre = one block edge  
**Simulation:** 20 fixed ticks/second; 50 ms per tick  
**World vertical range:** Y = -64 through +319 inclusive; 384 blocks = 24 vertical 16³ sub-chunks

This is the native-engine specification. It does not replace or relaunch the existing browser/Capacitor application. The two runtimes remain separate until an explicit migration milestone.

## 1. Build and runtime baseline

- Language: ISO C++20, 64-bit only. GCC/Clang release: `-O3 -march=native`; MSVC release: `/O2 /arch:AVX2`. Portable CI must also build without host-only ISA flags.
- Build: CMake 3.28+, Ninja, vcpkg manifest mode and a committed registry baseline. Generate and commit `vcpkg-lock.json` after all target dependencies have been resolved on a network-enabled provisioning machine; it is not yet available in this offline source snapshot.
- Window/input: GLFW 3.4 minimum.
- Graphics: Vulkan 1.3, vulkan-hpp, VMA. Required features: dynamic rendering and Synchronization2. Descriptor indexing and multi-draw indirect are queried at startup; unsupported optional capabilities select a fallback path.
- Math: GLM, `GLM_FORCE_RADIANS`, `GLM_FORCE_DEPTH_ZERO_TO_ONE`; authoritative world coordinates use double precision. GPU-relative coordinates use float32.
- ECS: EnTT v3 API line, version pinned by the lockfile.
- Target jobs: `std::jthread`, stop tokens, a custom work-stealing pool and bounded MPMC queues. Worker count is `max(1, hardware_concurrency() - 2)`; the main and audio threads are not counted as workers. The current CPU milestone implements a simpler bounded priority/FIFO scheduler without work stealing or MPMC integration.
- Noise: FastNoise2 graph assets with explicit algorithm version and seed derivation.
- Audio: miniaudio device/mixer layer plus a separate HRTF, occlusion and reverb DSP layer.
- UI: Dear ImGui docking branch for developer tools; retained-mode, batched GPU UI for player-facing menus and HUD.
- Networking: ENet selected for the first transport implementation, with libsodium authenticated encryption and Zstd payload compression. The packet protocol remains transport-independent.
- Data/modding: LZ4 for frequently updated region payloads, Zstd for background compaction, nlohmann-json for authoring tools, simdjson for runtime reads, LuaJIT/sol2 for restricted scripts.
- Tests: Catch2 v3; unit, property, fuzz, golden-file and deterministic replay tests.

### Allocator contracts

| Allocator | Alignment | Lifetime | Ownership / prohibition |
|---|---:|---|---|
| Frame arena | 64 B | One CPU frame; triple-buffered | Reset only after the owning frame's CPU recording is complete; no entity or world ownership |
| Sub-chunk pool | 64 B | Until sub-chunk representation changes or chunk unloads | Pool owns payload blocks; `SubChunk` stores a non-owning pool address and releases through RAII |
| Job scratch arena | 64 B | One job | Thread-local; no pointer may escape the job completion fence |
| GPU staging ring | Vulkan copy alignment and 256 B minimum | Until transfer timeline value completes | Persistent mapped VMA buffer; never overwrite a range before its timeline value retires |
| Region decode arena | 64 B | One region load/save operation | Decode into a new immutable snapshot; publish only after checksum and schema validation |

No owning raw `new`/`delete` is permitted. Use RAII containers, `std::pmr` resources, pool handles and explicit non-owning spans. No allocation, blocking mutex acquisition, file I/O, JSON parse or script execution is permitted inside the 20 Hz hot inner loops.

## 2. Runtime, clocks and coordinate system

### Clock

`FixedStepClock` uses `dt = 0.05 s`. The render loop is variable at 60–240 FPS. Per rendered frame:

1. `frame_delta = clamp(now - previous_now, 0, 0.25)`.
2. Add `frame_delta` to the accumulator.
3. Execute fixed simulation steps while accumulator ≥ 0.05 s, capped at 5 steps per rendered frame.
4. Discard whole excess ticks after the cap and retain only the fractional remainder.
5. `alpha = clamp(accumulator / 0.05, 0, 1)`.
6. Render interpolated state `previous * (1 - alpha) + current * alpha`.

Simulation state is never interpolated or mutated by render code. At 60 FPS the clock normally executes zero or one step per frame; at 240 FPS it executes one step approximately every 12 render frames. The cap prevents the spiral of death; dropped time is reported in the profiler.

### World coordinates and rebasing

- Canonical server/world position: signed 64-bit block coordinates plus double-precision sub-block offsets.
- Chunk X/Z coordinate: `floor(world_coordinate / 16)`, including negative coordinates. The executable contract is in `mineshaft/world/coordinates.hpp`; it uses floor division and non-negative local remainders.
- Vertical section index is zero-based: `section_y = floor((block_y + 64) / 16)`, range `[0, 23]`, with absolute section origin `-64 + 16*section_y`. `locate_block()` rejects Y outside `[-64,319]` and retains signed 64-bit X/Z block coordinates without narrowing.
- Block cell: integer `(x,y,z)` identifies `[x,x+1) × [y,y+1) × [z,z+1)`.
- Camera-relative origin is snapped to the nearest 256-block lattice point per axis using C++ `std::round` (halfway values round away from zero). Rebase when the maximum absolute axis displacement from the current origin is strictly greater than 192 blocks. This hysteresis prevents origin churn while keeping the camera within 320 blocks on a single axis before a rebase; the snapped origin leaves at most 128 blocks of local displacement. GPU positions are `(world_position - origin)` cast to float32. Physics, saves, networking and entity identity never use rebased coordinates.

## 3. Canonical world storage

### Dimensions and indexing

- Column: 16 × 384 × 16 blocks.
- Sub-chunk: 16 × 16 × 16 = 4,096 voxels.
- Vertical sub-chunks per column: 24.
- Column storage index inside a sub-chunk: `index = x + 16 * (z + 16 * y)`; X is contiguous, then Z, then Y.
- A column key is `(dimension_id, chunk_x, chunk_z)`; a sub-chunk key adds `section_y`.

### Canonical state ID

`BlockStateId` is `uint16_t`; ID 0 is air. A state registry maps each canonical ID to a block definition plus property tuple. Block definitions are immutable after world creation. Property tuples are canonicalized and interned before gameplay starts. This is why 16-bit direct fallback is lossless; properties are not squeezed into a conflicting 16-bit per-voxel layout.

`BlockState` ABI:

| Offset | Field | Width |
|---:|---|---:|
| 0 | `canonical_id` | 16 bits |
| **Size** | | **2 bytes** |
| **Alignment** | | **2 bytes** |

### Palette-compressed sub-chunk

The runtime `SubChunk` handle is exactly 64 bytes and 64-byte aligned. Its payload is separately allocated from `SubChunkPool` in 64-byte-aligned size classes. The serialized payload uses little-endian integers and explicit byte packing; it does not serialize native pointers.

| Mode | Palette | Index/direct data | Logical payload | Allocated payload, align64 | Handle + payload |
|---|---:|---:|---:|---:|---:|
| Uniform 0-bit | Uniform ID stored in 64-byte handle | 0 B | 0 B | 0 B | **64 B** |
| 4-bit | 16 × uint16 = 32 B | 4,096 × 4 bits = 2,048 B | 2,080 B | 2,112 B | **2,176 B** |
| 8-bit | 256 × uint16 = 512 B | 4,096 × 8 bits = 4,096 B | 4,608 B | 4,608 B | **4,672 B** |
| Direct 16-bit | None | 4,096 × uint16 = 8,192 B | 8,192 B | 8,192 B | **8,256 B** |

4-bit nibble order: even voxel index occupies the low nibble; odd index occupies the high nibble. 8-bit indices use one byte per voxel. 16-bit mode stores canonical state IDs directly in little-endian order. Palette insertion promotes 0 → 4 → 8 → 16 bits; the old 4,096 state IDs are decoded and repacked before the new representation is published. `SubChunk::compact()` is an explicit off-hot-path maintenance operation that rebuilds from live voxel states and selects uniform, 4-bit or 8-bit storage when possible; it leaves direct-16 storage unchanged while more than 256 unique states remain. Compaction is not automatically scheduled. The sub-chunk revision increments after every authoritative mutation and successful representation rebuild. A mesh built for revision `r` may publish only if the current revision is still `r`.

Exact native handle fields: two 64-bit non-owning pointers (`SubChunkPool*`, payload address), uint32 payload capacity, uint16 palette size, uint16 uniform state, uint32 revision, uint8 bit width, uint8 flags, uint16 reserved and 32 reserved bytes. `sizeof(SubChunk) == 64`, `alignof(SubChunk) == 64` on the required 64-bit ABI. The payload is RAII-owned by the handle through the pool allocator.

### Neighbour snapshot

Meshing reads an immutable 18 × 18 × 18 snapshot: one-voxel halo on all six sides, including all 12 edges and 8 corners. `VoxelCell` is 4 bytes: `uint16 state_id`, `uint8 packed_light` (sky low nibble, block light high nibble), `uint8 packed_ao_flags` (AO low 2 bits). The unpadded cells occupy 23,328 bytes; `alignas(64)` allocation rounds to 23,360 bytes. `build_chunk_snapshot()` copies the selected section plus its complete 3×3 horizontal column neighbourhood and adjacent vertical sections; world boundaries and unloaded neighbour columns are air. `ChunkSnapshotStamp` is 960 bytes on 64-bit targets and 920 bytes on the supported 32-bit ARMv7 ABI, and records all nine column pointer identities plus all 216 sub-chunk revisions. A mesh is publishable only after `is_chunk_snapshot_current()` succeeds while the neighbourhood read lock remains held through publication. See `docs/MILESTONE_3_1_NEIGHBOR_SNAPSHOT.md` for precise indexing, errors, lock/lifetime rules and tests.

## 4. Binary greedy meshing and PackedVertex

Six face directions are processed for 16 slices each. Each 16×16 slice is represented by 16 `uint64_t` row masks; only the low 16 bits are occupied. `std::countr_zero` locates the next set cell. Greedy width is the maximal adjacent run with identical `FaceKey`; greedy height extends only while every bit and key in that run matches on the next row. A `FaceKey` contains canonical state ID, face texture layer, render pass, packed light, AO value and material flags. Two faces with different lighting, material, AO or pass never merge.

Three separate output arrays exist: opaque, cutout and translucent. Opaque and cutout write depth; cutout uses alpha testing. Translucent uses a separate depth-sorted submission list with depth writes disabled, and is sorted back-to-front by transparent draw unit. Face winding is selected by normal sign. The halo suppresses faces shared with neighbour chunks and prevents seam faces from being emitted at chunk boundaries. The CPU neighbourhood builder includes diagonal corner cells, preventing cracks caused by missing AO/material halo data at chunk edges.

### PackedVertex exact 64-bit layout

`PackedVertex` is a single `uint64_t`; no C++ bit-fields are used. Explicit encode/decode masks define the ABI.

| Bits | Width | Field | Valid range |
|---:|---:|---|---|
| 0–4 | 5 | X | 0–16 local vertex coordinate |
| 5–9 | 5 | Y | 0–16 local vertex coordinate |
| 10–14 | 5 | Z | 0–16 local vertex coordinate |
| 15–17 | 3 | Face normal enum | 0–5 |
| 18–19 | 2 | UV corner | 0–3 |
| 20–21 | 2 | Ambient occlusion | 0–3 |
| 22–25 | 4 | Skylight | 0–15 |
| 26–29 | 4 | Blocklight | 0–15 |
| 30–45 | 16 | Texture-array layer | 0–65,535 |
| 46–61 | 16 | Material/vertex flags | 0–65,535 |
| 62–63 | 2 | Reserved | Must be zero in protocol v1 |

`sizeof(PackedVertex) == 8`, `alignof(PackedVertex) == 8`. UV corner is a two-bit orientation selector; the shader derives repeated tile coordinates from the face-local block coordinates and uses `fract` for greedy-rectangle tiling. Vulkan vertex input consumes the packed word as `R32G32_UINT`; shaders unpack two 32-bit halves and do not require optional shader-int64 support.

### Vulkan frame pipeline

1. CPU builds/updates immutable mesh metadata and draw lists.
2. Compute culling evaluates camera frustum planes and previous-frame Hi-Z occlusion; newly visible or recently moved objects bypass occlusion for one frame.
3. Compute writes `VkDrawIndexedIndirectCommand` records and compacted visible draw indices.
4. Opaque pass renders front-to-back; cutout pass applies alpha-test threshold; translucent pass renders back-to-front with depth test enabled and depth writes disabled.
5. UI pass is batched after world composition.

Global bindless `Texture2DArray` uses a material registry of texture layers. VMA owns device-local vertex/index, texture and image allocations. A persistent mapped staging ring uses 64-byte-aligned suballocations and retires ranges only after the associated timeline semaphore value completes. `vkCmdPipelineBarrier2`/Synchronization2 transitions are explicit between transfer, compute, vertex-input and color/depth stages. MDI fallback is a CPU-generated loop of indirect draws when capability checks fail.

## 5. Lighting, sky and audio

### Executable per-section lighting reference

`mineshaft/lighting/reference_lighting.hpp` defines a 2-byte `LightMaterial` (`opacity:uint8`, `block_emission:uint8`), 1-byte `LightChannels` (sky low nibble, block light high nibble), a 4096-byte `LightVolume`, and `LightInput` with 4096 materials plus 256 incoming vertical-sky nibbles. `solve_reference_light()` validates every input nibble before work, computes direct sky from Y=15 to Y=0, seeds block emission, then solves independent six-neighbour floods. Edge cost is `max(1, neighbour.opacity)` so every propagation reduces intensity by at least one. Stable neighbour order is +X, -X, +Y, -Y, +Z, -Z. Work buffers are fixed arrays, no heap allocation occurs, and caller output is replaced only after both channels succeed. The bounded queue capacity is `4096*16`, derived from at most 16 light-level enqueue events per voxel. `apply_to_snapshot()` writes only the 16³ interior's packed-light byte, preserving block IDs, AO flags and the 18³ halo.

This is a correctness oracle for one section, not the production lighting system. It does not exchange border queues, invalidate light after block removal, schedule incremental clear/reseed jobs, persist light revisions or enforce a per-tick propagation budget.

### Voxel lighting target

Each cell stores 4-bit sky and 4-bit block channels in one byte. Light range: 0–15. Two independent BFS work queues propagate over six axis neighbours. Opaque cells block propagation; transparent attenuation is material-defined. Each propagated step decreases level by at least one, except direct vertical skylight according to the sky attenuation policy. Block emission seeds the block-light queue. Border updates enqueue the neighbour chunk's boundary cell with a revision token. Removing a source triggers local clear-and-reseed, not an in-place unbounded decrement loop. Queue work is budgeted per tick and retained across ticks; completion state is explicit.

**Current CPU reference implementation:** `mineshaft/lighting/reference_lighting.hpp/.cpp` provides a synchronous, allocation-free 16³ section solver. `LightChannels` stores sky in the low nibble and block light in the high nibble. Direct sky enters per `(x,z)` column; two independent six-neighbour flood fills propagate sky and emission using material opacity. Invalid non-4-bit material/sky input is rejected without modifying caller output. `apply_to_snapshot()` copies only the 16³ interior into the 18³ mesher snapshot, preserving voxel state, AO flags and halo cells. This is a correctness reference only: no cross-section/chunk border transactions, incremental removal/reseed queue, worker scheduling, per-tick work budget, atmosphere, weather or day/night runtime is implemented.

Day length: exactly 24,000 simulation ticks = 1,200 seconds = 20 minutes. `phase = (world_tick % 24000) / 24000`; sun angle is `2π * phase - π/2`. Moon phase uses an 8-state cycle, one state per three in-game days. Sky, fog, cloud density and ambient colour interpolate from the same deterministic phase.

Underwater fog uses exponential distance attenuation with water absorption coefficients per RGB channel. Lava uses shorter visibility and warm emission. Held-item/entity point lights are bounded to 16 nearest local lights in the first GPU pass; each has position, radius, intensity and RGB, packed into a 16-byte aligned record.

### Audio

The audio device and mixing graph run on an audio callback thread; no world lock or allocation is allowed in that callback. `AudioEmitter` stores entity ID, world-double position, velocity, sound category and max distance. The listener is camera orientation plus player velocity. Distance attenuation is inverse-distance-clamped; occlusion queries are sampled at no more than 10 Hz per emitter and cached for 10 ticks. Surface sound table key is `(material_id, event_id)` with step/break/place/land entries. Cave reverb selects impulse-response/parametric preset from a bounded ray sample count. Ambient music scheduler inputs are biome, time phase, weather, combat intensity and exploration state. miniaudio is the device/mixer base; HRTF, occlusion and reverb DSP are separate modules.

## Coordinate and task-seed implementation contract

The CPU implementation in `mineshaft/world/coordinates.hpp` owns block-to-sub-chunk addressing. `BlockPos` and `ChunkPos` use signed 64-bit integer coordinates. `BlockAddress` is `{ChunkPos chunk; uint8_t section_y; uint8_t local_x,local_y,local_z;}`; section Y is zero-based `floor((y+64)/16)` in `[0,23]`. `locate_block()` and `compose_block_position()` are checked inverses across the complete signed 64-bit X/Z range and preserve the caller output on failure. Local voxel indexing is `x + 16*(z + 16*y)` and has a tested inverse over all 4096 cells. Each `ChunkColumn` owns exactly 24 `SubChunk` handles and exposes pointer lookup for sections `0..23`; see `mineshaft/world/chunk_column.hpp`. Its `atomic<uint64_t>` generation word packs revision in bits 8–63 and completed stage ID in bits 0–7. Stage IDs are fixed from Empty=0 through Full=10. `try_advance()` accepts only the next stage for the matching revision; invalidation increments revision and resets to Empty. Generation task seeds are derived from `(world_seed, dimension_id, chunk_x, chunk_z, stage_id, feature_salt)` by `mineshaft/generation/seed.hpp`; each worker/task owns its own SplitMix64 stream. `world/stable_hash.hpp` additionally exposes `hash_column_state()`: a versioned 64-bit FNV-1a fingerprint over dimension ID, signed chunk coordinates and all canonical BlockState IDs in fixed section/index order. It intentionally ignores palette representation, allocator addresses and generation progress; it is a regression fingerprint, not a cryptographic digest. These CPU primitives do not themselves implement terrain noise or prove floating-point cross-platform determinism.

## 6. World generation, biomes and dimensions

### Deterministic identity and random streams

- World seed is an opaque `uint64_t`; each task identity is `(world_seed, dimension_id, chunk_x:int64, chunk_z:int64, stage_id:uint32, feature_salt:uint64)`.
- `derive_task_seed()` uses SplitMix64 with domain-separated, overflow-safe ZigZag coordinate encoding. Every task owns its own `SplitMix64Rng`; no shared mutable random stream is allowed across workers.
- The versioned column fingerprint is canonical FNV-1a over dimension, signed chunk coordinates and 24×4096 canonical `uint16_t` block IDs. It detects replay/regression changes but is not a cryptographic checksum or MAC.

### Current executable terrain bootstrap

The first executable sampler uses fixed-point lattice value noise while the FastNoise2 adapter remains pending. It is a versioned generator format (`kTerrainNoiseVersion=1`) with:

- `world_seed:uint64`, `dimension_id:uint16`, input block X/Z `int64`.
- Six climate outputs stored as signed Q1.15 `int16`: Continentalness, Erosion, Peaks & Valleys, Temperature, Humidity and Weirdness.
- Field base scales, in blocks: 2048, 1024, 512, 4096, 2048, 256 respectively. Five octave scales are each base scale divided by 1,2,4,8,16; octave weights are `[16,8,4,2,1]`, normalized by 31.
- Each field has an independent 64-bit domain salt; integer lattice coordinates use mathematical floor division; interpolation uses quintic fade `6t^5 - 15t^4 + 10t^3` in Q16.16.
- Base surface formula: `H = S + trunc((48*C + 36*P + 8*W - 12*E)/32768)`, clamped to `[-56,311]`; default sea level `S=63`.
- Biome classification uses integer threshold order: Ocean (`C<-11000`), Mountains (`P>17000 && E<-5000`), SnowyTaiga (`T<-14000`), Desert (`T>13000 && humidity<-10000`), Swamp (`humidity>14000 && T>-5000`), Taiga (`T<-4000`), Forest (`humidity>3000`), Plains fallback.
- `generate_noise()` requires `Biomes(3)`, writes Stone from Y=-64 through H inclusive and advances to Noise(4). `apply_surface_rules()` requires Noise(4), writes the biome top block, three filler layers and Water from H+1 through sea level, then advances to Surface(5).
- Prototype block IDs are Air=0, Stone=1, Dirt=2, Grass=3, Sand=4, Snow=5, Sandstone=6, Water=7. These are bootstrap IDs, not the final namespaced runtime registry.

`TerrainGenerator::sample()` is immutable, allocation-free and safe for concurrent sampling. Column-writing methods require exclusive single-writer ownership of the target `ChunkColumn` and its unsynchronized `SubChunkPool`; the caller must prevent concurrent voxel readers, other writes and revision invalidation until publication. The future scheduler must generate into private immutable snapshots, verify the revision, and atomically publish the completed stage. The current generator does not yet implement that transactional result-publish path. A bounded generic worker executor exists in `mineshaft/generation/job_scheduler.hpp/.cpp`, but terrain stages are not yet submitted through it.

### Target deterministic noise and density pipeline

The final generator adapter will use FastNoise2 SIMD graph assets with explicit node-graph version, library commit/version and seed schema stored in world metadata. The planned six climate fields above feed 3D Voronoi biome lookup with a 4-nearest weighted blend. Cave-specific biome selection uses depth and local noise. The signed density contract is `D(x,y,z) = D_base(continentalness, erosion, peaks, y) + D_overhang - C_spaghetti - C_cheese - C_noodle + D_structure_beard`; a voxel is solid iff `D>0`. Cross-architecture reproducibility must be verified with fixed graph version and golden outputs, not assumed from deterministic integer seed mixing alone.

### Current CPU generation job scheduler

`mineshaft/generation/job_scheduler.hpp/.cpp` provides a bounded `std::jthread` worker queue. Pending capacity is explicit; running callbacks do not occupy queue slots. Priority is ascending integer with FIFO job-ID tie breaking. Each submitted task carries dimension, chunk coordinates, an expected generation ticket and exactly the next stage ID. Workers receive a job-local stop token. Queued jobs can be cancelled immediately, running jobs cooperatively, and stale-revision cancellation is scoped to dimension plus chunk plus revision. Job state transitions are Queued→Running→Completed/Cancelled/Failed; standard and non-standard callback failures are retained as error state. Terminal records are caller-managed through `forget()`.

The worker executor intentionally does not mutate chunk columns. It does not make `SubChunkPool` thread-safe, and it is not yet integrated with terrain stage execution, streaming, result deduplication, priority aging, memory admission or transactional immutable publication. User callbacks must validate their revision ticket before publishing, and callers must release terminal records to bound metadata retention.

### Generation state machine

`Empty(0) → StructureStarts(1) → StructureRefs(2) → Biomes(3) → Noise(4) → Surface(5) → Carvers(6) → Features(7) → InitializeLight(8) → Light(9) → Full(10)`.

The current progress primitive is one `std::atomic<uint64_t>`: bits 8–63 are a non-zero 56-bit generation revision; bits 0–7 are the completed `uint8_t` stage ID. Successful stage CAS uses acquire-release; failure uses acquire. Invalidation increments revision and returns to Empty. The primitive rejects stale tickets and duplicate/out-of-order stage transitions. A separate bounded `GenerationJobScheduler` now executes caller-supplied callbacks, orders lower numeric priorities first with FIFO ties, and cancels by job ID or exact `(dimension, chunk, revision)`. Queued cancellation removes the heap entry; running jobs receive cooperative stop tokens. Exceptions and terminal states are inspectable until callers forget records. The scheduler does not own column data or publish stage results; immutable output buffers, revision-checked atomic publication and terrain/streaming integration remain required.

### Target terrain, caves and resource distribution

- Overworld: multi-biome terrain, overhangs, mountain and valley profiles, 3D spaghetti/noodle/cheese caves, local aquifers with pressure and water/lava level selection, biome strata and surface rules.
- Ore distributions: uniform `y = y_min + floor(u*(y_max-y_min+1))`; triangular `y = floor((u1+u2)/2*(range+1))+y_min`. 3D vein masks add noise, vein size, host-rock and exposure rules.
- Surface rule order: bedrock floor; biome top; biome filler; sand/gravel beaches; sandstone/terracotta depth layers; snow/ice temperature overlays; cave floor/ceiling and underwater materials.
- Structures: deterministic starts on region-grid candidates. Jigsaw/template pieces carry connector type, rotation, bounding box and terrain-beard profile. A spatial index rejects overlap except explicit connector joints. Structure changes publish as one transaction before Features completion.
- Vegetation: species templates include trunk/canopy/root masks, maximum height, biome tags, soil requirements and feature-local deterministic salts.

### Dimensions

- Overworld coordinate scale = 1.0.
- Nether-equivalent scale = 8:1 horizontal conversion: `nether_xz=floor(overworld_xz/8)`; reverse conversion multiplies by 8 and searches a valid portal landing volume.
- End-equivalent dimension has a void baseline and deterministic island density fields.
- Each dimension has isolated block/biome/structure/lighting registries, spawn rules, time/weather policy and save namespace. Portal transfer is a transaction: validate destination, reserve landing cell, serialize entity components, detach source, attach destination, update dimension ID and clear interpolation history. Failure rolls back to source.

## 7. Blocks, fluids, signals and scheduled simulation

### Block state and block entities

A block definition contains stable namespaced ID, canonical property combinations, collision/selection shapes, opacity, render pass, hardness, tool class, sound profile, light emission, blast resistance, fluid displacement and tick policy. Runtime canonical state is uint16. State property schemas include `facing:uint3`, `half:uint1`, `waterlogged:uint1`, `power:uint4`; these are encoded into the registry's canonical state table, not packed ad hoc into the voxel ID.

Block entities are separate typed records keyed by `(dimension, x, y, z)` with versioned payloads: Chest, Furnace, Sign, Spawner, Container, PortalController and future mod-defined types. They tick through registered callbacks and may not be embedded into the 16-bit block state.

### Scheduled and random ticks

Scheduled tick heap key is `(target_tick:uint64, priority:uint8, dimension:uint16, y:int32, z:int64, x:int64, sequence:uint64)`. Ordering is stable by target tick, priority, dimension, Y/Z/X and sequence. Duplicate suppression key is `(position, block_state_id, event_type)` for a scheduled target tick.

Random tick rate: **3 samples per random-tick-enabled sub-chunk per simulation tick**, sampled with replacement from a counter-based sub-chunk RNG. Crop growth, grass spread, leaf decay and ice melting are random-tick handlers. Random ticks execute after scheduled ticks and before entity AI. Unloaded sub-chunks do not simulate random ticks; crop growth on unload is an explicit bounded offline-time rule, not wall-clock catch-up.

### Fluids

Fluid cell stores fluid type, source bit, level 1–7 and falling bit. Water source has level 0 in the fluid-specific encoding; non-source water levels 1–7. Lava levels 1–7 with separate viscosity. Water update delay: 5 ticks per horizontal propagation; lava: 30 ticks in Overworld, 10 ticks in Nether-equivalent. Vertical flow is processed before horizontal neighbours. Horizontal water decay is 1 level; lava decay is 2 levels. Infinite water source requires two adjacent horizontal source cells and solid support below the destination. Lava has no infinite source rule in the baseline. Water + lava source collision creates obsidian; flowing water contacting lava source creates cobblestone; other lava contact creates stone under the material interaction table. Every update has a maximum 64 neighbour writes and reschedules remaining work.

### Redstone/signal graph

Signal strength is uint4 range 0–15. Weak and strong power are separate resolver outputs. Components: wire, torch, repeater, comparator, lever, pressure plate, button, observer, piston and sticky piston. Repeater delay: 2–4 ticks. Comparator output is 0–15. Pistons may move at most 12 blocks; immovable tags stop the transaction. Quasi-connectivity schedules updates for the piston cell and its one-block-above neighbour. Each signal update is an idempotent `(position, component, target_tick)` event; a maximum of 4,096 logic events per chunk per tick is enforced. On budget exhaustion the circuit is deferred and emits a profiler warning; it never spins indefinitely.

## 8. Player physics, survival, items, combat and AI

### Player controller

AABB width/depth = 0.6 m. Standing height = 1.8 m; sneaking = 1.5 m; swimming/elytra pose = 0.6 m. Automatic step height = 0.6 m. Coyote window = 3 ticks. Movement, gravity, friction and jump impulse are constants in a versioned `PlayerPhysicsProfile`. All velocity is metres/second; simulation integration uses 0.05 s. Collision uses swept AABB slab intersection against broadphase voxel shapes, resolving the earliest time of impact on each axis; the maximum sweep distance is subdivided only when the solver's conservative advancement cannot guarantee no tunnelling. Climbing is allowed only when the contacted block exposes a climbable collision/material tag; vertical speed is capped by the movement profile. Swimming applies buoyancy and quadratic drag, `a_y = g*(buoyancy_factor - 1) - drag_y*v_y*abs(v_y)`, with buoyancy factor from body immersion `[0,1]`. Elytra/glide pose uses 0.6 m height, gravity scaled by glide angle, horizontal lift from forward speed and a separately clamped pitch-to-dive conversion. DDA is Amanatides–Woo traversal with normalized ray direction, double-precision origin and a validated maximum query range of 1,000,000 blocks. The Phase 1 implementation returns the nearest voxel hit; selection AABB tests are added before final player integration.

Fall damage baseline: `damage = max(0, floor(fall_distance_m - 3.0 - safe_fall_bonus_m))`; landing multipliers and immunity are applied after the base result. Lava, fire, drowning, suffocation and combat are distinct damage types.

### Survival

- Health: 20 half-heart-independent units, stored as float with 1/256 quantization for network replication.
- Hunger: uint8 range 0–20; saturation float `[0,20]`; exhaustion float accumulated in points.
- Exhaustion: each 4.0 exhaustion consumes 1 saturation; when saturation is 0 it consumes 1 hunger. Sprinting, jumping, mining and regeneration add configured exhaustion.
- Oxygen: uint8 range 0–300 ticks; oxygen decreases by 1 per tick underwater after a 10-tick grace period; recovery is 4 points/tick above water.
- Regeneration: when hunger ≥18 and saturation >0, heal 1 health per 50 ticks and add exhaustion; starvation damage is 1 health per 80 ticks, with difficulty-specific floor caps.
- Armor/toughness: `effective_armor = clamp(armor - damage / (2 + toughness / 4), armor * 0.2, 20)`; `damage_after_armor = damage * (1 - effective_armor / 25)`. Resistance and enchantment reductions are separate multiplicative stages after armor.
- Status effects store type ID, amplifier uint8, remaining duration uint32 ticks, source entity and stacking policy.
- Game modes: Survival, Creative, Adventure, Spectator. Game mode permissions are server-authoritative.

### XP and equipment progression

XP to next level: for level `L`, `2L + 7` when `L < 16`; `5L - 38` when `16 ≤ L < 31`; `9L - 158` when `L ≥ 31`. Anvil prior-work penalty is `2^prior_work - 1`; survival rename/repair/enchant transaction has a hard 40-level cost cap in the baseline ruleset. Enchantment cost is generated by a deterministic table keyed by item type, enchantment ID, level, and material requirements; no random cost calculation occurs on clients.

### Items and crafting

`ItemStack` ABI is 16 bytes: item ID uint32, count uint16, damage uint16, component offset uint32, component byte length uint16, flags uint16. Component payload lives in a versioned arena/blob store; stack equality compares item ID, damage and canonical component data. Inventory transactions use a two-phase slot delta: validate expected revision and permissions, compute all input/output deltas, then atomically commit a new inventory revision. Grid sizes: 2×2 personal and 3×3 crafting table. Recipes support shaped, mirrored shaped and shapeless matching. Recipe book unlocks are server-side. Furnace tracks input, fuel, output, burn ticks and cook progress as uint32 ticks. Brewing tracks ingredient and 3 bottle slots with 400-tick default brew duration. Loot pools use integer weights and counter-based RNG; conditions are deterministic inputs, not callbacks into UI.

### Entities and combat

EnTT owns entity IDs and component storages. Core components: Transform, Velocity, AabbCollider, Health, DamageReceiver, RenderInstance, AudioEmitter, Living, Inventory, AIController, NavigationAgent, Breeding, SpawnOrigin, PersistenceTag. Entity/world collision uses swept AABB; entity/entity broadphase uses a 3D spatial hash with 4-block cells. Knockback is an impulse vector in m/s. Invulnerability frames: 10 ticks for the player, per-entity configurable for mobs. Critical hit requires falling state and not on ground, swimming, climbing or blinded; sweep hit tests a 1.0-block horizontal radius and applies configurable secondary damage. Projectiles use semi-implicit Euler: `v[n+1] = (v[n] + gravity*dt) * drag^(dt*20)`; `p[n+1] = p[n] + v[n+1]*dt`.

AI has perception, goal selection and action execution. Sensor set: player/target distance, line of sight ray count, recent sound event, health, time of day, light, hazard, last-known target. States: Idle → Roam → Investigate → AcquireTarget → Chase → Attack → Recover → Flee/ReturnHome → Despawn. Navigation uses 3D A* over standable clearance cells; heuristic is Euclidean distance, edge cost is movement distance + vertical change penalty + hazard penalty + crowd penalty. Lava and lethal drops are forbidden edges unless a capability component explicitly permits them. Path recalculation is no more than once every 5 ticks per agent. Spawn selection range is 24–128 m from a valid player; despawn beyond 128 m unless persistent or named.

## 9. Weather, UI and debug tools

Weather state machine: Clear → Rain → Thunderstorm → Rain → Clear. Each region stores current state, transition timer, precipitation intensity `[0,1]`, thunder intensity `[0,1]` and deterministic RNG seed. Lightning is a server entity/event with strike position, creation tick, damage radius, ignition policy and trap-conversion result. Weather is replicated as a compact region state, not as per-frame random client effects. Lightning entity impacts use deterministic event rules: strike damage and ignition are resolved server-side; a configured charged-trap structure may spawn a bounded skeleton/zombie ambush wave with a persisted event ID so reconnects cannot duplicate the trap.

Retained UI tree nodes have stable ID, parent, layout box, visibility, focus and accessibility role. Screens: Main Menu; World Creation (seed, mode, dimension, difficulty); HUD (hotbar, health, hunger, XP, crosshair, boss bars); Inventory; 2×2/3×3 Crafting; Furnace; Brewing; Container; Pause/Settings; Chat/Command Console; Accessibility. Commands: `/tp`, `/give`, `/time`, `/gamemode`; the server parses and validates permissions. Keybind registry supports rebinding, controller mapping, touch mapping and conflict resolution.

F3 profiler records FPS, CPU frame time, GPU frame time, p50/p95/p99, tick time, dropped ticks, chunk generation/mesh queue depth, chunk coordinates, biome, sky/block light, entity count, allocation count, resident RAM, VRAM, staging-ring occupancy, network RTT/loss and audio callback underruns. Frame-time graph stores 240 samples per metric.

## 10. Authoritative multiplayer

Single-player uses the same client/server command boundary as multiplayer; the local server runs in-process on a dedicated server thread. Server simulates at 20 TPS. Client sends input commands stamped with sequence and intended tick; server validates and returns last processed input sequence. Client reconciliation restores authoritative state and replays unacknowledged inputs. Entity interpolation buffer is exactly 100 ms = 2 simulation ticks.

Transport is ENet in the first version, with libsodium authenticated encryption. Packet framing is transport-independent; channels: 0 control/reliable, 1 player input/unreliable-sequenced, 2 block edits/reliable, 3 entity snapshots/unreliable-sequenced, 4 chunk streaming/reliable. Payloads use VarInt lengths and Zstd only if payload ≥256 bytes and compression saves at least 16% including header overhead. Chunk interest uses a deterministic spiral around player chunk; higher priority is lower squared distance, then Y, then Z, then X.

Server validates block reach ≤5.0 m (configurable by server rules), maximum movement delta against collision-resolved physics, block-break progress against material hardness and held-tool profile, inventory revision, attack reach, cooldown, dimension permission and packet rate. Client never authors block state, inventory outcome, loot, health or entity death.

### Network packet header exact ABI

Packed 24-byte little-endian header:

| Offset | Field | Width |
|---:|---|---:|
| 0 | Magic `0x4D53` | uint16 |
| 2 | Protocol version | uint8 |
| 3 | Channel | uint8 |
| 4 | Flags | uint8 |
| 5 | Header bytes (=24) | uint8 |
| 6 | Packet ID | uint16 |
| 8 | Sequence | uint32 |
| 12 | Acknowledgement | uint32 |
| 16 | Payload bytes | uint32 |
| 20 | Server tick low bits | uint32 |

Header size 24 bytes, alignment 1. Flags bit 0 compressed, bit 1 reliable, bit 2 fragmented, bits 3–7 reserved zero. VarInt payload subrecords follow the header. Packet parser rejects bad magic/version, header size, payload size above configured max, unknown required flags and integer overflow before decompression.

## 11. Persistence and modding

Region dimensions are 32×32 chunk columns, so one region covers 512×512 horizontal blocks and 24 vertical sub-chunks per column. File naming: `r.<region_x>.<region_z>.rg` inside a dimension directory. A region contains a 64-byte header plus 1,024 directory entries (24,640-byte metadata prefix). Region X/Z are signed 64-bit coordinates. Each 24-byte directory entry stores a record-header offset uint64, stored payload bytes uint32, raw payload bytes uint32, payload CRC32C uint32 and codec/schema flags uint32. A 24-byte `CHNK` record header carries generation, payload length, payload CRC32C and header CRC32C. The current region metadata writer emits format v2 with a CRC32C over the complete directory; readers retain compatibility with region metadata v1. Chunk-record envelopes remain v1 and support raw/uncompressed column-snapshot payloads. Compression remains a separate follow-up. Payload is a versioned column snapshot containing sub-chunk palettes, block entities and revision metadata. Entity and POI records are stored in separate region namespaces.

Autosave: dirty-region snapshot every 200 ticks (10 seconds) with staggered region budget; a full checkpoint no less often than 1,200 ticks (60 seconds). Save pipeline: immutable snapshot → encode → compress → write `.tmp` → fsync file → atomic rename → fsync containing directory → publish committed revision. The CPU codec validates the fixed header, explicit little-endian fields, 64-bit region identity, version-specific header bytes, offsets, lengths, overlap, schema flags and CRC32C before decode. `RegionFileStore` adds bounded filesystem reads, per-region writer exclusion, unique same-directory temporary files, file sync, atomic replacement, parent-directory sync on POSIX, validation of the previous image before preserving `.bak`, backup fallback and optional atomic primary repair. Windows uses `FlushFileBuffers` and `MoveFileExW` but still requires native Windows CI. Process-kill, disk-full and target-filesystem durability testing remain open. Load validates the primary and every chunk record before publishing a loaded image, then attempts the validated backup if necessary. Data fixer chain is monotonic: `version_n → version_n+1`; never rewrite original until migrated payload has been validated and atomically committed.

Registries are JSON/TOML authoring sources compiled into deterministic runtime tables for blocks, items, recipes, loot tables, biomes, structures, sounds and dimensions. LuaJIT is not a sandbox by itself: remove `io`, `os`, `debug`, package loading and unrestricted FFI; expose capability-scoped host functions only. Enforce per-tick instruction budget, memory quota and event recursion quota. Hooks: `on_block_break`, `on_entity_spawn`, `on_tick`. Mod/resource reload builds a shadow registry, validates IDs/dependencies/assets, then swaps registry generation at a simulation tick boundary. Existing entities retain their resolved registry generation until migrated.

## 12. Dependency graph and module boundaries

```mermaid
flowchart TD
  Platform[Platform: GLFW / OS / Input] --> Runtime[Core Runtime / Clock / Jobs]
  Runtime --> World[World Coordinates / Chunk Store]
  Runtime --> Sim[Simulation Scheduler]
  World --> Storage[Palette Sub-Chunks / Region IO]
  World --> Gen[Noise / Biomes / Structures / Dimensions]
  World --> Mesh[Snapshot / Binary Greedy Mesher]
  World --> Light[Sky + Block Light]
  Mesh --> Render[Vulkan Renderer / VMA]
  Light --> Render
  Render --> UI[Retained UI / ImGui Tools]
  Sim --> Blocks[Blocks / Scheduled Ticks / Fluids / Signals]
  Sim --> Player[Player Physics / Survival / Inventory]
  Sim --> ECS[EnTT Entities / Combat / AI]
  ECS --> Audio[Spatial Audio / HRTF / Reverb]
  Player --> Net[Authoritative Local/Remote Server]
  ECS --> Net
  Blocks --> Net
  Net --> Persist[Region Save / Entity / POI]
  Sim --> Persist
  Registries[Data Registries / Mod API] --> World
  Registries --> Blocks
  Registries --> ECS
  Registries --> Audio
  Tests[Catch2 / Fuzz / Replay Tests] --> Runtime
  Tests --> World
  Tests --> Sim
```

Dependency direction is one-way: `core → world/simulation → client/server adapters`. The core cannot include GLFW, Vulkan, ImGui, LuaJIT or transport headers. Renderer consumes immutable mesh/render packets. UI submits commands; it never writes world storage directly. Network commands enter the same simulation command queue as local single-player input.

## 13. Directory tree

```text
native-cpp/
├── CMakeLists.txt
├── CMakePresets.json
├── vcpkg.json
├── vcpkg-configuration.json
├── README.md
├── include/mineshaft/
│   ├── core/       types, clock, ids, result, logging, version
│   ├── memory/     frame_arena, subchunk_pool, staging_ring, job_arena
│   ├── jobs/       scheduler, work_stealing_pool, bounded_queue
│   ├── platform/   window, input, timing, filesystem, crash_handler
│   ├── world/      coordinates, dimension, chunk, subchunk, snapshot,
│   │               block_registry, biome_registry, structure, density,
│   │               greedy_mesher, voxel_raycast, chunk_streamer
│   ├── render/     vulkan_context, device_caps, vma_allocator, descriptors,
│   │               pipelines, shaders, render_graph, culling, hiz, draw_list
│   ├── lighting/  light_cell, propagation_queue, sky_light, block_light,
│   │               atmosphere, weather_lighting
│   ├── generation/ noise_graph, climate, biome_sampler, terrain_density,
│   │               aquifer, ore_vein, carver, structure_placement, features
│   ├── simulation/ tick_scheduler, block_tick, random_tick, fluid, signal,
│   │               redstone, weather, time_of_day
│   ├── player/    input_command, controller, swept_aabb, movement,
│   │               survival, status_effect, game_mode, interaction
│   ├── items/     item_registry, item_stack, component_store, inventory,
│   │               recipe, crafting, furnace, brewing, loot
│   ├── entities/  entity_registry, components, spatial_hash, collision,
│   │               combat, projectile, perception, behavior_tree, navigation,
│   │               breeding, spawning
│   ├── network/   packet_header, varint, codec, transport, server, client,
│   │               replication, prediction, reconciliation, validation
│   ├── persistence/region_file, region_index, compression, checksum,
│   │               snapshot, save_scheduler, data_fixer, entity_store, poi_store
│   ├── audio/     device, mixer, emitter, attenuation, hrtf, occlusion,
│   │               reverb, sound_table, music_scheduler
│   ├── ui/        retained_tree, layout, input_router, hud, menu, inventory_ui,
│   │               crafting_ui, chat, command_registry, accessibility
│   └── modding/   registry_loader, script_vm, capability, event_bus,
│                   resource_pack, hot_reload
├── src/           matching implementation directories
├── shaders/       common, world, opaque, cutout, translucent, culling, hiz, ui
├── assets/        registries, textures, models, sounds, structures, fonts
├── tools/         asset_compiler, world_inspector, region_inspector, replay_tool
├── tests/         unit, property, fuzz, deterministic, integration, performance
├── docs/          architecture, protocol, region_format, mod_api, audits
└── .github/workflows/native-ci.yml
```

Only the `core`, `world/subchunk`, `world/greedy_mesher`, `world/voxel_raycast` and clock modules are implemented in Milestone 1. Other directory boundaries are planned interfaces, not claimed implementation.


## 14. Implemented native gameplay slice (0.13.0)

The separately built Android NativeActivity currently uses EGL/OpenGL ES 3.0 and a bounded 5×5 generated / 3×3 meshed voxel window. It provides first-person movement, jump, DDA block mining/placement, a nine-slot inventory with 64-item stacks, touch hotbar selection and CRC32C-protected save version 3. Save readers retain version 1 and 2 compatibility. This is a narrow prototype slice; the target Vulkan desktop renderer, fully streamed world, complete survival simulation, inventory registry migration, ECS/server/networking, audio and production UI described elsewhere in this contract are not implemented.


## 15. Implemented bounded swept voxel collision (0.14.0)

The Android vertical slice uses `VoxelWorld::sweep_solid_aabb()` for player movement. The query contract is a finite, half-open AABB plus a finite displacement bounded to 16 world units per axis and within the generated world window. Invalid inputs return `false`; a start volume already intersecting a solid voxel or extending beyond the generated window returns a successful query with `started_overlapping=true` and zero allowed motion. The generated window perimeter is a hard collision wall.

The solver sweeps X, then Z, then Y. For each axis it enumerates voxel cells intersected by the swept interval and tests overlap on the other two axes. The nearest solid contact clips that axis displacement; exact contact at the end of the requested movement is still flagged as a collision. X/Z ordering allows motion along a wall after the blocked component is clipped. Material collision is controlled by `MaterialOccludes`, so water remains non-blocking in this prototype. The Android adapter applies the clipped displacement and resets vertical velocity on floor/ceiling contact.

This is a bounded axis-separated swept-AABB controller, not a full character physics implementation. It does not implement step-up, slope handling, moving platforms, rigid bodies, entity collision, depenetration, continuous collision across unloaded chunks, or automatic world streaming. These are separate acceptance items in the gameplay roadmap.


## 16. Survival simulation (0.15.0)

`game::SurvivalState` is a platform-independent deterministic state machine advanced by `GameRuntime` at 20 ticks per second. It validates all restored state before commit. Android owns presentation and persistence: save-v7 encodes the survival snapshot, tool durability and expanded block-state IDs, while reading legacy v1–v6 records and upgrading old pickaxes to full durability. The voxel collision controller reports fall damage at landing; the core survival object applies the rule and manages death/respawn resources. Food acquisition, food items, armor, effects and environmental damage sources are separate future components.


## 17. Native crafting core (0.20.0)

`game::CraftingGrid` is a platform-independent 2×2 player grid or 3×3 crafting-table grid. `game::RecipeBook` uses a fixed, deterministic recipe registry and exact shaped-grid matching; recipes may be translated within the active grid and may opt into horizontal mirroring. The initial recipes are one Oak Log→four Oak Planks, two vertically aligned Oak Planks→four Sticks, a 2×2 Oak Plank square→Crafting Table, and the 3×3 Wooden/Stone Pickaxe patterns.

`RecipeBook::match` is preview-only and leaves the grid unchanged. `craft_one` first inserts the complete output into the inventory; only after output capacity is confirmed does it consume input slots. If the input commit fails, it removes the output again. Grid restore, slot bounds, item identity, stack limits, and damageable-item rejection are validated before state publication. Android input/UI does not yet expose this model, and tree/log acquisition, table placement/interaction, recipe remainders, furnace progression and recipe unlocking remain separate gameplay milestones.


## 18. Block registry and deterministic oak features (0.21.0)

`game::BlockDefinition` is the authoritative prototype block descriptor. It binds a stable `BlockId`/`BlockStateId` to hardness, minimum tool tier, drop item/count, placement item, top/side/bottom texture layers, render pass, material flags and gameplay flags for rendering, solidity, occlusion, targetability, replaceability and foliage. Existing state IDs Air=0 through Water=7 are frozen; OakLog=8, OakLeaves=9 and CraftingTable=10 are append-only. `ItemId` is a separate domain. Placement and drops use explicit registry functions; raw numeric casts are invalid.

`VoxelWorld::generate_oak_tree_features` runs deterministically after terrain surfaces are generated. Candidate positions are derived from the world seed, chunk coordinates and a stable feature salt. Only Forest and Plains biome surfaces are eligible in this increment. The trunk and clipped canopy are written into generated columns using the private generation write path, not the player edit journal. Candidate ownership is restricted to the inner generated columns so the canopy can cross an adjacent chunk seam while remaining inside the five-by-five bounded window. This is a bounded oak prototype, not the complete multi-stage structure/feature pipeline or all Java Edition tree variants.

`VoxelWorld::break_block` validates the current target state and registry mining policy, reserves any valid drop in the inventory, applies the world edit, and removes the reserved inventory result if the world edit cannot commit. `place_selected_block` performs the inverse item-to-state lookup, checks replaceability and rolls back item consumption on edit failure. The crafting-table interaction method requires the actual CraftingTable state, a target hit and line of sight within the interaction reach before providing a 3×3 grid. The Android inventory/grid UI remains future work.

Android save-v7 retains the existing record fields but makes the block-state registry expansion explicit. Readers for v1–v6 continue to enforce the legacy maximum state ID (0–7); v7 accepts the append-only states through CraftingTable=10.


## 19. Crafting session and Android modal UI (0.22.0)

`game::CraftingSession` is the platform-independent owner of the transient grid and interaction mode. It distinguishes Closed, Player (2×2), Station (3×3) and Recovery (stale station with unreturned ingredients). Transfer operations build candidate inventory/grid states, validate both, then commit; failed transfers do not partially mutate either side. Recipe matching remains in `RecipeBook`, preview remains read-only, and output is produced through the existing `craft_one` capacity-first transaction. Station invalidation returns the grid to inventory and resets to player mode; if capacity is insufficient, Recovery retains all grid items and disallows station-only crafting. A Stashed mode hides the recovery UI without clearing its contents, allowing the player to return to the world, free inventory capacity and reopen the grid. A validated snapshot includes mode, dimension and all nine slots.

The Android NativeActivity source owns a session and renders a modal GLES overlay. While open, the main loop pauses world movement, mining and placement; touch input is routed only to the overlay. The overlay selects an inventory slot, transfers one item per tap into a grid cell, supports moving grid items back, displays the recipe output and invokes craft. Station mode rechecks the current DDA target each frame. Save-v8 appends mode, grid dimension and nine item/count/durability tuples after the survival snapshot; older v1–v7 records have no session payload and restore to a closed session. Android SDK/NDK compilation and runtime verification remain pending.
