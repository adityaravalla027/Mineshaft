# M6.9 — block registry, oak trees and crafting-station world integration

**Version:** 0.21.0  
**Status:** Native core implemented and host compiler matrix passed. Android NDK/APK/emulator, Catch2 runtime and remote CI remain pending.

## Registry contract

- `BlockId`/`BlockStateId` is distinct from `ItemId`; item conversion always uses explicit registry lookup.
- Existing states 0–7 remain stable. Appended states: OakLog=8, OakLeaves=9, CraftingTable=10.
- Definitions carry hardness, minimum tool tier, harvest requirement, drop item/count, placeable item, texture layers, render pass, material flags and render/solid/occlusion/target/replaceable/foliage flags.
- Oak leaves render in the cutout pass and are solid for player collision but do not occlude adjacent faces. They have no normal drop in this milestone.

## World feature contract

Oak tree candidates use world seed, signed chunk coordinates and a stable feature salt. Feature selection is deterministic across runs. Trees are restricted to Forest and Plains grass surfaces in this milestone. Trunks and clipped leaf crowns are written across section/chunk boundaries through the generated-world write path and do not pollute the player edit journal. The generator owns candidates in the inner 3×3 generated columns so foliage can extend one block into an adjacent column within the bounded 5×5 world. This does not yet implement the full Java Edition tree set, full feature ordering or streaming-aware feature publication.

## Gameplay transaction contract

`VoxelWorld::break_block` rejects stale or unmineable targets. It inserts the registry drop before the world edit and removes that inserted stack if the edit journal cannot commit. Full inventory leaves the block intact. `place_selected_block` maps the selected item to a registered state, checks target replaceability, consumes the item only after validation and refunds it if the edit fails. A placed crafting-table block and a visible in-range raycast hit are required by the station-open method before a 3×3 crafting grid can be created.

## Save compatibility

Android save-v7 is the registry boundary for new block states. Save-v1 through v6 remain readable and only accept the original state values 0–7; v7 accepts 0–10. The on-disk field layout is unchanged. This prevents older save versions from ambiguously interpreting newly appended world block IDs.

## Verification

- GCC Debug: 3/3 CTest targets passed; 246 baseline, 44 crafting and 56 world-feature checks.
- GCC Release: 3/3 CTest targets passed; same named-check totals.
- GCC ASan/UBSan: 3/3 CTest targets passed; same named-check totals, no sanitizer findings.
- Clang Debug: 3/3 CTest targets passed; same named-check totals.
- Clang Release: 3/3 CTest targets passed; same named-check totals.
- Headless smoke: reports `Mineshaft Native 0.21.0`.
- Catch2 v3, Android build/emulator and physical-device tests: pending.
- Remote native GitHub branch/CI: not synchronized; no remote result claimed.

## Not included

No Android crafting screen, inventory-to-grid touch transfer, recipe unlock UI, multi-type tree/foliage catalog, saplings/growth, natural resource pickup entities, automatic chunk streaming, complete 3D caves/ores/structures, full liquid simulation or full Minecraft gameplay parity.
