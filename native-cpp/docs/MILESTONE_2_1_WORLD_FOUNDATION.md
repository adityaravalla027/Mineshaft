# Native foundation increment — world addressing and deterministic task seeds

**Version:** 0.4.0  
**Scope:** CPU-only world-coordinate, chunk-column ownership, generation-stage and deterministic seed primitives.  
**Not included:** noise graphs, biome generation, terrain generation, structure placement, world persistence or Vulkan runtime.

## 1. Coordinate contract

The world uses 16×16 horizontal chunk columns and 16×16×16 sub-chunks. The vertical range is inclusive `Y=-64…319`, which yields exactly 24 sub-chunk sections with zero-based section indices `0…23`.

For a block position `(x,y,z)`:

- `chunk_x = floor(x / 16)` and `chunk_z = floor(z / 16)`.
- `section_y = floor((y + 64) / 16)` as a zero-based section index in `[0,23]`. Local Y is `(y + 64) mod 16`. The absolute section origin is `-64 + 16*section_y`.
- Local coordinates are the non-negative remainders in `[0,15]`.
- C++ signed integer division truncates toward zero, so the implementation explicitly adjusts a negative remainder to obtain mathematical floor division. For example, block X `-1` belongs to chunk X `-1`, local X `15`; X `-16` maps to chunk `-1`, local `0`; X `-17` maps to chunk `-2`, local `15`.
- Horizontal chunk coordinates are `int64_t`; no `int32_t` narrowing occurs when addressing the supported horizontal integer range.
- Y outside `[-64,319]` is rejected instead of clamped or wrapped.

Sub-chunk local linear index is fixed as:

`index = x + 16 * (z + 16 * y)`

The inverse decoder is defined for indices `0…4095`. `locate_block()` and `compose_block_position()` are inverse operations over the complete signed 64-bit horizontal coordinate range and configured Y range. Failed lookups leave caller output untouched. These functions are the canonical bridge between world positions, chunk streaming and the existing `SubChunk` storage layout.

## 2. Chunk-column ownership and generation progress

`ChunkColumn` owns exactly 24 `SubChunk` handles for section indices `0…23`, corresponding to world Y `-64…319`. Section lookup is zero-based and returns null for an invalid index. The caller-owned `SubChunkPool` must outlive the column; the pool remains unsynchronized and must be worker-local or externally serialized.

Generation state is an ordered enum: `Empty → StructureStarts → StructureRefs → Biomes → Noise → Surface → Carvers → Features → InitializeLight → Light → Full`. A `GenerationTicket` contains a 56-bit revision and the completed stage. `try_advance()` performs one atomic compare/exchange and accepts only the next sequential stage for the exact revision. Competing workers holding the same ticket cannot both win. `invalidate_generation()` increments the revision and resets progress to `Empty`, making older worker tickets stale. Revision exhaustion is explicit and reported as failure.

This provides a thread-safe stage-progress token, not a job scheduler or immutable input/output pipeline. Sub-chunk data remains single-writer and is not made thread-safe by the progress atomic.

## 3. Deterministic generation seed contract

A generation task is identified by:

`(world_seed, dimension_id, chunk_x, chunk_z, stage_id, feature_salt)`

`derive_task_seed()` folds all six fields through explicitly specified SplitMix64 integer mixing. Signed chunk coordinates use an overflow-safe ZigZag encoding, so negative values and `INT64_MIN` are unambiguous. The derivation uses only fixed-width integer arithmetic; it does not depend on thread scheduling, global RNG state, wall-clock time or process address space.

`SplitMix64Rng` is a task-local non-cryptographic pseudorandom stream:

- `next_u64()` emits the standard SplitMix64 sequence.
- `next_bounded(bound)` uses rejection sampling to avoid modulo bias and rejects `bound == 0`.
- `next_unit_double()` uses 53 high bits and returns a value in `[0,1)`.

This is a deterministic seed/RNG primitive, not a claim of cryptographic security or a complete terrain-generation determinism guarantee. Floating-point noise libraries and cross-platform generation still require their own versioning and tests.

## 4. Acceptance checks

The dependency-free suite and Catch2 suite cover:

1. Negative chunk boundaries at `-1`, `-16` and `-17`.
2. Bottom and top world sections and rejection immediately outside the vertical range.
3. All 4096 local indices round-trip through XYZ coordinates.
4. Horizontal conversion at signed 64-bit minimum and maximum.
5. Identical task tuples produce identical seeds.
6. Changes to each task identity field alter the derived seed in regression examples.
7. A known SplitMix64 reference output, bounded range validity, zero-bound rejection and `[0,1)` unit samples.

## 5. Limits and next work

These are addressing and random-seed primitives only. The next world-data increment should add immutable generation inputs, cancellable job scheduling and generated-terrain hash baselines. Palette compaction and a canonical palette-independent column fingerprint are now implemented in the 0.4.0 world-data increment. Column ownership and atomic stage invalidation are implemented. Noise graphs, biomes, caves, aquifers, ores and structures remain unimplemented. The native Vulkan shell also remains unimplemented pending a Vulkan 1.3 SDK and physical test devices.
