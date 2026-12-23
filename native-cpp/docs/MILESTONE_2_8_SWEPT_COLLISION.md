# Milestone 2.8 — Swept voxel player collision

**Version:** 0.14.0  
**Status:** Implemented locally; remote CI and Android emulator validation pending.

## Objective

Replace destination-only overlap rejection with a bounded swept-AABB query against the authoritative generated voxel window. Prevent the player from tunnelling through solid blocks when frame movement crosses an entire voxel.

## API

`VoxelWorld::sweep_solid_aabb(min_x, min_y, min_z, max_x, max_y, max_z, dx, dy, dz, result)` accepts a finite half-open AABB and a finite movement vector. A successful query returns the allowed displacement and per-axis contact flags in `VoxelSweepResult`. The result also identifies an initial solid overlap.

## Resolution semantics

1. Validate world generation, finite coordinates, positive extents, maximum 16-block extents/displacements, horizontal bounds and vertical world bounds. Invalid requests return `false`; the generated window perimeter acts as a hard collision wall.
2. If the starting AABB intersects an occluding voxel, return `started_overlapping=true` and zero movement.
3. Sweep X, clip to the first contacted solid face, then sweep Z with the X-adjusted box, then sweep Y with the X/Z-adjusted box.
4. Half-open bounds make face touching non-penetrating. Exact contact at the requested endpoint is still reported as a collision so a downward movement can set the grounded state.
5. `MaterialOccludes` defines collision solidity; water and other non-occluding materials do not block this player.

## Android integration

The NativeActivity computes movement with the existing runtime, then applies the sweep result from the previous player AABB. A failed/overlapping query restores the previous player state. Vertical contact stops vertical velocity and marks the player grounded only for downward movement.

## Acceptance tests

- High-speed displacement cannot tunnel through a single solid voxel.
- Horizontal movement clips at a wall while the perpendicular component continues.
- Downward movement stops at the top of a solid voxel and reports contact even when the contact occurs exactly at the end of the requested delta.
- Initial overlap fails closed with zero displacement.
- Non-finite and oversized requests are rejected; the generated-window perimeter clips motion as a hard wall, and an already out-of-window starting AABB fails closed.
- Water remains non-solid.

## Explicit non-goals

This milestone does not deliver step-up/stair climbing, slopes, moving platforms, dynamic-body or entity collision, depenetration, a general-purpose rigid-body solver, automatic chunk streaming, or collision against data outside the loaded 5×5 window. These remain open tasks.

## Local validation result

GCC Debug, GCC Release, GCC ASan/UBSan, Clang Debug and Clang Release all built and passed the 194-check dependency-free suite. The headless smoke executable reports Mineshaft Native 0.14.0. Remote Catch2 runtime, Android APK assembly and Android emulator gameplay remain pending.
