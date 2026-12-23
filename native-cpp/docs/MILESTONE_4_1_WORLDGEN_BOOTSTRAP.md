# Milestone 4.1 — deterministic fixed-point terrain bootstrap

**Project version:** 0.5.0  
**Scope:** deterministic 2D terrain climate fields, biome classification, base stone fill, biome surface rules and water fill.  
**Status:** CPU bootstrap implemented and regression-tested; this is not the final FastNoise2/3D density generator.

## 1. Numeric and seed contract

- Generator format version: `1` (`kTerrainNoiseVersion`). It is part of persisted world-generation metadata and must change when field domains, scales, interpolation, thresholds or height rules change.
- Authoritative input: `uint64_t world_seed`, `uint16_t dimension_id`, signed `int64_t world_x/world_z`.
- Every climate field is signed Q1.15 (`int16_t`, legal range -32768..32767). No float or trigonometric operation is used by this bootstrap sampler.
- Lattice coordinates use mathematical floor division by positive scale. Fractional offsets are Q16.16 in `[0,65536]`.
- Lattice value: hash signed X/Z bit patterns with separate constants, rotate the mixed Z hash left by 29 bits, XOR with field seed and apply SplitMix64. The low 16 hash bits are reinterpreted as signed Q1.15 by subtracting 32768.
- Field seed: `SplitMix64(world_seed XOR (uint64(dimension_id) << 48) XOR domain_salt)`.
- Interpolation: quintic fade `f(t)=6t^5-15t^4+10t^3`, evaluated in Q16.16 with rounded positive fixed-point multiplies. Bilinear interpolation uses signed integer linear interpolation with division truncating toward zero.
- Five octave weights are `[16,8,4,2,1]`; each octave uses `base_scale >> octave`; the weighted sum is divided by 31 with truncation toward zero.

## 2. Exact climate domains and scales

| Field | 64-bit domain salt | Base lattice scale (blocks) | Octave scales |
|---|---:|---:|---|
| Continentalness | `0x434F4E54494E454E` | 2048 | 2048, 1024, 512, 256, 128 |
| Erosion | `0x45524F53494F4E00` | 1024 | 1024, 512, 256, 128, 64 |
| Peaks & Valleys | `0x5045414B5356414C` | 512 | 512, 256, 128, 64, 32 |
| Temperature | `0x54454D5045524154` | 4096 | 4096, 2048, 1024, 512, 256 |
| Humidity | `0x48554D4944495459` | 2048 | 2048, 1024, 512, 256, 128 |
| Weirdness | `0x57454952444E4553` | 256 | 256, 128, 64, 32, 16 |

All field domains are independently salted. Changing one field's salt or scale changes the generated-world identity and requires a generator-version increment plus new golden tests.

## 3. Surface height formula

Let each field be a signed integer in Q1.15 and let `S` be the configured sea level:

`H_raw = S + trunc((48*C + 36*P + 8*W - 12*E) / 32768)`

where `C=continentalness`, `P=peaks_valleys`, `W=weirdness`, `E=erosion`. The final surface is clamped to `[-56,311]`, leaving eight blocks of vertical safety margin from the world limits `[-64,319]`. The default sea level is 63 and is clamped to the legal world Y interval.

## 4. Biome classification order

Threshold comparisons are performed on the Q1.15 integer fields; first match wins:

1. Ocean if `continentalness < -11000`.
2. Mountains if `peaks_valleys > 17000 AND erosion < -5000`.
3. SnowyTaiga if `temperature < -14000`.
4. Desert if `temperature > 13000 AND humidity < -10000`.
5. Swamp if `humidity > 14000 AND temperature > -5000`.
6. Taiga if `temperature < -4000`.
7. Forest if `humidity > 3000`.
8. Plains otherwise.

`BiomeId` is a stable `uint8_t` enum in this version: Plains=0, Forest=1, Desert=2, Taiga=3, SnowyTaiga=4, Swamp=5, Mountains=6, Ocean=7.

## 5. Chunk generation contracts

`TerrainGenerator::generate_noise(ChunkColumn&)` requires stage `Biomes` and exclusive single-writer ownership of the column plus its `SubChunkPool`. For each of 256 `(local_x,local_z)` columns, it samples `H` and writes prototype Stone ID 1 for all world Y from -64 through H inclusive. On completion it advances the exact captured generation ticket from Biomes(3) to Noise(4). A wrong stage or unrepresentable 16-block chunk extent returns an error without advancing the stage.

`TerrainGenerator::apply_surface_rules(ChunkColumn&)` requires stage Noise and the same exclusive-writer guarantee. For each local column it writes:

- Top layer: Sand for Ocean/Desert, Snow for SnowyTaiga when temperature `< -18000`, Grass otherwise.
- Three filler blocks immediately below: Sandstone at depths 2–3 for Desert; Sand for Ocean; Dirt for other biomes.
- Water ID 7 from `surface_y + 1` through configured sea level when surface is below sea level.

On completion it advances Noise(4) to Surface(5). Writes are idempotent for retries while the ticket/revision remains current. A future scheduler must generate into private scratch snapshots and atomically publish only after a final revision check; this initial generator currently relies on exclusive single-writer column ownership and prohibits concurrent invalidation or readers during mutation.

Prototype `TerrainBlockId` values are stable within generator version 1: Air=0, Stone=1, Dirt=2, Grass=3, Sand=4, Snow=5, Sandstone=6, Water=7. They are not yet the final runtime registry or block-state property table.

## 6. API contract

- `TerrainGenerator(seed, dimension, config)` is immutable after construction and safe for concurrent `sample()` calls.
- `sample(int64_t world_x, int64_t world_z) -> TerrainSample` is pure and allocation-free. The sample contains surface Y, biome ID and six Q1.15 fields.
- `generate_noise(ChunkColumn&) -> TerrainGenerationResult` fills the base solid terrain and advances Biomes→Noise.
- `apply_surface_rules(ChunkColumn&) -> TerrainGenerationResult` applies top/filler and water layers and advances Noise→Surface.
- Result errors: None, WrongGenerationStage, UnrepresentableChunkCoordinate, StaleGenerationTicket. Stats count newly written solid, surface and water states.
- Chunk X/Z must have a complete 16-block extent representable by signed 64-bit block coordinates; the final partial chunks at either int64 boundary are rejected.

## 7. Acceptance tests and limitations

- Version-1 golden sample at seed `0x4D494E4553484146`, dimension 0, block `(-12345,9876)` is surface Y 43, Ocean, and field tuple `(-15906,-12608,-3382,-11022,-5930,9545)` in the order listed in the data structure.
- Same seed/dimension/coordinates must match exactly; a different dimension must domain-separate the field streams.
- `INT64_MIN` and `INT64_MAX` X/Z inputs must not overflow or produce an invalid Y.
- Stage tests verify Biomes→Noise→Surface, reject calls at incorrect stages, and verify solid fill, surface replacement and water fill.
- This milestone does not implement FastNoise2, 3D density, biome Voronoi blending, cave carvers, overhangs, aquifers, ore veins, trees, jigsaw structures, dimension portal transfer or cross-architecture SIMD parity. FastNoise2 graph integration and 3D density sampling remain the next generation step.
