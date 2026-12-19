# Mineshaft 0.6.26 — Survival Gameplay Parity Audit

**Purpose:** A feature-by-feature comparison against the broad Minecraft Survival gameplay loop. This is a design and QA checklist, not a claim of source-code parity. Mineshaft must use original code, original art, original names and its own world identity.

**Reference baseline:** [Minecraft game overview](https://www.minecraft.net/en-us/about-minecraft), [Minecraft game modes](https://help.minecraft.net/hc/en-us/articles/360058534412-What-are-the-different-game-modes-in-Minecraft), and [Minecraft survival first-night guide](https://www.minecraft.net/en-us/article/how-survive-your-first-night).

## Current implementation assessment

| Gameplay pillar | Mineshaft state | Audit finding / release work |
|---|---|---|
| Procedural world and exploration | Partial | Seeded terrain, caves, four broad biomes and streamed chunks exist. Needs landmarks, more structures, biome-specific resources, points of interest and a reason to explore. |
| Resource gathering and block interaction | Implemented baseline | Voxel ray picking, reach limit, mining, tool profiles, block placement and chunk edits exist. Needs break-stage feedback, tool-specific sounds/particles, fluid interaction and broad block coverage. |
| Crafting and progression | Partial | Hand recipes, crafting-table gating, furnace-gated iron smelting and three tool tiers exist. Needs shaped recipe UX, recipes/book discovery, storage containers, more materials and progression balancing. |
| Survival needs | Partial | Health, hunger, basic regeneration, fall damage, eating and respawn exist. Needs armor/defence, damage sources, status effects, drowning/temperature if designed, death inventory policy and spawn points. |
| Farming and food | Partial | One wheat crop has staged growth and water proximity. Needs more crops, animal husbandry, breeding, food variety and reliable offline growth rules. |
| Hostile creatures | Prototype | One simple night pursuer is present, with a small cap and dawn despawn. Needs multiple distinct enemy archetypes, perception/line-of-sight, navigation around obstacles, combat states, telegraphs, drops and difficulty scaling. |
| Friendly NPCs and animals | Prototype | Four named villagers and a few livestock actors exist. Needs persistent identity, schedules, pathfinding, trading, interaction UI, animal drops and breeding. |
| Combat and equipment | Partial | Melee attack and durable wooden/stone/iron tools exist. Needs armor, shields, ranged combat, projectile collision, knockback, enemy health feedback, robust hit validation and combat balancing. |
| Time and environment | Partial | Day/night and a basic sky/light transition exist. Needs sleep, bed spawn, weather, soundscape, ambient animation and weather-safe simulation. |
| Building and storage | Partial | Placeable blocks and a starter settlement exist. Needs chests, storage UX, doors, lights, redstone-like automation only if in scope, structural quality and placement polish. |
| Quests, dungeons and bosses | Missing | No authored quest chain, dungeon loop, boss encounter, key/reward progression or endgame. These are Mineshaft-specific adventure milestones, not required for Minecraft equivalence, but necessary for the stated full adventure scope. |
| Multiplayer | Missing | No network-authoritative server exists. Any future multiplayer must validate player movement, edits, inventory, combat, saves, origin/session and rate limits server-side. |
| Audio, accessibility and settings | Missing / not verified | No release-quality sound system or full settings/accessibility pass is verified. Needs audio controls, remapping, subtitles/visual cues, UI scaling, reduced-motion and input testing. |
| Persistence | Partial | Browser IndexedDB/localStorage persistence exists. There is no cloud sync or cross-device save migration service. |
| Android delivery | In progress | Capacitor 9 Android packaging workflow is being added. A CI debug APK is a test artifact, not a Play Store-signed release. |

## Release gates

### Gate A — source and deterministic logic
- Unit tests for fixed-step simulation, terrain determinism, voxel picking, collision, mining, crafting, survival, farming and save migrations.
- SHA-256 manifest verification must pass for every release-critical source, configuration, asset and workflow file.
- Production Vite build must complete with no unresolved imports or missing resources.

### Gate B — real runtime and device QA
- Verify real Three.js WebGL startup and context restoration on supported Android devices.
- Exercise touch movement, look, jump, mine, place, inventory, crafting, pause, save/load, offline boot, orientation change and background/resume.
- Profile frame time, memory, thermal behaviour and chunk generation on a low/mid-range Android phone and a higher-end device.
- Test long sessions, save corruption recovery, chunk boundaries, caves, collision corners and NPC grounding.
- Confirm no missing requests, uncaught exceptions, stuck controls, lost saves or runaway memory.

### Gate C — content and game design
- Complete a playable new-player loop: gather, craft starter tools, build shelter, survive night, explore, advance equipment and complete an authored objective.
- Ensure each hostile and friendly actor has tested behaviour, hitbox, animation, sound/feedback and drop/dialogue rules.
- Balance hunger, health, crafting costs, tool durability, ore frequency, enemy damage and night difficulty.
- Ensure the game retains a distinct Mineshaft identity and does not copy Minecraft assets, source code, logos or proprietary branding.

### Gate D — Android release
- Build an APK from the exact tested commit.
- Validate package ID, app label, version, icon, orientation, permissions, offline assets and local save persistence.
- Test installation, upgrade and uninstall/reinstall behaviour on real Android devices.
- A debug APK is for internal testing only. A Play Store or public production APK requires a properly signed release build and protected signing credentials supplied by the owner.
- Publish checksums, version notes and the source commit alongside the release artifact.

## Release decision

**Current verdict: NOT RELEASE-READY.** Existing feature work is a playable alpha. The first engineering priorities are to make the build and integrity gates green, validate a real Android APK pipeline, improve core enemy/combat/survival depth, and pass real-device QA. A green CI job alone is not proof that gameplay is near-perfect.
