# Mineshaft Native Android client

This is a separate Android-native C++ application. It does not package the browser app or use a WebView. Android `NativeActivity` drives the C++20 runtime, EGL and OpenGL ES 3.0 renderer.

## Current playable slice source (0.22.1)

- Native Android `NativeActivity`, C++20 and OpenGL ES 3.0.
- Deterministic 5×5 chunk-column generation using the native climate/biome/surface pipeline.
- Inner 3×3 render window meshed through 18³ padded neighbour snapshots and the CPU greedy mesher.
- First-person camera, touch movement (left half), camera look (right half), and jump (short tap in lower-right).
- Short tap on the right half mines the targeted block into inventory; long press places the selected hotbar item on the entered face, subject to a player-overlap check. Tap the nine-slot bottom hotbar strip to change the selected item.
- Swept solid-voxel player collision resolves X, then Z, then Y; it prevents high-speed tunnelling through solid blocks and supports horizontal wall sliding. Starting overlap and invalid sweep requests fail closed. Step-up and slope handling are not implemented.
- CRC32C-protected local save version 8 stores player/world seed, up to 8,192 block edits, nine inventory stacks, selected slot, survival state, per-tool durability and the active crafting-session mode/grid. Versions 1–7 remain readable; versions 1–6 are restricted to the original eight block states, while v7–v8 accept appended OakLog/OakLeaves/CraftingTable states. Writes use a same-directory temporary file and atomic replacement.
- Selected hotbar pickaxe drives mining level and speed for all seven materials: wood 2.0, gold 12.0, stone 4.0, copper 5.0, iron 6.0, diamond 8.0 and netherite 9.0. Pickaxes are non-stackable and have material-specific durability; successful block-break commits wear the selected tool, zero durability breaks it, and the hotbar displays remaining durability. Save-v6 persists the same player/inventory/survival layout with the new item-ID registry, reads v1–v5, and upgrades legacy pickaxes to full durability.
- Explicit block registry: stable states 0–7 remain unchanged; OakLog=8, OakLeaves=9 and CraftingTable=10 are append-only. Item IDs use a separate registry and explicit conversions.
- Deterministic oak trees are generated in eligible Forest and Plains chunks; trunk and canopy writes are bounded and may cross chunk seams.
- Core-owned mining and placement transactions validate the expected target, reserve inventory drops and roll back on failed world edits. A placed crafting-table block, visible raycast target and interaction reach are required before the 3×3 crafting grid is made available.
- Native GLES shaders and geometry; no HTML, JavaScript, browser or WebView runtime is included.

## Build

Requirements: Android SDK, NDK 27.2.12479018, CMake 3.31.6, JDK 21 and Gradle 8.11.1.

```bash
cd android
gradle wrapper --gradle-version 8.11.1 --distribution-type bin
./gradlew --no-daemon assembleDebug
```

APK output: `android/app/build/outputs/apk/debug/app-debug.apk`. The GitHub Actions Android workflow builds the ARM64 and ARMv7 libraries, verifies the package and signature, and installs the APK on an API 35 emulator for the smoke workflow. Physical-device certification is separate.

## Known scope boundary

This is a playable native voxel vertical slice, not completion of the full commercial game. The generated/rendered world is a fixed 5×5/3×3 window; automatic camera-centred chunk streaming/recycling is not implemented. Movement now uses bounded axis-separated swept-AABB collision against edited solid voxel shapes. Step-up/slope handling, entity collision and automatic world streaming remain open. Water is currently rendered in the opaque pass. 3D caves/aquifers/ores/structures, full block-state/property catalog, stack-aware crafting controls and Android device verification; natural oak resource acquisition is now present but broader tree types and world generation are incomplete; the 2×2/3×3 crafting overlay is implemented in source but still needs Android build/device verification; cross-chunk incremental lighting, entities/AI, networking, audio, complete HUD/menu/accessibility, Vulkan rendering, browser-save migration and physical-device performance certification remain open. The world manifest codec remains metadata only and is not yet the complete multi-file world-save transaction.


The v0.15.0 survival layer introduced health, food, saturation, exhaustion, difficulty and tick timers in save-v4; v0.19.0 extends this to save-v5 durability, v0.20.0 advances the item-registry compatibility boundary to save-v6, v0.21.0 advances block-state compatibility to save-v7, and v0.22.0 appends the crafting-session payload in save-v8. Each version retains all earlier readers. v0.16.0 adds held-input timed mining with block hardness and harvest-tier checks. v0.17.0 adds block-specific drops (stone→cobblestone, grass→dirt, snow block→four snowballs) and exact inventory rollback if block removal fails. Android APK assembly and device/emulator behavior are not yet verified for this increment.


## Crafting model and UI boundary (0.22.1)

The native core has a deterministic recipe API and a `CraftingSession` state machine for the 2×2 player grid and 3×3 crafting-table grid. The Android NativeActivity source now includes a modal crafting overlay with inventory selection, one-item inventory/grid transfer, live recipe preview, craft action and close/return handling. A placed table must remain the visible DDA target within reach for Station mode. If the station becomes stale and inventory cannot accept the ingredients, Recovery mode preserves the grid. Stashed mode lets the player return to the world and reopen the recovery grid after freeing inventory capacity. Save-v8 persists the session. The UI source remains unverified until an Android SDK/NDK build and emulator run succeed.


## v0.21.0 block registry and save compatibility (retained)

The registry is the authoritative source for block names, hardness, required tool tier, drops, placeable item, material layers, render pass, collision, occlusion and targetability. Existing block-state IDs 0–7 are immutable; OakLog, OakLeaves and CraftingTable use 8, 9 and 10. `ItemId` and `BlockStateId` are separate types with explicit lookup functions. Save-v7 accepts the expanded block-state range, while reading v1–v6 with their legacy state range. The Android APK/emulator and physical-device gates remain pending; no authentic runtime screenshot is claimed.


## v0.22.1 Android startup hardening (crafting overlay and save-v8 retained)

The Android source now owns a `CraftingSession`. Tap the top-right craft control to open the 2×2 player grid; when a CraftingTable block is the current visible DDA target within reach, it opens the 3×3 station grid. Tap an inventory slot, then a grid slot, to move one item. In Recovery mode, transfers move the full selected stack to make recovery practical. Tap a filled grid slot without an inventory selection to return one item (or the full stack in Recovery mode). The output panel previews the matched recipe; tap it to craft. Close returns all grid contents to inventory. A stale station returns ingredients to player mode; if the inventory is full, Recovery mode preserves them. While the modal is open, world movement/mining/placement are paused. Save-v8 persists the session grid. This behavior is currently source-only pending an Android SDK/NDK build and API 35 emulator validation.


### v0.22.1 renderer startup failure handling

The Android client now releases partially initialized EGL/GLES resources when display initialization, EGL config selection, window/context creation, or shader-program creation fails. This leaves the display state reset so a later `APP_CMD_INIT_WINDOW` can retry instead of entering the render loop with an invalid or incomplete renderer. Matrix indexing and CRC byte conversion warnings were also removed from the NativeActivity translation unit. A host Clang syntax-only pass against temporary API declarations is supplemental source validation; it is not a substitute for the pinned Android NDK/Gradle build or emulator run.
