# M6.10 — Player-facing crafting session and native overlay

**Version:** 0.22.0  
**Date:** 23 December 2026  
**Status:** Host-core verified; Android NativeActivity source implemented but not built or device-verified.

## Scope

Connect the v0.20 deterministic recipe core and v0.21 block registry to an actual player interaction loop without allowing ingredients to disappear or duplicate.

## Core implementation

- `CraftingSession` owns `Closed`, `Player`, `Station`, `Recovery` and `Stashed` modes.
- Player mode uses a 2×2 grid; station mode uses a 3×3 grid.
- Inventory-to-grid and grid-to-inventory moves construct candidate inventory and grid states, validate both, and only then commit.
- `RecipeBook::match` remains the single read-only preview path; `CraftingSession::craft` delegates to `craft_one` so ingredient consumption and output reservation are not duplicated in the UI.
- A station is valid only while the actual CraftingTable block is the visible DDA target within the interaction reach.
- If a station becomes stale, the session returns ingredients and switches to player mode. If inventory cannot accept all contents, station mode is exited into Recovery; the grid remains intact and station-only crafting is disabled. If the inventory is still full, Stashed mode hides the recovery UI while gameplay resumes, and save-v8 preserves the grid until the player reopens it after freeing space.
- Session snapshots validate mode, grid dimension, item IDs, stack counts and all nine slot states.

## Android NativeActivity source

- Added a modal GLES crafting overlay.
- A top-right touch control opens the player grid, or the station grid when a placed crafting table is currently targeted.
- Tap an inventory slot, then a grid slot, to move one item. Tap a filled grid slot without a selected inventory slot to return one item.
- The output panel shows a read-only recipe preview; tapping it executes one craft.
- Close returns grid contents to inventory. If the inventory is full in Recovery mode, the UI can be stashed so gameplay resumes while the grid contents remain persisted; the player can reopen it after freeing space.
- While the modal is open, world movement, mining and placement are paused and touch input is consumed by the UI.
- Station target/reach is revalidated each frame. A stale station transitions to player mode or Recovery.

This is source-level implementation only. The environment has no Android SDK/NDK, Gradle runtime or emulator. No APK, runtime screenshot or device interaction is claimed.

## Save-v8

Save-v8 appends the crafting mode, grid dimension and nine item/count/durability tuples to the existing CRC32C-protected save payload. Save-v7 remains the block-state compatibility boundary: versions 1–6 accept state IDs 0–7; versions 7–8 accept registered IDs 0–10. On loading a saved Station session, the session is restored as Recovery until the station is revalidated; this prevents crafting against a missing block and preserves ingredients.

## Host verification

| Profile | CTest | Direct checks |
|---|---:|---:|
| GCC Debug | 3/3 PASS | 246 baseline + 84 crafting + 56 world features |
| GCC Release | 3/3 PASS | 246 baseline + 84 crafting + 56 world features |
| GCC ASan/UBSan | 3/3 PASS | 246 baseline + 84 crafting + 56 world features; no findings |
| Clang Debug | 3/3 PASS | 246 baseline + 84 crafting + 56 world features |
| Clang Release | 3/3 PASS | 246 baseline + 84 crafting + 56 world features |

Catch2 v3 runtime is pending; Catch2 test source includes session transfer, stale station and snapshot corruption cases. The dependency-free offline crafting runner was executed and reports 84/84.

## Known limitations / next work

- Android source must be compiled with the pinned SDK/NDK/Gradle versions and run on API 35 emulator before UI behavior is considered verified.
- The overlay currently moves one item per tap; stack splitting, drag/drop, shift-click and controller/keyboard navigation are not implemented.
- No item remainders, recipe unlocks, shapeless recipes, furnace/fuel/smelting, container block entities or full player inventory screen.
- Save-v8 parser/writer is source-reviewed but not Android-compiled; add an actual migration/round-trip emulator test.
- No real gameplay screenshot exists for this milestone. Capture only from a running native APK using `adb exec-out screencap -p` and pair it with logs and save checks.
- No GitHub source sync or CI run is claimed.

**Release decision: NOT RELEASE-READY.**
