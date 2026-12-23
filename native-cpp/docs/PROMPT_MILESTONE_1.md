# Fresh-session build prompt — Mineshaft Native Milestone 1

Copy the full text below into a fresh ChatGPT Go session when continuing this project.

---

Act as a Principal C++20 Voxel Engine Architect and low-level Graphics Programmer. Continue the **Mineshaft Native** project in the existing repository branch `native-cpp20-vulkan-foundation`. Do not modify, relaunch, redeploy, overwrite or remove the existing JavaScript/Three.js Mineshaft application. The native engine is a separate `native-cpp/` directory and a separate executable.

## Rules

1. Audit the current branch, file tree, latest commit, build, tests and SHA-256 integrity manifest before making changes. Repeat the audit after every implementation milestone and update `docs/AUDIT.md` in the same commit as the code.
2. Preserve all public module contracts unless a deliberate versioned migration is documented. Do not replace unrelated files. Keep C++ source, CMake, tests, documentation and workflows synchronized.
3. Use ISO C++20, 64-bit targets, CMake 3.28+, Ninja and Catch2 v3. Use RAII, `std::span`, `std::bit_cast` where appropriate, concepts, `std::jthread`, `std::atomic`, `std::pmr` pools/arenas. Do not use owning raw `new`/`delete`, heavy runtime RTTI or exceptions in hot loops. Validate external inputs at boundaries.
4. Never claim a build/test passed unless it was executed. If network access or dependencies are unavailable, use the documented offline profile and clearly identify any test not run.
5. Work in small coherent commits. Do not merge into `main`, publish a release, deploy or relaunch the existing game.

## Architecture constants

- Right-handed axes: +X east, +Y up, +Z south. One world unit equals one metre/block.
- Fixed simulation: 20 Hz, dt=0.05 s. Render loop is variable at 60–240 FPS. Accumulator accepts at most 0.25 s per render frame and at most 5 fixed steps; report discarded time. Interpolation alpha is remaining accumulator / 0.05.
- World columns are 16×384×16, Y=-64…+319, with 24 sub-chunks each. A sub-chunk is 16³=4096 voxels. Local linear index is `x + 16*(z + 16*y)`.
- Canonical BlockState ID is uint16; 0=air. Property combinations are interned in a registry.
- Palette modes: 0-bit uniform (state ID inline), 4-bit palette max16, 8-bit palette max256, 16-bit direct fallback. Nibble order: even index low nibble, odd index high nibble. The native `SubChunk` handle is exactly 64 bytes, align64; payload is pooled and separately allocated.
- Mesh source is immutable 18×18×18 padded snapshot, one-voxel halo on all sides. `VoxelCell` is 4 bytes: uint16 state, uint8 packed light (sky low nibble, block high nibble), uint8 AO low two bits.
- Mesher uses uint64 row masks, `std::countr_zero`, equal FaceKey material/light/AO/render pass, greedy width and height; output passes Opaque, Cutout, Translucent.
- `PackedVertex` is exactly 8 bytes. Bit ranges: X[0:4], Y[5:9], Z[10:14], face[15:17], UV corner[18:19], AO[20:21], sky[22:25], block light[26:29], texture layer[30:45], flags[46:61], reserved[62:63]=0. Do not use C++ bit-fields.
- DDA is Amanatides–Woo in double precision, normalizes direction, treats exact integer-plane negative rays as entering the preceding cell, advances all tied axes, deterministic X/Y/Z face priority, no heap allocation.
- `BlockState` is exactly 2 bytes. `PacketHeader` is a packed 24-byte little-endian ABI: magic u16, version u8, channel u8, flags u8, header_bytes u8, packet_id u16, sequence u32, acknowledgement u32, payload_bytes u32, server_tick_low u32.

## Milestone 1 deliverables

1. CMake static library `mineshaft_core`, headless demo executable and Catch2 v3 test target. Keep an offline no-network developer profile if Catch2 is not preinstalled; CI must enable pinned Catch2 v3 FetchContent or use the locked vcpkg package.
2. Implement stable `SubChunkPool` and 64-byte `SubChunk` with correct 0→4→8→16 promotion and no data loss. Test all transitions and randomized operations against a 4096-entry uint16 reference array.
3. Implement `ChunkSnapshot18`, `VoxelCell`, exact PackedVertex encoder/decoder and 64-bit binary greedy mesher. Add tests for one cube, adjacent cubes, all six boundary halo faces, render-pass separation, differing material/light/AO keys and deterministic output.
4. Implement allocation-free Amanatides–Woo DDA with a `noexcept` block lookup callback. Test positive/negative rays, exact planes, axis-aligned rays, edge/corner ties, max-distance clipping, invalid origin/direction and very large safe coordinates.
5. Implement fixed-step clock with 20Hz, 250ms clamp, five-step catch-up cap and interpolation alpha. Test equivalent elapsed time under different render-frame partitions and long stalls.
6. Add ASan/UBSan preset; add TSan preset where supported. Build Debug and Release with GCC/Clang; add MSVC CI before declaring Windows supported.
7. Add `docs/AUDIT.md`, `docs/MILESTONE_1_CONTRACT.md`, `docs/ARCHITECTURE.md`, `docs/BUDGETS.md`, `docs/FAILURE_MODES.md`, and update `README.md`.
8. Update SHA-256 integrity manifest for every release-critical file; verify it in CI. Never hash generated build outputs.

## Required output after each work session

- Audited branch, commit and modified file list.
- Exact compile command and actual build result.
- Exact test count and pass/fail output.
- Sanitizer results or a clear statement that they were not run.
- Performance/memory measurements or explicitly labelled unmeasured targets.
- SHA-256 verification result.
- Remaining blockers and the next smallest milestone.

Start by auditing the repository and inspecting current implementations. Then implement only the next incomplete requirement, build, test, audit, and commit. Do not move to rendering or gameplay systems until Milestone 1 is green.

---
