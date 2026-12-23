# M2.6 — Native inventory and hotbar

**Version:** 0.13.0  
**Status:** Implemented locally; native Android build and emulator gate pending.

## Scope delivered

- Nine deterministic hotbar slots with a stable item ID mapping for the initial solid terrain blocks.
- Maximum stack size of 64 items.
- Atomic insertion: a request either fits completely or leaves every slot unchanged.
- Deterministic merge-then-empty-slot insertion order and all-or-nothing removal across stacks.
- Selected-slot validation and single-item consumption.
- Mining collects a supported solid block only when inventory has capacity; failed block edits roll back the inventory insertion.
- Placement uses the selected hotbar item and consumes it only when the voxel edit succeeds; failed edits refund the item.
- Android GLES hotbar overlay shows slot frames, selected-slot border, item swatches, stack gauges and a central crosshair.
- Bottom-strip touch input selects one of nine slots; movement, look, mining, placement and jump hit areas remain separate.
- CRC32C save format version 3 stores the nine stacks and selected slot. Version 1 and 2 readers remain supported; old saves receive the deterministic sandbox loadout.
- Dependency-free and Catch2 v3 regression coverage for stack limits, atomic add/remove, selection, item/block mapping and non-mutating restore failure.

## Data contract

`ItemId` values 1–6 intentionally match the first stable terrain block IDs Stone, Dirt, Grass, Sand, Snow and Sandstone. Air and Water are not inventory items in this milestone. This mapping is a versioned persistence contract and must be migrated if runtime registry IDs replace it.

Each slot stores `{item:uint16, count:uint16}`. Empty slots must be exactly `{None, 0}`. Non-empty stacks must use a supported item ID and a count in `[1,64]`. The selected slot is in `[0,8]`. Restore validates the complete candidate before mutating live state.

## Explicit non-goals

This milestone does not implement crafting recipes, equipment durability, item entities/drops as separate world entities, survival health/hunger/food, containers/chests, enchantments, creative/survival mode switching, registry hot reload, or a production-grade settings/menu UI. Water remains non-placeable through the hotbar. These remain subsequent gameplay milestones.

## Acceptance evidence

- Offline suite: 180/180 checks in GCC Debug, GCC Release, GCC ASan/UBSan and Clang Debug.
- Catch2 v3 suite adds inventory-specific tests; CI must pass before APK artifact release.
- Android build must include native inventory code and save-format v3.
- Emulator interaction/save/restore must complete before gameplay smoke is called passed. An APK compilation alone is not proof of working gameplay.
