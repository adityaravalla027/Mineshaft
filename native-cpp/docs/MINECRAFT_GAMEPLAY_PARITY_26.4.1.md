# Mineshaft gameplay parity audit — Minecraft Java Edition 26.4.1

**Reference freeze:** Minecraft: Java Edition **26.4.1**, released 17 December 2026.  
**Base game drop:** 26.4 “Deep Freeze”, released 8 December 2026.  
**Audit version:** 1.0.0 (baseline definition; not a claim of feature parity).  
**Mineshaft target:** native C++20 single-player first, server-authoritative foundations retained for later multiplayer.  
**Existing browser client:** separate and out of scope for native source changes.

## 1. Reference and legal boundary

The target is Java Edition 26.4.1, not Bedrock Edition and not an unspecified historical version. Mojang's 26.4.1 hotfix notes identify the 17 December release and list fixes for graphics crashes, Realms and world-generation/mob issues. The underlying 26.4 game drop adds the Ice Caves biome, Ice Crystals, Icicles, Brittle Ice, new block sets, Frostbite, Freezing and Ice Balls, among other changes.

Reference sources:

- Mojang, Java Edition 26.4.1: https://www.minecraft.net/en-us/article/minecraft-java-edition-26-4-1
- Mojang, Java Edition 26.4: https://www.minecraft.net/en-us/article/minecraft-java-edition-26-4
- Mojang, Play the Deep Freeze: https://www.minecraft.net/en-us/article/play-deep-freeze
- Gameplay overview (secondary reference): https://minecraft.wiki/w/Gameplay
- Survival mode overview (secondary reference): https://minecraft.wiki/w/Survival_mode

This is a clean-room behavioral compatibility effort. Do not copy Mojang source code, decompile proprietary binaries, extract copyrighted assets, reuse sound/music, copy UI artwork, or reproduce Minecraft branding. Use original code, independently created or appropriately licensed assets, and observable/documented behavior as the specification. Names and mechanics used as compatibility references do not imply affiliation or endorsement.

## 2. What “75–95% parity” means

A percentage is not a visual impression. It is a weighted score over version-pinned, independently testable gameplay domains. Each requirement must have:

1. A stable requirement ID and reference version.
2. Preconditions, player/world action, expected state transition and observable result.
3. A Mineshaft implementation status and source owner.
4. Unit/property/integration/reference-comparison test IDs.
5. A severity rating for mismatch and a reproducible evidence artifact.

A requirement earns full credit only when its behavior is implemented and its conformance tests pass. A partial implementation receives proportional credit only when a measurable subset of behavior is specified and tested. A placeholder, visual mock, untested code path or architecture document earns zero implementation credit. Crashes, save corruption, item loss, exploitably inconsistent authoritative state and deterministic desync are release blockers irrespective of the weighted score.

The weighted score is:

`sum(domain_weight × passed_requirement_weight / domain_requirement_weight)`

The published report must show both the total and every domain subtotal. No Mineshaft parity percentage is asserted in this baseline document: the native project currently has CPU engine primitives, not a complete playable survival loop.

## 3. Weighted gameplay domains

| ID | Domain | Weight | Required behavior at the reference baseline | Current native evidence / gap |
|---|---|---:|---|---|
| G01 | World, dimensions and generation | 15 | Seeded Overworld generation; biome/climate placement; terrain height and density; caves, aquifers, ores, structures, feature order; Nether/End generation and portals; world height/bounds; stable chunk borders | Coordinates, 24-section columns, deterministic task RNG, fixed-point eight-biome surface bootstrap and deterministic bounded oak-tree features in Forest/Plains exist. Canopy writes may cross chunk seams. No volumetric density, caves, aquifers, ore veins, broader structures, Nether, End or portals; feature generation is not yet integrated into streaming/revision-safe asynchronous publication. |
| G02 | Block and fluid state model | 8 | Canonical states/properties; collision/selection/occlusion shapes; hardness, tool requirements, drops, placement support, neighbor updates, water/lava states, source/flow rules, scheduled updates | 16-bit canonical state storage, palette formats and an append-only prototype block registry exist. States 0–7 are frozen; OakLog=8, OakLeaves=9 and CraftingTable=10. Registry metadata drives prototype hardness, drop, placement, render pass, solidity, occlusion and targeting. Full shape catalog, fluid solver, neighbor updates and block tick engine remain open. |
| G03 | Player movement and collision | 9 | Walking, sprinting, crouching, jumping, swimming, climbing, falling, step-up, collision resolution, knockback, ladders, vehicle interaction, camera modes and input repeat semantics | Android vertical slice has first-person movement/look/jump and bounded swept solid-voxel AABB collision with horizontal wall sliding. Step/slope solving, fluids, ladders, knockback, entity collision, streaming and reference movement conformance remain open. |
| G04 | Mining, placement and interaction | 7 | Reach, ray selection, target changes, progress by hardness/tool/effects, harvest gates, durability, drops, placement face/offset, interaction ordering and server validation | Amanatides–Woo voxel DDA, held-input timed mining, block hardness, harvest-tier gating, normal block drops, transactional inventory insertion and seven selected-hotbar pickaxe profiles cover wood, gold, stone, copper, iron, diamond and netherite, with mining-level thresholds, speed, persistent durability, breakage and a hotbar wear bar. Reach parity, recipe progression, full placement arbitration and server validation remain open. |
| G05 | Health, hunger and survival | 7 | Health, absorption, hunger/saturation, exhaustion, regeneration, starvation, damage sources, armor, shields, fall/lava/fire/drowning/freezing, death and respawn | Deterministic 20 TPS health/food/saturation/exhaustion/difficulty state, regeneration/starvation, fall damage, death and respawn are implemented. Food sources/items, absorption, armor/shields, fire/lava/drowning/freezing and other environmental damage sources remain open. |
| G06 | Items, inventory and equipment | 7 | Stack sizes, inventory constraints, hotbar, equipment slots, armor, offhand, item components, durability, pickup/merge, drops, containers and persistence | Nine-slot inventory, 64-item ordinary stack limit, non-stackable seven-material pickaxes, per-tool durability/wear/breakage and save-v8 inventory/session persistence are implemented in source. Oak log/plank/stick/crafting-table item IDs are registered separately from block-state IDs, with explicit conversions and a v7 state-registry boundary. A 2×2/3×3 crafting session and Android overlay are implemented in source but not device-verified. Full item components, equipment, armor, offhand, item entities, pickup merging and containers remain open. |
| G07 | Crafting and progression | 6 | 2×2 and 3×3 crafting; recipes; furnace/smoker/blast furnace; fuel; smelting; stonecutter; anvil; enchanting; brewing; loot; advancements and game modes | M6.8 implements deterministic core recipes for log→planks, planks→sticks, crafting table, wooden pickaxe and stone pickaxe. M6.9 adds Forest/Plains oak log sources, placeable CraftingTable blocks and a visible in-range station gate for the 3×3 core grid. No Android crafting screen or touch inventory-to-grid transfer, recipe unlocks, remainders, full shapeless registry, furnace/smelting, fuel, stonecutter, anvil, enchanting, brewing or progression UI yet. |
| G08 | Entities, mobs and combat | 10 | Entity lifecycle, spawning/despawning, pathfinding, perception, behavior, melee/ranged attacks, projectiles, armor/iframes, drops, breeding, taming, villagers/trades, boss encounters | Generic scheduler exists but no ECS, mob AI, combat, entity persistence or boss progression. |
| G09 | Lighting, time and environment | 6 | Sky/block light across chunk and section borders; source add/remove; propagation/reseed; day/night; weather; rain/snow; temperature; fog; environmental status | Per-section dual-channel reference lighting exists; cross-chunk incremental propagation, time, weather and environment runtime are absent. |
| G10 | Redstone and block simulation | 7 | Power levels, dust connectivity, repeaters/comparators, observers, pistons, rails, scheduled/random ticks, block entities, neighbor update order and deterministic contraptions | Not implemented in native. This domain is mandatory for a strong 90–95% score. |
| G11 | Structures, loot and world progression | 5 | Villages, caves, strongholds, dungeons, monuments, mansions, ancient cities, trial chambers, bastions, fortresses, End cities, loot tables, boss prerequisites | Not implemented in native. |
| G12 | Rendering and visual feedback | 5 | Chunk rendering, materials, texture animation, transparency, fluids, particles, shadows, fog, culling, camera, weather visuals, entity animation, block breaking overlay | Android GLES3 client renders the bounded voxel window with CPU greedy-meshed geometry and first-person camera; a hotbar durability bar is implemented in source. Fluid transparency, particles, shadows, fog/weather/entity animation, full block-crack overlay, Vulkan backend and real-device visual validation remain open. |
| G13 | Audio, UI and accessibility | 3 | Original sound behavior mapping, spatial attenuation, music states, inventory/HUD/menus, subtitles, input remapping, scaling, accessibility and language support | Basic touch controls, nine-slot hotbar, health/food indicators, mining feedback and a pickaxe durability bar exist in the Android client source. Audio, full inventory/menu screens, subtitles, rebinding, accessibility/localization and real-device UI validation remain open. Use original or licensed audio/art. |
| G14 | Save/load and world integrity | 2 | Durable region/chunk saves, crash recovery, schema migration, corruption detection, atomic writes, backup and deterministic state restore | Region codec v2 and the M7.1 file-store primitive provide bounded atomic region saves, validation and backup recovery; the Android player/world-edit snapshot is CRC32C-protected and save-v8 persists inventory durability, the expanded block-state IDs and the crafting-session grid while accepting v1–v7 migration; save-v1–v6 are constrained to block states 0–7 and v7–v8 accept IDs through 10. Android save-v8 runtime migration remains unverified. A complete world-level multi-region commit, entity/block-entity serializers, chained data fixers, compression and crash-kill/target-filesystem tests remain open. |
| G15 | Multiplayer and authoritative protocol | 3 | Login/session, authentication boundary, packet validation, chunks, entity replication, inventory/actions, prediction/reconciliation, server authority and versioning | 24-byte packet header ABI exists; transport, server, replication and protocol conformance are absent. |

Total: **100 points**.

## 4. Acceptance bands

### 75–80%: credible survival sandbox parity

The score must be earned across the weighted domains, not concentrated in terrain/rendering. Minimum hard gates:

- A complete, playable single-player survival loop with deterministic world seed, terrain/biomes/caves/ores/structures, mining, placing, inventory, crafting, tools, food, health/hunger, death/respawn and durable saves.
- A meaningful subset of common passive, neutral and hostile mobs with stable spawning, navigation, combat and drops.
- Overworld, Nether and End traversal/progression, including the Ender Dragon encounter.
- Fluids, basic block ticks, redstone primitives and the common building interactions.
- All critical save/reload, boundary, negative-coordinate, long-session and corruption tests green.
- No placeholder-only domain counted toward the score.

### 90–95%: high-fidelity modern Java survival sandbox

In addition to the 75–80% gate:

- Broad block/item/state coverage, structures, biomes, mobs, recipes, enchanting, brewing, villager trades, effects and progression.
- Tick-order-sensitive mechanics, advanced redstone components, fluid edge cases, mob equipment/behavior, projectile/combat interactions and block entities.
- Behaviorally accurate worldgen baselines and regression seeds, including the 26.4 Deep Freeze additions.
- Cross-chunk lighting and environment propagation; rendering parity validated on real hardware; stable save migrations and multiplayer correctness if advertised.
- Differential scenario suite against reference Java Edition, with documented known deviations and no severe gameplay exploit/corruption defects.

A 95% claim is not allowed while any major weighted domain is a placeholder. 100% exact parity is not the target; non-identical implementation and original assets are required.

## 5. Required reference scenario suite

Create seed-pinned, version-pinned scenarios and compare world/player/entity state at fixed ticks. Initial suite groups:

- Worldgen: positive/negative chunk coordinates, biome borders, sea level, vertical bounds, cave entrances, ores, structure spacing, dimension transition and generated-world hash samples.
- Blocks: all six placement faces, unsupported blocks, fluid adjacency, hardness/tool harvest matrix, drops, block updates and chunk-border edits.
- Movement: 30/60/144 render Hz with the same 20 Hz simulation, diagonals, sprint, crouch, jump, step-up, edge collision, fluid, ladders, knockback and world bounds.
- Survival: hunger exhaustion, regeneration, drowning, fire, lava, fall damage, freezing, armor, death and respawn.
- Items: stack/merge/split, inventory full, hotbar swap, durability, offhand, container transfer and save/reload.
- Mobs: spawn caps/conditions, target acquisition, navigation around obstacles, melee range, projectile collision, knockback, despawn and drops.
- Simulation: water/lava source and flow, scheduled/random ticks, redstone dust/torch/repeater/comparator/observer/piston ordering.
- Modern Deep Freeze: cold-biome ice-cave generation; packed ice/calcite composition; icicles; Ice Crystals; Brittle Ice crack/break rules; Frostbite melee/ranged selection; Ice Ball knockback/damage; Freezing and leather/fire protection; underwater Frostbite conversion.
- Persistence: save/reload golden worlds, primary corruption, backup recovery, interrupted writes at every commit stage, disk-full and permission errors, schema migration and stale save generation.
- Rendering/audio/UI: screenshots/captures and measurable frame-time/latency budgets on named test hardware; no visual-only score without gameplay tests.

Reference scenario results must be recorded as machine-readable expected/actual diffs, with tolerated numeric ranges explicitly stated. Never relax an assertion merely to increase the parity score.

## 6. Performance and correctness gates

- Authoritative simulation: 20 Hz fixed tick; rendering independent at 60 FPS minimum target on the nominated baseline machine. Record p50/p95/p99 frame time and tick overrun, not average FPS alone.
- Chunk streaming: bounded work queues, starvation-free priority policy, backpressure and cancellation of stale revisions.
- Storage: bounded file size and allocation; checksum verification before publication; same-directory atomic replacement; previous valid save recovery; no unvalidated partial state becomes live.
- Determinism: pin generator, RNG, feature ordering and serialization versions; test golden seeds on GCC and Clang; document any cross-architecture tolerance.
- Multiplayer: no client-authoritative inventory, damage or block changes; every action is range/state validated by the server.
- Security: validate all file/network/mod inputs at boundaries; cap lengths, counts, nesting, memory, job queues and decompression ratios.

## 7. Current audit conclusion

Mineshaft Native 0.9.0 carries forward the tested 0.8.0 CPU voxel-engine foundation and adds durable region-file operations. It is still not a playable survival game, and the persistence work does not materially raise gameplay parity. The measured parity score remains **not yet rated** until the requirement catalogue and reference scenario harness exist and run against a playable native build.


## 8. Native implementation status addendum — 21 December 2026

The domain table above is the original baseline catalogue; its “current native evidence / gap” column is historical and must not be read as the latest code inventory. The following verified implementation state supersedes those historical gap statements where they conflict:

- G02/G04/G06: canonical block-state storage, a small six-block hardness/harvest profile, timed mining, nine-slot inventory, 64-item stack cap and the v0.17.0 block-specific drop rules are implemented. Cobblestone and snowball are inventory-only IDs and are not placeable in the current block set. Registered tool items, durability, complete block properties, fluids and a full registry remain absent.
- G03: fixed-tick player movement, jump/sprint input and bounded swept voxel AABB collision are implemented in the current native source. Step-up, crouch, swimming, ladders, fluid movement and entity collision remain absent.
- G05: a bounded health/food/saturation/exhaustion/difficulty state machine, regeneration, starvation, fall damage and respawn are implemented. Armor, absorption, full hazard sources and food acquisition remain absent.
- G01/G08/G09/G10/G11/G12/G13/G14/G15 retain the major gaps stated in the baseline catalogue: complete volumetric world generation and dimensions, entities/AI/combat, cross-chunk lighting/environment, redstone/block simulation, structures/progression, production rendering, complete audio/UI, full world snapshot integration and multiplayer are not complete.

The v0.17.0 offline runner has 233 checks passing in GCC Debug, GCC Release and GCC ASan/UBSan. This is implementation evidence, not a parity score. Clang, Catch2, Android device execution and reference-comparison scenarios remain separate gates. The total gameplay parity percentage remains **not rated**.
