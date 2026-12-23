# Mineshaft Native — authoritative continuation checkpoint

**Checkpoint:** `MSH-2026-12-23-v0.22.1`  
**Updated:** 23 December 2026  
**Stable host-core baseline:** `v0.22.1`  
**Canonical Library root:** `/Projects/Mineshaft-Native/`  
**Local working copy:** `/mnt/data/mineshaft_native_work/project/`  
**Repository target:** `adityaravalla027/Mineshaft`, intended native path `native-cpp/`  
**Remote publication:** NOT DONE. No native branch, remote CI result or APK artifact is claimed.

## Non-negotiable project boundaries

- Mineshaft Native is the primary project: C++20, Android NativeActivity, GLES 3.0.
- The browser JavaScript/Three.js Mineshaft app is separate. Do not modify, merge, redeploy or push it as part of native work.
- Keep source/config/test/docs files individually accessible in Library. ZIP/TAR archives are supplementary snapshots.
- Only genuine PNG screenshots captured from a compiled native APK running on an Android emulator or physical device count as gameplay evidence. Never generate or composite fake gameplay images.
- Do not claim Android build, emulator, device, screenshot, GitHub sync or CI success without direct evidence.

## Verified v0.22.1 project work

- Retains v0.21.0 stable block registry and item/block separation: states 0–7 frozen; OakLog=8, OakLeaves=9, CraftingTable=10.
- Retains deterministic Forest/Plains oak tree generation, cross-chunk canopy writes, negative coordinates and portable block break/place transactions.
- Adds `CraftingSession` with Closed, Player, Station, Recovery and Stashed modes.
- Player mode exposes 2×2; Station mode exposes 3×3; Recovery preserves ingredients when a stale station cannot return them to a full inventory and blocks station-only crafting. Stashed hides the recovery UI while the player returns to the world to free inventory capacity, then can be reopened.
- Inventory↔grid transfers validate candidate inventory and grid states before commit. Recipe preview stays read-only; craft delegates to existing `craft_one` transaction.
- Session snapshot/restore validates mode, dimension, item IDs, stack sizes and all nine slots.
- Android NativeActivity source adds a modal GLES crafting overlay, touch inventory/grid transfers, recipe preview/craft, close/return, station revalidation and modal input isolation. This Android source has NOT been compiled with the real Android NDK or run. A supplemental host syntax-only pass against temporary API declarations is recorded below.
- Save-v8 appends crafting mode, grid dimension and nine item/count/durability tuples. Save-v7 remains the block-state boundary: v1–v6 accept states 0–7; v7–v8 accept states through 10. On load, saved Station mode becomes Recovery until revalidated.

## Host verification status (23 December 2026)

The v0.22.0 core passed all five GCC/Clang profiles. For v0.22.1, the GCC Debug profile was rerun after the Android-only change and passed 3/3 CTest targets. The other four profiles are inherited from the unchanged core baseline and were not rerun in this increment. The current GCC Debug totals are:

| Profile | Baseline | Crafting | World features | CTest |
|---|---:|---:|---:|---:|
| GCC Debug | 246/246 | 84/84 | 56/56 | 3/3 PASS |
| GCC Release | 246/246 | 84/84 | 56/56 | PASS on v0.22.0 core; not rerun for v0.22.1 |
| GCC ASan/UBSan | 246/246 | 84/84 | 56/56 | PASS on v0.22.0 core; not rerun for v0.22.1 |
| Clang Debug | 246/246 | 84/84 | 56/56 | PASS on v0.22.0 core; not rerun for v0.22.1 |
| Clang Release | 246/246 | 84/84 | 56/56 | PASS on v0.22.0 core; not rerun for v0.22.1 |

Headless smoke reports `Mineshaft Native 0.22.1`. SHA-256 manifest verifies 148/148 release-critical files. Catch2 v3 runtime: PENDING (Catch2 unavailable locally; dependency-free runners executed). Android SDK/NDK/Gradle/APK/emulator: NOT RUN. GCC Debug rerun for v0.22.1; other four host profiles were green on the unchanged v0.22.0 core and were not rerun after this Android-only patch. Physical device: NOT RUN. Genuine gameplay screenshots: none. GitHub native source sync/CI: NOT DONE. Gameplay parity: NOT RATED. This remains a limited voxel prototype, not full Minecraft parity or release-ready.

## Verified v0.22.1 increment — Android renderer startup hardening

- `create_display` now routes partial EGL/GLES startup failures through common `destroy_display` cleanup for display init, ES3 config selection, window/context creation and GLES program creation. Handles are reset so a subsequent `APP_CMD_INIT_WINDOW` can retry.
- Matrix indexing and CRC byte conversion warnings removed from the NativeActivity translation unit.
- Project version 0.22.1; Android versionCode 23; save-v8 unchanged.
- Supplemental Clang C++20 syntax-only compile of `android_main.cpp` against temporary minimal Android/EGL/GLES declarations passed with zero warnings. This is not a real NDK compile and does not validate Android headers, ABI or linking.
- GCC Debug host build and all 3/3 CTest targets passed: baseline 246/246, crafting 84/84, world features 56/56. Headless smoke reports 0.22.1.

## Exact next task — Android build and real UI validation

1. Use Android SDK, NDK 27.2.12479018, JDK 21 and Gradle 8.11.1. This source snapshot does not commit Gradle wrapper binaries; first run `cd android && gradle wrapper --gradle-version 8.11.1 --distribution-type bin`, then `./gradlew --no-daemon assembleDebug`. The GitHub workflow generates the wrapper before building.
2. Fix all actual Android compiler/linker errors. Host CMake does not compile `android_main.cpp`; do not assume the UI source is build-correct until NDK build passes.
3. Install on API 35 emulator and verify: player grid opens; table targeting opens station grid; transfer ingredients; preview recipe; craft; output count; close returns ingredients; stale station enters player/recovery; save/force-stop/relaunch restores v8 session safely.
4. Capture real PNGs with `adb exec-out screencap -p` and pair with logs and before/after save checks. No synthetic image evidence.
5. Add emulator automation and Catch2 v3 execution to CI; do not publish branch until exact source tree and checksums are verified.
6. Only after this loop is stable, move to world-generation architecture: immutable per-column generation results, deterministic 3D density/caves/ores, bounded cross-chunk feature ownership, revision-checked publication and streaming. Do not allow worker threads to mutate live chunks.

## Files that must remain synchronized

`CMakeLists.txt`, `CMakePresets.json`, root and Android CMake, Gradle/manifest/version metadata, `README.md`, `android/README.md`, architecture/roadmap/parity/audit/screenshot docs, milestone notes, offline and Catch2 tests, save migration helper, SHA manifest, ZIP/TAR snapshots and this checkpoint. Update checkpoint last.

## Resume protocol

When the user says “continue Mineshaft”, “resume the game”, “continue native”, “go on” or equivalent, read this checkpoint first, inspect actual source/tests and resume at the exact next task above. Do not ask the user to repeat project constraints. The JS app remains untouched.
