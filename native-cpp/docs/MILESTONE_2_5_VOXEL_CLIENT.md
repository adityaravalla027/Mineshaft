# Milestone 2.5 — Native voxel-world Android client

**Version:** 0.12.0  
**Status:** Implemented as a bounded vertical slice; not a complete open-world streaming engine.

## Purpose

Replace the 0.11.0 Android terrain-heightfield prototype with geometry generated from the native block/column model, and make block edits persist across process restarts. The browser/Three.js application remains a separate, untouched project.

## Runtime layout

- `VoxelWorld` owns a 5×5 set of `ChunkColumn` objects around a fixed center chunk.
- Each generated column advances through the existing ordered bootstrap stages and deterministic climate/biome/noise/surface sampler.
- The inner 3×3 columns are meshed. A full 18×18×18 `ChunkSnapshot18` is captured for each rendered column so face, edge and corner neighbour data are available to the greedy mesher.
- Material IDs map to a compact eight-entry table. The CPU mesher emits opaque/cutout/translucent ranges; the current GLES client currently draws the emitted vertex list in one opaque pass.
- A DDA raycast uses the world block-lookup callback and selects a target up to six blocks away.

## Player interaction

- Left half: relative touch-pad movement.
- Right half: camera look.
- Short tap in lower-right: jump.
- Short tap on the right half: remove the targeted block.
- Long press on the right half: place a dirt block against the face entered by the ray, provided the target does not overlap the coarse player AABB.
- Rebuilding and reuploading the bounded mesh follows a successful edit.

## Persistence contract

The version-2 text payload stores magic/version, seed, player pose, edit count and `(x,y,z,state)` edits. CRC32C protects the complete payload. Reads reject malformed/oversized payloads, non-finite pose, out-of-world Y, unsupported state IDs and more than 8,192 edits. Version 1 pose-only saves remain readable. Writes use a same-directory temporary file followed by rename. Save occurs on lifecycle pause/stop, process exit and a 15-second autosave interval. This Android save is independent of the still-incomplete M7 world-manifest/region transaction.

## Verification

- Dependency-free native offline suite: 169/169 checks pass in GCC Debug and Release profiles.
- Voxel tests cover deterministic generation/mesh output, finite vertices, DDA target hit, invalid edit rejection and edit restoration.
- Android CI must compile the NativeActivity source, package ARM64 and ARMv7 shared libraries, verify the APK signature/application ID and run the emulator install/interaction/save-restore job before a release is declared.
- Physical-device touch calibration, long-run memory/thermal profiling and GPU frame-time profiling are not covered by emulator CI.

## Explicit non-goals of this increment

No automatic chunk streaming/recentering, bounded worker publication into visible chunks, swept collision, jumping against edited voxel surfaces, water alpha blending, 3D cave/carver/feature generation, structures, inventory/drops/crafting, survival ticking, block entities, mobs/AI, multiplayer, audio, complete HUD/menu, Vulkan backend or production certification is claimed. Those are subsequent milestones.
