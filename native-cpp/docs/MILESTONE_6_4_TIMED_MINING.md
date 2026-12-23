# M6.4 — Timed voxel mining and harvest rules

**Version:** 0.16.0  
**Status:** Core implementation and Android source integration complete; Android NDK/device runtime validation pending.

## Purpose

Replace instant tap-to-break behavior with a deterministic held-input mining state machine. The controller owns target identity, break progress, damage stage, tool-speed input and harvest eligibility. It does not own the world; the Android client supplies its current six-block DDA raycast target every frame and commits the block edit only after a `BlockBroken` event.

## Current block profiles

| Block state | Hardness | Minimum tier | Harvestable by hand |
|---|---:|---|---|
| Stone (1) | 1.5 | Wood pickaxe | No |
| Dirt (2) | 0.5 | Hand | Yes |
| Grass (3) | 0.6 | Hand | Yes |
| Sand (4) | 0.5 | Hand | Yes |
| Snow (5) | 0.2 | Hand | Yes |
| Sandstone (6) | 0.8 | Wood pickaxe | No |
| Water (7) | — | — | No; unbreakable in this system |

The work rate uses the Minecraft-style divisor distinction: blocks not requiring a tool use 30; a tool-required block uses 30 only when the supplied tier meets its minimum, otherwise 100. Break time in seconds is `hardness × divisor / (tool_speed × 20)`. The controller currently receives the default hand tool from Android; the tier/speed interface is ready for later registered tool items, but pickaxe inventory, recipes, durability and UI are not implemented in this milestone.

## Runtime behavior

- Mining starts while the player holds the right-side mining control.
- The target is raycast again every frame; switching coordinates or block state starts progress from zero.
- Releasing mining, losing the target, or targeting air clears progress.
- Frame delta is clamped to 0.25 seconds and malformed tool/delta values cannot introduce NaN progress.
- `damage_stage` is 0–9 for the crack overlay/UI; the current GLES client renders a compact progress bar and harvestability tint rather than a textured crack overlay.
- Completing a block returns whether its drop is harvestable. The client inserts the drop before editing the world; full inventory prevents block destruction. A failed world edit rolls the item back.
- Water and unknown block IDs are rejected as unbreakable.
- Mining adds a small exhaustion increment after a successful break.
- Mining progress is transient and is intentionally not serialized.

## Explicit limitations

No registered tool item, pickaxe recipe, tool durability, enchantment, block-specific drop table, silk-touch/fortune behavior, server authority, damage crack texture, particle/audio feedback or Android device verification is included. The current native world has only the initial block set and bounded generated columns. This milestone improves the interaction loop but does not establish Minecraft gameplay parity.

## Verification

The dependency-free offline suite covers block profiles, timed progress, harvest-tier behavior, target changes, release reset, unbreakable materials, large/non-finite deltas and invalid tool speeds. Catch2 v3 also has dedicated test cases. Host compiler/sanitizer results are recorded in `docs/AUDIT.md`; Android SDK/NDK and emulator verification are separate release gates.
