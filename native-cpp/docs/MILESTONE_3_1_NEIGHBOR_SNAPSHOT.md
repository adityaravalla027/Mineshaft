# Milestone 3.1 — Revision-stamped 18³ neighbourhood snapshots

**Project version:** 0.6.0  
**Status:** Implemented CPU-side snapshot capture and regression tests  
**Renderer status:** No Vulkan mesh upload or GPU publication is included in this milestone.

## Purpose

A greedy mesher must see a coherent view of the center section and every block adjacent to its six faces, edges and corners. A center-only copy creates false boundary faces; a six-face-only copy misses diagonal corner cells needed by corner AO and future ambient material sampling. This milestone creates the full 18×18×18 mesh input from a 3×3 neighbourhood of 16×384×16 columns.

## Public contract

Files:

- `include/mineshaft/world/neighborhood_snapshot.hpp`
- `src/world/neighborhood_snapshot.cpp`
- `tests/test_neighborhood_snapshot_catch2.cpp`
- `tests/test_native_offline.cpp`

`ChunkNeighborhoodView` contains nine non-owning `ChunkColumn const*` values in row-major Z-then-X order. Index is `(dz + 1) * 3 + (dx + 1)`, where `dx,dz ∈ [-1,+1]`. Element 4 is mandatory and is the center column. A null non-center entry means the neighbour is not resident and is treated as air for this snapshot.

`build_chunk_snapshot(view, section_y, output, stamp)` accepts `section_y ∈ [0,23]`. It validates every non-null neighbour's exact expected `ChunkPos`, captures the revisions of all `9×24=216` sub-chunks, builds into temporary storage, captures revisions again, and commits the `ChunkSnapshot18` and `ChunkSnapshotStamp` only if no source revision changed. Every error leaves both caller outputs unchanged.

For snapshot coordinates `sx,sy,sz ∈ [0,17]`:

- Center-local X/Z coordinates are `sx-1` and `sz-1`, covering `[-1,16]`.
- Relative world Y above the bottom of the dimension is `section_y*16 + sy - 1`.
- X/Z `-1` select the west/north neighbour local coordinate 15; X/Z `16` select east/south local coordinate 0.
- Horizontal corner cells use the appropriate diagonal column from the 3×3 view.
- Vertical coordinates are mapped across the 24 sections. Values outside world Y `[-64,319]` are air, so bottom halo Y=-65 and top halo Y=320 are air.
- All block IDs are read in canonical `uint16_t` form through `SubChunk::get()`. Palette representation does not affect the snapshot.

`ChunkSnapshotStamp` records center position, requested section, all nine column pointer identities and 216 section revisions. Its size is ABI-dependent: 960 bytes on 64-bit targets and 920 bytes on the supported 32-bit ARMv7 ABI. `is_chunk_snapshot_current()` rejects any pointer replacement, neighbour load/unload, invalid coordinate, or any section revision change. This is intentionally conservative: an edit in a vertically unrelated section of one of the nine columns may cause a harmless remesh.

## Concurrency and lifetime rules

`SubChunk` reads and revisions are not atomic. The caller must hold a stable world read lock covering all non-null neighbourhood columns for the full duration of `build_chunk_snapshot()`. This prevents data races and ensures before/after revisions describe one consistent immutable source view. Do not run snapshot capture concurrently with direct sub-chunk writes.

After the expensive mesher work, acquire the same neighbourhood read lock, call `is_chunk_snapshot_current()`, and retain that lock until the mesh result is attached/published. If the stamp is stale, discard the result and enqueue a new snapshot/mesh job. The stamp stores non-owning pointers; all columns must remain alive while checking it. Column-streaming code must invalidate queued jobs before destruction and must not reuse an address while an older job can still reference it.

The revision fields are 32-bit counters owned by `SubChunk`; practical wraparound requires over four billion mutations to one section. A future long-lived server build should upgrade them to 64-bit before shipping persistent chunk editors or high-frequency automation.

## Failure behavior

| Error | Trigger | Output behavior |
|---|---|---|
| `MissingCenter` | `view.columns[4] == nullptr` | Snapshot and stamp unchanged |
| `InvalidSection` | section index 24 or greater | Snapshot and stamp unchanged |
| `NeighborCoordinateMismatch` | non-null pointer is not the exact expected adjacent column, or expected coordinate overflows int64 | Snapshot and stamp unchanged |
| `SourceChangedDuringBuild` | before/after section revision arrays differ | Snapshot and stamp unchanged |

The snapshot builder does not allocate dynamically. Its temporary footprint is one 23,360-byte aligned `ChunkSnapshot18` plus one ABI-dependent stamp (960 bytes on 64-bit, 920 bytes on ARMv7) and one 864-byte revision scratch array.

## Regression coverage

- Center voxel and west/east face halo sampling.
- Both vertical section boundaries, including top/bottom world air boundaries.
- Diagonal corner halo sampling.
- Missing-neighbour air behavior and invalidation when the neighbour loads.
- Edit-driven revision invalidation.
- Invalid section, missing center and wrong-neighbour coordinate rejection.
- Output non-mutation on failed build.

## Not implemented here

This is not a chunk streaming manager, a lock-free snapshot publisher, a GPU upload scheduler or a global world lock. It does not implement persistent job cancellation, 64-bit snapshot epochs, snapshot deduplication, mesh arenas, GPU timeline retirement or actual Vulkan synchronization. Those remain separate systems with explicit ownership and lifetime contracts.
