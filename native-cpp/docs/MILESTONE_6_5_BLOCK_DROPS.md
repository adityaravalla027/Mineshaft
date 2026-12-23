# M6.5 — Survival block drops and inventory transaction

**Project version:** 0.17.0  
**Status:** Core rules and Android source integration complete; GCC Debug/Release/ASan+UBSan pass. Clang, Catch2, Android NDK/device and remote CI gates remain pending.

## Gameplay contract

Mining completion is not equivalent to copying the block-state ID into inventory. The block drop table is a separate rule and is evaluated only when the mining controller reports a harvestable result. Current mappings:

| Block state | Normal drop | Count |
|---|---|---:|
| Stone (1) | Cobblestone | 1 |
| Dirt (2) | Dirt | 1 |
| Grass block (3) | Dirt | 1 |
| Sand (4) | Sand | 1 |
| Snow block (5) | Snowball | 4 |
| Sandstone (6) | Sandstone | 1 |
| Water (7) / unknown | No drop | 0 |

A block that is broken without meeting its minimum harvest tier yields no item. Silk touch, fortune, tool-specific drop modifiers and random loot are not implemented.

## Inventory and transaction behavior

`ItemId::Cobblestone` and `ItemId::Snowball` are valid inventory items. They cannot be converted into placeable block states because the current block registry does not contain corresponding placement states. Existing item IDs 1–6 remain unchanged, preserving the numeric values already stored by save-v3/v4. The save format does not change because item identifiers are already serialized as 16-bit values and restore validates against the expanded stable ID set.

Android mining now performs this order:

1. Resolve the current target and timed mining completion.
2. Resolve the drop rule using the harvestability result.
3. Add the complete drop count to inventory; if capacity is insufficient, keep the block intact.
4. Commit the block removal.
5. If the world edit fails, remove the exact inserted drop count as rollback.

## Regression coverage

- Correct stone, grass and snow drop mappings.
- No drop for an unharvestable block, water or an unknown block.
- Non-placeable drops cannot be passed to block placement conversion.
- Existing inventory stacking, atomic capacity rejection and restore validation remain covered.
- GCC Debug, GCC Release and GCC ASan/UBSan: 233/233 offline checks each.

## Explicit limitations

No registered tool items, durability, tool categories, pickaxe/shovel/axe recipes, loot tables, item entities, pickup radius, stack merging in the world, containers, silk touch, fortune, enchantments, block entities or device validation. The current block catalogue is still a small prototype set; the drop table must move behind a complete versioned block/item registry before broad content expansion.
