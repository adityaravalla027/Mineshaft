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
| G01 | World, dimensions and generation | 15 | Seeded Overworld generation; biome/climate placement; terrain height and density; caves, aquifers, ores, structures, feature order; Nether/End generation and portals; world height/bounds; stable chunk borders | Coordinates, 24-section columns, deterministic task RNG and a fixed-point eight-biome surface bootstrap exist. No volumetric density, caves, aquifers, ore veins, structures, Nether, End or portals. |
| G02 | Block and fluid state model | 8 | Canonical states/properties; collision/selection/occlusion shapes; hardness, tool requirements, drops, placement support, neighbor updates, water/lava states, source/flow rules, scheduled updates | 16-bit canonical state storage and palette formats exist. No complete block registry, shape catalog, fluid solver or block tick engine. |
| G03 | Player movement and collision | 9 | Walking, sprinting, crouching, jumping, swimming, climbing, falling, step-up, collision resolution, knockback, ladders, vehicle interaction, camera modes and input repeat semantics | Native DDA targeting exists. Native player controller, swept collision and movement conformance are not implemented. |
| G04 | Mining, placement and interaction | 7 | Reach, ray selection, target changes, progress by hardness/tool/effects, harvest gates, durability, drops, placement face/offset, interaction ordering and server validation | Amanatides–Woo voxel DDA exists. Mining state machine, tool profiles, placement and interaction arbitration are not implemented in native. |
| G05 | Health, hunger and survival | 7 | Health, absorption, hunger/saturation, exhaustion, regeneration, starvation, damage sources, armor, shields, fall/lava/fire/drowning/freezing, death and respawn | No native survival simulation. Fixed 20 Hz clock is a primitive only. |
| G06 | Items, inventory and equipment | 7 | Stack sizes, inventory constraints, hotbar, equipment slots, armor, offhand, item components, durability, pickup/merge, drops, containers and persistence | No native item registry or inventory/equipment model. |
| G07 | Crafting and progression | 6 | 2×2 and 3×3 crafting; recipes; furnace/smoker/blast furnace; fuel; smelting; stonecutter; anvil; enchanting; brewing; loot; advancements and game modes | Not implemented in native. |
| G08 | Entities, mobs and combat | 10 | Entity lifecycle, spawning/despawning, pathfinding, perception, behavior, melee/ranged attacks, projectiles, armor/iframes, drops, breeding, taming, villagers/trades, boss encounters | Generic scheduler exists but no ECS, mob AI, combat, entity persistence or boss progression. |
| G09 | Lighting, time and environment | 6 | Sky/block light across chunk and section borders; source add/remove; propagation/reseed; day/night; weather; rain/snow; temperature; fog; environmental status | Per-section dual-channel reference lighting exists; cross-chunk incremental propagation, time, weather and environment runtime are absent. |
| G10 | Redstone and block simulation | 7 | Power levels, dust connectivity, repeaters/comparators, observers, pistons, rails, scheduled/random ticks, block entities, neighbor update order and deterministic contraptions | Not implemented in native. This domain is mandatory for a strong 90–95% score. |
| G11 | Structures, loot and world progression | 5 | Villages, caves, strongholds, dungeons, monuments, mansions, ancient cities, trial chambers, bastions, fortresses, End cities, loot tables, boss prerequisites | Not implemented in native. |
| G12 | Rendering and visual feedback | 5 | Chunk rendering, materials, texture animation, transparency, fluids, particles, shadows, fog, culling, camera, weather visuals, entity animation, block breaking overlay | CPU greedy mesher, packed vertex and staging-ring primitive exist. No Vulkan renderer or GPU device validation. |
| G13 | Audio, UI and accessibility | 3 | Original sound behavior mapping, spatial attenuation, music states, inventory/HUD/menus, subtitles, input remapping, scaling, accessibility and language support | Not implemented in native. Use original or licensed audio/art. |
| G14 | Save/load and world integrity | 2 | Durable region/chunk saves, crash recovery, schema migration, corruption detection, atomic writes, backup and deterministic state restore | Region codec v2 and the M7.1 file-store primitive provide bounded atomic region saves, validation and backup recovery. Entity/block-entity/world metadata serializers, schema migrations, compression and real crash-kill/target-filesystem tests remain open. |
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