# M6.8 — deterministic crafting core

**Version:** 0.20.0  
**Status:** Core recipe model, transaction semantics, tests and Android item-ID/save compatibility integrated. Android crafting UI and natural ingredient acquisition are not implemented.

## Implemented contract

- `CraftingGrid` provides a player 2×2 grid or crafting-table 3×3 grid, fixed-size storage, bounds-checked slot assignment, validated restore and all-or-nothing input consumption.
- `RecipeBook` has a deterministic compile-time recipe table. Shaped patterns are matched exactly, may be translated inside the active grid, and can opt into horizontal mirroring. Every non-pattern slot must be empty.
- Initial recipe set: 1 Oak Log→4 Oak Planks; 2 vertically aligned Oak Planks→4 Sticks; a 2×2 square of Oak Planks→1 Crafting Table; 3 Oak Planks plus 2 vertical Sticks in a 3×3 grid→1 Wooden Pickaxe; 3 Cobblestone plus 2 vertical Sticks→1 Stone Pickaxe.
- Recipe preview is read-only and returns the output stack and exact per-slot consumption vector. Crafted pickaxes receive their registered maximum durability.
- `craft_one` reserves the entire output stack in inventory before removing ingredients. A full inventory leaves the grid untouched; an unexpected failed consume rolls back the output.
- `OakLog`, `OakPlanks`, `Stick` and `CraftingTable` are appended as item IDs 16–19; earlier item IDs remain unchanged. Ordinary stack limits remain 64; pickaxes remain non-stackable.
- Android save format advances to v6. Its field layout remains v5-compatible, but the version boundary prevents older clients from misinterpreting the newly registered item IDs. Readers continue to accept versions 1–5.

## Verification

Five local host profiles pass: GCC Debug, GCC Release, GCC ASan/UBSan, Clang Debug and Clang Release. The dependency-free baseline runner passes 246/246 checks; the separate crafting runner passes 44/44 checks in each profile. Headless startup reports `Mineshaft Native 0.20.0`. Catch2 v3 recipe and transaction cases are added but Catch2 is not installed in the local environment, so those Catch2 cases remain a CI gate. Android NDK/APK/emulator verification is also still pending.

## Explicit gaps

This milestone does not add a crafting screen, inventory↔grid touch transfer, natural tree/log generation, log block breaking/drops, table placement or interaction, recipe unlock progression, container remainders, multi-input shapeless recipes, furnace/smoker/blast-furnace fuel and smelting, stonecutter, anvil, enchanting or brewing. The grid can be exercised through the native core API and tests; it is not yet a user-accessible Android gameplay screen. It therefore earns only partial crafting-domain credit and does not establish Minecraft parity.
