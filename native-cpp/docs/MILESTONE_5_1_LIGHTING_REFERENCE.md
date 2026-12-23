# Milestone 5.1 — per-section dual-channel lighting reference solver

**Project version:** 0.5.0  
**Scope:** a deterministic, synchronous, allocation-free correctness reference for one 16³ section.
**Not included:** cross-section/chunk propagation, incremental source removal/reseed, worker queues, per-tick scheduling, atmosphere, weather or day/night runtime.

## Data contract

- `LightMaterial` stores `opacity` and `block_emission`, each in `[0,15]`. Opacity 0 is transparent; opacity 15 blocks incoming propagation. An emissive opaque cell still seeds its own block-light level.
- `LightChannels` is one byte: sky is the low nibble; block light is the high nibble. Each channel has range `[0,15]`.
- `LightInput::incoming_sky[x + 16*z]` gives the incoming direct sky level for that vertical `(x,z)` column.
- `LightVolume` stores 4096 packed values in canonical index order `x + 16*(z + 16*y)`. Out-of-range `at()` returns zero channels.

## Solve procedure

1. Validate all material opacity/emission values and incoming sky levels. Any value above 15 returns `false` and leaves the caller's output unchanged.
2. Apply direct vertical sky from Y=15 down to Y=0, subtracting the current cell's opacity. Transparent cells preserve the current level; partial opacity attenuates; opacity 15 blocks.
3. Seed block-light levels from each material's emission nibble.
4. Run independent queue-based six-neighbour flood fills over sky and block arrays. Propagation cost is `max(1, neighbour.opacity)`, so every propagated edge decreases the level by at least one and the field is bounded to 15. Stable neighbour order is `+X, -X, +Y, -Y, +Z, -Z`.
5. Pack the two channels into a temporary `LightVolume` and assign output only after both solves succeed. The queue and queued bitmap are fixed-size arrays; the implementation performs no heap allocation.

The maximum number of strict level increases per voxel is bounded by the 4-bit light range. The queue capacity is `4096*16` entries. The solver returns `false` if its defensive capacity bound is exceeded; caller output remains unchanged.

## Mesher integration

`apply_to_snapshot()` maps local `(x,y,z)` to padded snapshot `(x+1,y+1,z+1)` and copies the packed light byte only. It leaves `state_id`, AO/material flags, and every one-cell halo value unchanged. This makes the reference result consumable by the existing greedy mesher without changing canonical block content.

## Verification

The offline and Catch2 tests cover transparent direct skylight, a full opaque ceiling, six-neighbour block emission attenuation, material-opacity attenuation and wall blocking, snapshot interior mapping, invalid-input output preservation, and randomized agreement with an independent priority-queue block-light oracle.

## Deliberate limitations

This is not the production light engine. It recomputes an entire section synchronously and does not exchange boundary queues with adjacent sections/chunks. It cannot incrementally remove an emitter or opacity change; it does not own light revision IDs, scheduling budgets, border transactions or asynchronous cancellation. The next implementation must build revision-stamped boundary propagation, clear-and-reseed or a proven incremental invalidation method, bounded per-tick work queues and persistence/network synchronization.
