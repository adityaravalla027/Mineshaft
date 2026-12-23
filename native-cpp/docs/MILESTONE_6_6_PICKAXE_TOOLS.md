# M6.6 — Registered pickaxe items and mining-tool selection

**Project version:** 0.18.0  
**Status:** Core inventory/mining integration complete; all five host compiler/sanitizer profiles pass 237/237. Android NDK/device validation remains pending.

## Gameplay contract

The selected hotbar item now determines the mining tool supplied to the timed-mining controller. The existing hand profile remains the fallback for blocks and items that are not pickaxes.

| Item ID | Tool | Tier | Mining speed | Max stack |
|---:|---|---|---:|---:|
| 9 | Wooden pickaxe | Wood | 2.0 | 1 |
| 10 | Stone pickaxe | Stone | 4.0 | 1 |
| 11 | Iron pickaxe | Iron | 6.0 | 1 |
| 12 | Diamond pickaxe | Diamond | 8.0 | 1 |

These IDs are appended after the stable v0.17.0 item IDs 1–8. Existing block/drop IDs are unchanged. The persisted stack format already stores 16-bit item IDs, so save-v4 remains structurally unchanged; restore validation now rejects a tool stack count above one.

## Runtime integration

- Android resolves the current selected hotbar item into a `MiningTool` each frame.
- Pickaxe tier controls harvest eligibility; pickaxe speed controls break progress.
- Selecting a non-pickaxe item uses the existing hand profile.
- Pickaxes are non-stackable and appear with distinct native HUD swatches.
- The sandbox test loadout includes one wooden pickaxe in hotbar slot 7 (zero-based slot 6) so the mining-tier behavior can be exercised immediately.
- Existing block-drop transaction ordering and save-v4 compatibility are preserved.

## Regression coverage

- Stable ID and tier/speed mapping for all four pickaxes.
- Non-pickaxe items resolve to the hand profile.
- Pickaxes occupy separate inventory slots and cannot exceed a stack of one.
- Corrupt restored pickaxe stacks are rejected without mutating live inventory.
- Block-placement conversion rejects pickaxe item IDs.
- Offline compiler matrix target: GCC Debug, GCC Release, GCC ASan/UBSan, Clang Debug and Clang Release.

## Explicit limitations

Durability, breaking after repeated use, tool repair, enchantments, tool classes beyond pickaxes, recipes and material-gated crafting are not implemented in M6.6. Tool speeds are a deterministic compatibility subset, not a complete vanilla mining-speed formula. The current sandbox loadout is a testing convenience, not a survival-mode starting inventory. Android APK/emulator and physical-device evidence are separate release gates.
