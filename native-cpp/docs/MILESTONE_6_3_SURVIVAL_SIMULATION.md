# Milestone 6.3 — Deterministic survival simulation

**Version:** 0.15.0  
**Status:** implemented in the native core; Android source integrated; device validation pending.

## State model

`game::SurvivalSnapshot` stores health (0–20, in half-heart units), food (0–20), saturation (bounded by current food), exhaustion, difficulty, regeneration/starvation tick counters, total simulation ticks and the dead flag. `SurvivalState::restore()` validates the complete candidate before replacing live state.

## Tick and exhaustion rules

The host game runtime advances survival at a fixed 20 ticks per second, independent of render frame rate. Exhaustion is consumed in four-point units. Each unit removes one saturation point first; only after saturation reaches zero does it remove one food point. The Android movement stick has a hold-to-sprint area; walking and sprinting have distinct per-distance exhaustion rates, the control has a visible active-state indicator, and jumping adds an additional cost.

At food ≥18, an injured player regenerates one health point every 10 ticks while saturation is positive, otherwise every 80 ticks. Each regeneration event adds six exhaustion points. At zero food, starvation damage is attempted every 80 ticks. Easy difficulty stops at 10 health, Normal stops at 1 health, and Hard can reduce health to zero. Peaceful mode restores food/saturation and heals periodically.

Fall damage begins after three blocks and is `floor(distance - 3)`. The Android swept-voxel collision controller owns the landing event so the same fall is not applied twice by both heightfield and voxel paths. A dead player's movement/jump is blocked; a jump-button tap respawns the player.

## Android persistence and HUD

The Android client writes `MINESHAFT_NATIVE_SAVE` version 4. It appends health, food, saturation, exhaustion, difficulty, regeneration ticks, starvation ticks, total survival ticks and dead state to the v3 payload, all covered by the existing CRC32C line. Versions 1–3 remain readable and receive the default survival snapshot. Version 4 is accepted only when `SurvivalState::valid()` passes.

The GLES HUD renders segmented health and food meters. It is geometric UI without text labels; final screen-density, notch/safe-area and touch-layout validation requires an Android device/emulator run.

## Automated coverage

The dependency-free runner now checks defaults, saturation-before-food exhaustion, nutrition/saturation restoration, invalid food parameters, saturation-backed regeneration, starvation timing, Easy starvation floor, Peaceful restoration, fall damage threshold, lethal damage, respawn, atomic invalid-snapshot rejection, 20 TPS advancement and sprint-vs-walk exhaustion.

The Catch2 v3 source adds equivalent focused tests. Catch2 runtime is not claimed in the offline environment. Android Gradle/NDK build and emulator playtest are pending.

## Not included

Food item definitions and acquisition, eating UI, cooking/smelting, armor, status effects, drowning, fire/lava, freezing, poison, hunger from combat/mining tools, death inventory drops, multiplayer health authority, and persisted world/entity snapshots are not implemented by this milestone.
