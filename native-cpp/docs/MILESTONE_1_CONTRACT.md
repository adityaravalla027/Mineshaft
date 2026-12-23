# Milestone 1 — Core Engine Loop, Palette Sub-Chunks, Binary Mesher and DDA

## Goal
A compiler-tested, dependency-light C++20 foundation that proves the canonical block-state representation, palette promotion, immutable 18³ meshing input, 64-bit greedy mask mesher, deterministic fixed-step clock and Amanatides–Woo raycast. It does not claim to be a playable game or a Vulkan renderer.

## Module interfaces

### `core/types.hpp`
- `BlockStateId = uint16_t`, `Tick = uint64_t`, `DimensionId = uint16_t`.
- `BlockState` is a 2-byte canonical state ID.
- `Vec3d` is three doubles (24 bytes); `Vec3f` is three floats (12 bytes); `Aabb` is two `Vec3d` (48 bytes).

### `world/subchunk.hpp`
- `SubChunkPool::allocate(bytes)` returns 64-byte-aligned pooled payload memory; `deallocate` matches exact size/alignment.
- `SubChunk(SubChunkPool&, initial_state=0)` creates uniform 0-bit storage.
- `get(index)` is valid for indices `[0,4095]`; invalid index returns air.
- `set(index, state)` returns false for invalid/no-op; otherwise preserves every other voxel, promotes representation when capacity is exceeded and increments revision exactly once.
- Modes: 0, 4, 8, 16 bits. No palette mode may lose IDs or silently wrap.
- A SubChunk is single-writer; access is synchronized by the owning chunk/job system, not internal atomics.
- Native handle ABI: exactly 64 bytes and 64-byte aligned. Payload allocation bytes: 0 / 2,112 / 4,608 / 8,192 for the four modes (the last column excludes 64-byte handle).

### `world/greedy_mesher.hpp`
- Input: immutable `ChunkSnapshot18`, exactly 18³ `VoxelCell` values with centre interior at coordinates 1…16.
- Material registry: direct-indexed `span<const BlockMaterial>`; entry 0 is air.
- Output: three `MeshData` collections keyed by Opaque, Cutout and Translucent.
- Face merge equality: canonical state ID, face texture layer, render pass, packed light, AO and flags.
- Output vertices are the exact 8-byte PackedVertex ABI. Indices are uint32.
- Neighbour halo is authoritative for all six boundaries. Caller owns snapshot revision checks and stale-result rejection.

### `world/voxel_raycast.hpp`
- Input `RaycastQuery` contains double-precision origin, arbitrary finite non-zero direction, non-negative max distance, context pointer and `noexcept` function pointers for block lookup and target policy.
- Direction is normalized internally.
- Grid-plane negative-direction origin begins in the cell it enters.
- Tied boundary crossings advance all tied axes; X/Y/Z order selects deterministic reported face.
- Output `BlockHit` contains signed 64-bit cell coordinates, canonical state ID, entered face, world hit point and distance.
- Invalid inputs and misses return false; no heap allocation.

### `core/simulation_clock.hpp`
- 20 Hz, 50 ms fixed step; 250 ms accepted wall-frame maximum; 5-step maximum catch-up.
- Callback executes once per authoritative simulation step.
- Result returns steps, alpha, dropped wall seconds and tick number.
- Rendering reads interpolation alpha and never mutates simulation state.

## Acceptance tests

1. Compile-time ABI checks: `sizeof(SubChunk)==64`, `alignof(SubChunk)==64`, `sizeof(BlockState)==2`, `sizeof(PackedVertex)==8`, `sizeof(PacketHeader)==24`, `sizeof(ChunkSnapshot18)==23360`.
2. Uniform 0-bit → 4-bit promotion preserves all original cells.
3. 16 palette entries remain 4-bit; the 17th distinct state promotes to 8-bit.
4. 256 palette entries remain 8-bit; the 257th distinct state promotes to direct 16-bit.
5. Randomized 4,096 writes compared against a reference `array<uint16_t,4096>` after every operation.
6. Single cube yields 6 quads / 24 vertices / 36 indices.
7. Two adjacent same-material blocks yield 6 exterior quads and no internal face.
8. A matching halo neighbour suppresses the boundary face.
9. Material, light or AO difference prevents an invalid merge.
10. DDA axis-aligned, diagonal, negative-direction, exact-plane, zero-component, max-distance and invalid-vector tests.
11. Fixed-step clock partitioning invariance over equivalent elapsed time; catch-up cap after stall.
12. ASan + UBSan; fuzz DDA ray components and sub-chunk mutation sequences.

## Explicitly out of scope for Milestone 1
Vulkan instance/device creation; rendering shaders; GLFW window; worldgen; persistence; multiplayer; fluids; redstone; survival; ECS; audio; scripting. These have named module boundaries in the parent architecture and are not silently stubbed as completed features.


## Latest audit result (20 December 2026)

The offline suite contains 32 deterministic checks. The current local result is 32/32 under GCC Debug, GCC Release, GCC AddressSanitizer + UndefinedBehaviorSanitizer, and Clang Debug. Catch2 v3.8.1 tests are authored but require network-enabled CI to execute. Vulkan rendering is intentionally outside this milestone.
