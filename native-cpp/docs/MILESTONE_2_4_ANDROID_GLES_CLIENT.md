# M2.4 — Native Android GLES client prototype

**Project version:** 0.11.0  
**Status:** Source implemented; Android NDK build/emulator/device gates pending.

## Scope

This milestone creates a distinct Android-native application from the C++ engine. It does not package or load the existing JavaScript/Three.js browser app. Android launches `android.app.NativeActivity`, the NDK glue pumps lifecycle/input events, EGL creates an ES 3.0 context, and native C++ submits terrain triangles through GLES.

## Runtime path

1. Android `NativeActivity` loads `libmineshaft_android.so` and enters `android_main`.
2. `GameRuntime` constructs the world from a persistent 64-bit seed and uses the canonical deterministic terrain sampler.
3. A bounded 80×80 terrain patch is sampled into a renderer-neutral biome-coloured triangle mesh.
4. EGL/GLES3 uploads that mesh into a vertex buffer and renders from a first-person camera.
5. The touch surface is divided into a left movement pad, right-side camera-look region, and lower-right jump region.
6. The seed and player pose are serialized into an internal save record; CRC32C protects the record, and writes use a sibling temporary file followed by rename.

## Input contract

- Touch and drag on the left 43% of the display to move.
- Drag on the right area to look.
- Tap the lower-right corner to jump.

## Acceptance tests

- Host runtime tests: deterministic same-seed terrain, forward movement, jump impulse, finite generated vertex data and seed preservation.
- Android CI: configure NDK CMake, assemble debug APK, inspect the package and verify the native shared library is present.
- Android emulator CI: install the APK, launch NativeActivity, wait for EGL/GLES initialization and assert the renderer startup log is present.
- Physical-device exit gate (not run here): touch, lifecycle pause/resume, save/restore and a sustained play session on ARM64 hardware.

## Explicit limitations

The initial client renders the native heightfield terrain sampler; it does not yet render editable voxel chunk meshes. Mining/placement, block inventory, swept voxel collision, caves, structures, full chunk streaming, lighting propagation, survival, crafting, entities/AI, multiplayer, audio and complete menus/HUD remain future milestones. No Vulkan renderer or commercial release is claimed.
