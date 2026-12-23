# M6.7 — Pickaxe tiers, durability, wear and breakage

**Project version:** 0.19.0  
**Status:** Core inventory logic, timed-mining profiles and Android source integration implemented; GCC Debug/Release/ASan+UBSan and Clang Debug/Release all pass 246/246 checks; Android NDK/emulator execution is pending.

## Scope and Java Edition reference values

The native item registry now covers all seven standard Java Edition pickaxe materials. Each tool has a stable non-stackable item ID, a mining-level tier, a mining-efficiency multiplier and a maximum durability value.

| Pickaxe | Stable item ID | Mining level | Mining speed multiplier | Maximum durability |
|---|---:|---:|---:|---:|
| Wooden | 9 | 0 | 2 | 59 |
| Gold | 13 | 0 | 12 | 32 |
| Stone | 10 | 1 | 4 | 131 |
| Copper | 14 | 1 | 5 | 190 |
| Iron | 11 | 2 | 6 | 250 |
| Diamond | 12 | 3 | 8 | 1,561 |
| Netherite | 15 | 4 | 9 | 2,031 |

Gold shares the wood mining level; copper shares the stone mining level. Their efficiency and durability remain material-specific. Values above are for Java Edition; Bedrock durability differs. Existing item IDs 1–12 are unchanged; gold, copper and netherite append as IDs 13–15.

## Runtime contract

- An `ItemStack` stores `item`, `count` and remaining durability.
- Non-damageable stacks must have durability zero.
- Every registered pickaxe is non-stackable and has one item with durability in `[1, maximum]`.
- Adding a new pickaxe creates it at full durability.
- The selected hotbar pickaxe supplies both its mining level and efficiency to the timed-mining controller.
- A successful block-break transaction damages the selected pickaxe by one point. Failed raycasts, cancelled mining and failed world edits do not consume durability.
- When remaining durability reaches zero, the pickaxe is removed from its hotbar slot and the Android log records the broken tool.
- The hotbar shows a material-coloured durability bar under pickaxes; ordinary stackable items retain the quantity gauge.

The wear transaction occurs only after the world edit commits. Drop insertion still occurs before block removal and is rolled back if the world edit fails. A block may still be broken without producing a drop when its harvest-level requirement is not met; the tool wear is applied only after the block edit itself succeeds.

## Persistence and migration

- Save format v5 serializes each inventory slot as item ID, count and remaining durability under the existing CRC32C-protected payload.
- Readers continue to accept formats v1–v4. Legacy formats without durability fields upgrade valid old pickaxes to full durability.
- v5 restore rejects zero-durability live tools, over-maximum durability, stacked tools, durability on ordinary items, invalid empty slots and out-of-range inventory state without mutating the destination inventory.
- The world save remains an app-local player/world-edit snapshot; this is not yet the complete world-level multi-region transaction described in M7.2b.

## Verification boundaries

The offline and Catch2 sources cover all seven materials, mining profiles, stack constraints, wear, breakage, exact state restoration, old-save migration and corrupt durability rejection. Host CMake tests do not compile the Android NativeActivity translation unit. Android NDK build, emulator save-v5 migration, on-device HUD rendering and real screenshot capture remain explicit CI/device gates.

## Not included

Unbreaking, Mending, Efficiency enchantment, anvil/grindstone repairs, pickaxe crafting recipes, axes/shovels/hoes, item entities and pickup merging are not part of M6.7.

## Reference data

- Minecraft Wiki, [Tiers](https://minecraft.wiki/w/Tiers)
- Minecraft Wiki, [Pickaxe](https://minecraft.wiki/w/Pickaxe)
