# Milestone 2.2 — 24-section chunk columns and generation tickets

**Project version:** 0.4.0  
**Scope:** CPU-side world-column ownership and stale-job-safe generation progress.  
**Not included:** noise graphs, terrain density, biome blending, structure placement, lighting propagation, region persistence or Vulkan runtime.

## 1. Column storage contract

- A horizontal column is addressed by `ChunkPos { int64_t x, int64_t z }`.
- World Y is inclusive `[-64,319]`, exactly 384 block layers.
- A column contains 24 sections. `section_y=0` covers `[-64,-49]`; `section_y=23` covers `[304,319]`.
- Each section is an independently palette-compressed `SubChunk` containing `16*16*16=4096` `BlockStateId` cells.
- Section lookup accepts an 8-bit section index and returns a non-owning pointer, or `nullptr` when index is outside `[0,23]`. The column does not allocate sections lazily; all 24 stable handles are constructed with the column.
- `ChunkColumn` is non-copyable and non-movable. The `SubChunkPool` passed at construction must outlive the column. The pool is an `unsynchronized_pool_resource`; allocate, mutate and destroy columns through the pool's owning thread, or provide a separate pool per worker.
- The section-local linear cell index remains `x + 16*(z + 16*y)`.

## 2. Generation stage state machine

The fixed stage IDs are serialized as `uint8_t` values and must never be renumbered:

| ID | Stage |
|---:|---|
| 0 | Empty |
| 1 | StructureStarts |
| 2 | StructureRefs |
| 3 | Biomes |
| 4 | Noise |
| 5 | Surface |
| 6 | Carvers |
| 7 | Features |
| 8 | InitializeLight |
| 9 | Light |
| 10 | Full |

The progress word is one `std::atomic<uint64_t>`:

| Bits | Width | Meaning |
|---|---:|---|
| 0–7 | 8 | Completed `GenerationStage` ID |
| 8–63 | 56 | Non-zero generation revision |

Packing is `(revision << 8) | stage`. Initial state is revision 1, stage Empty. Revision 0 is reserved as an invalid ticket. The revision maximum is `2^56-1`; invalidation fails rather than wrapping to zero.

`GenerationTicket` is `{ uint64_t revision; GenerationStage completed_stage; }` and is captured with an acquire load. `try_advance(ticket,next)` succeeds only if:

1. the ticket revision is non-zero and matches the current revision;
2. the completed stage is below Full;
3. `next == completed_stage + 1` exactly;
4. compare-exchange still sees the exact packed ticket state.

Successful compare-exchange uses acquire-release semantics; failure uses acquire semantics. The read API uses acquire semantics. The CAS makes duplicate completion attempts for one ticket single-winner and prevents skipped or out-of-order transitions.

`invalidate_generation()` atomically increments revision and resets the stage to Empty. Tickets created before invalidation become stale and cannot advance the new cycle. It returns false only when the 56-bit revision space is exhausted.

## 3. Worker ownership rules

The progress word is a completion/revision guard, not a job scheduler. The per-column scheduler must ensure only one worker owns a given stage's mutable output at a time. Workers build output in private job scratch, check cancellation/revision before publication, publish immutable stage output under the column's stage-ownership contract, and then advance the ticket. Readers must acquire-load the stage before consuming the corresponding published output. Never concurrently mutate a `SubChunk` or share the unsynchronized pool across workers.

On cancellation or world regeneration, the coordinator calls `invalidate_generation()`. A worker that later presents the previous revision fails the CAS and must discard its result. Revision checks are also required for asynchronous mesh, light and save jobs so old work cannot overwrite a newer voxel revision.

## 4. Acceptance checks

The offline and Catch2 suites cover:

1. Signed chunk coordinates and exactly 24 addressable sections.
2. Sections 0 and 23 exist; section 24 returns null.
3. All 24 sections start in uniform 0-bit air representation.
4. The complete 11-state progression accepts only the next stage.
5. A repeated stage transition is rejected.
6. A concurrent duplicate stage completion has exactly one CAS winner.
7. Skipped stages are rejected.
8. Invalidation increments revision, resets Empty and rejects outstanding tickets.
9. A fresh ticket after invalidation can start the next generation cycle.
10. Palette sub-chunk edits remain independent by section index.

## 5. Explicit limitations

This milestone does not yet own a region/chunk map, scheduler, thread pool, generation result payloads, cancellation tokens, immutable generation snapshot types, noise graphs, biomes, terrain, caves, features, light maps, or persistence. The state machine enforces progress order and stale-ticket rejection; it does not replace scheduler-level single-writer ownership or an atomic result-publication design.


## 6. Canonical column-state fingerprint

`hash_column_state(column, dimension)` in `mineshaft/world/stable_hash.hpp` returns a versioned 64-bit FNV-1a fingerprint. It is a deterministic regression/save-integrity helper, not a cryptographic MAC or security boundary.

Hash input is serialized explicitly in little-endian byte order and never depends on C++ object layout:

1. Domain tag bytes `MSHCOL`.
2. `kColumnStateHashVersion` as uint32 (currently 1).
3. Dimension ID as uint16.
4. Signed chunk X and Z bit patterns as uint64 each.
5. Section count as uint32 (24).
6. For section IDs 0 through 23: the section ID as uint8, followed by all 4096 canonical BlockState IDs as uint16 in the section's `x + 16*(z + 16*y)` linear order.

The hash deliberately excludes palette bit width, palette ordering, allocator addresses, `SubChunk` revisions and generation progress. Equivalent canonical voxels therefore hash identically before and after `SubChunk::compact()`. Any state or dimension/position change affects the regression fingerprint. The empty-column golden vector for dimension 0 at chunk `(-2,5)` is `0x15E2AC2BDCC70D16` for hash format version 1. A hash-format change must increment the version and update golden vectors.
