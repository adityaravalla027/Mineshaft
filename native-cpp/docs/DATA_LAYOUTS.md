# Native data layouts and serialization contracts

All sizes below are for the required 64-bit little-endian build. Native ABI records use explicit fixed-width integers and compile-time `sizeof`, `alignof` and `offsetof` assertions. Persistent/network encodings use explicit endian serialization; never dump native structs containing pointers, `std::vector`, `std::string`, GLM or EnTT handles directly to disk or wire.

## 1. Core voxel and render records

| Type | Size | Alignment | Field layout |
|---|---:|---:|---|
| `BlockState` | 2 B | 2 B | offset 0: canonical state ID uint16 |
| `SubChunk` | 64 B | 64 B | 0: pool ptr u64; 8: payload ptr u64; 16: payload capacity u32; 20: palette size u16; 22: uniform state u16; 24: revision u32; 28: bit width u8; 29: flags u8; 30: reserved u16; 32: reserved[32] |
| `PackedVertex` | 8 B | 8 B | one uint64 word, fields in `ARCHITECTURE.md`; reserved bits zero |
| `VoxelCell` | 4 B | 2 B | 0: state ID u16; 2: sky/block nibble byte; 3: AO/flags byte |
| `ChunkSnapshot18` | 23,360 B | 64 B | 5,832 × 4-byte cells = 23,328 B, 32 B tail padding |
| `BlockMaterial` | 8 B | 2 B | 0: top layer u16; 2: side layer u16; 4: bottom layer u16; 6: render pass u8; 7: flags u8 |

### SubChunk payload byte layout

| Mode | Payload offset 0 | Index data offset | Data layout |
|---|---|---:|---|
| 0-bit | No payload | None | Uniform state ID is at SubChunk handle offset 22; palette size = 1 |
| 4-bit | 16 × uint16 palette `[0,32)` | 32 | 2,048-byte nibble index array; index `i` uses byte `i>>1`, low nibble for even `i`, high nibble for odd `i` |
| 8-bit | 256 × uint16 palette `[0,512)` | 512 | 4,096-byte byte index array |
| 16-bit | No palette | 0 | 4,096 × uint16 canonical state IDs, little-endian |

Payload logical size and allocated alignment are defined by `SubChunk::logical_payload_bytes` and `align_up(logical,64)`. The pool's upstream allocator may reserve additional slab pages; those pages are allocator overhead, not serialized payload.

## 2. Network records

### PacketHeader

| Offset | Size | Field |
|---:|---:|---|
| 0 | 2 | magic uint16 (`0x4D53`) |
| 2 | 1 | protocol version uint8 |
| 3 | 1 | channel uint8 |
| 4 | 1 | flags uint8 |
| 5 | 1 | header byte count uint8 (=24) |
| 6 | 2 | packet ID uint16 |
| 8 | 4 | sequence uint32 |
| 12 | 4 | acknowledgement uint32 |
| 16 | 4 | payload length uint32 |
| 20 | 4 | low 32 bits of authoritative server tick |
| **Total** | **24** | `#pragma pack(1)`, alignment 1 |

Flags: bit 0 Zstd-compressed; bit 1 reliable; bit 2 fragmented; bits 3–7 must be zero. Channel IDs: 0 control, 1 player input, 2 block/inventory commands, 3 entity snapshots, 4 chunk transfer. Packet parser validates header before interpreting payload. ENet packet channels are transport IDs and do not replace this logical channel field.

### PlayerInputCommand — 16 bytes

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | input sequence uint32 |
| 4 | 4 | intended server tick uint32 |
| 8 | 2 | buttons uint16 (jump, sprint, sneak, attack, use, drop, inventory) |
| 10 | 1 | move X int8, normalized -127…127 |
| 11 | 1 | move Z int8, normalized -127…127 |
| 12 | 2 | yaw delta int16, signed turn units |
| 14 | 2 | pitch delta int16, signed turn units |

### PlayerStateSnapshot — 56 bytes

| Offset | Size | Field |
|---:|---:|---|
| 0 | 24 | world position: three signed int64 Q32.32 values |
| 24 | 12 | velocity: three signed int32 Q16.16 values |
| 36 | 2 | yaw: uint16 turn units |
| 38 | 2 | pitch: int16 turn units |
| 40 | 2 | health: uint16 Q8.8 |
| 42 | 1 | hunger uint8, range 0–20 |
| 43 | 1 | oxygen uint8, range 0–300 clamped for this snapshot tier |
| 44 | 2 | flags uint16: grounded, crouched, sprinting, swimming, dead, spectator |
| 46 | 2 | selected hotbar slot uint16 |
| 48 | 4 | authoritative tick low uint32 |
| 52 | 4 | last processed input sequence uint32 |
| **Total** | **56** | 8-byte aligned payload |

## 3. Scheduled block and fluid records

### ScheduledTickRecord — 48 bytes, align 8

| Offset | Size | Field |
|---:|---:|---|
| 0 | 8 | target tick uint64 |
| 8 | 8 | stable sequence uint64 |
| 16 | 8 | X block coordinate int64 |
| 24 | 8 | Z block coordinate int64 |
| 32 | 4 | Y block coordinate int32 |
| 36 | 2 | dimension ID uint16 |
| 38 | 2 | expected canonical block state ID uint16 |
| 40 | 1 | priority uint8 |
| 41 | 1 | event type uint8 |
| 42 | 2 | flags uint16 |
| 44 | 4 | reserved uint32 |

Ordering compares `(target_tick, priority, dimension_id, y, z, x, sequence)`. The explicit sequence makes equal-priority events deterministic. The binary heap is not serialized as heap array order; save format stores sorted records.

### FluidCell — 2 bytes

The low 7 bits of a uint16 store: bits 0–1 fluid type (0 none, 1 water, 2 lava, 3 reserved); bits 2–4 level (0–7); bit 5 source; bit 6 falling. Bits 7–15 are reserved zero. Water source is level 0 + source bit 1; non-source water level 1–7. Lava uses the same encoding but different viscosity/decay policy. This is fluid simulation state, not canonical `BlockStateId`.

### SignalCell — 1 byte

Bits 0–3 strong power 0–15; bits 4–7 weak power 0–15. Component identity and orientation remain in the canonical block state/registry. Update events are `ScheduledTickRecord`-like queue entries with a signal event type.

## 4. Block entities and items

### BlockEntityHeader — 16 bytes

| Offset | Size | Field |
|---:|---:|---|
| 0 | 2 | block-entity type ID uint16 |
| 2 | 2 | schema version uint16 |
| 4 | 4 | payload length uint32 |
| 8 | 4 | revision uint32 |
| 12 | 4 | flags uint32 |

Payload follows the header in the block-entity blob. Type ID is resolved through the block-entity registry. No pointers or virtual-table addresses are persisted.

### ItemStack — 16 bytes, align 4

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | item ID uint32 |
| 4 | 2 | count uint16 |
| 6 | 2 | durability/damage uint16 |
| 8 | 4 | component blob offset uint32 |
| 12 | 2 | component blob length uint16 |
| 14 | 2 | flags uint16 |

Component store is canonical and versioned; the offset is only valid within the owning inventory/component blob generation. Max stack count is a per-item registry rule, not a global struct constant. The current prototype `ItemId` registry is a stable uint16 enum: 1–8 are Stone, Dirt, Grass, Sand, Snow, Sandstone, Cobblestone and Snowball; 9–15 are wooden, stone, iron, diamond, gold, copper and netherite pickaxes; 16–19 are OakLog, OakPlanks, Stick and CraftingTable. IDs are append-only and are serialized in Android save version 6 onward; versions 1–5 remain readable.

### Canonical prototype BlockStateId registry (save-v7 boundary; retained in save-v8)

| State ID | Block | Meaning / flags |
|---:|---|---|
| 0 | Air | Replaceable, non-renderable, non-solid |
| 1 | Stone | Opaque solid, tool tier 1, drops Cobblestone |
| 2 | Dirt | Opaque solid, drops Dirt |
| 3 | Grass | Opaque solid, drops Dirt |
| 4 | Sand | Opaque solid, drops Sand |
| 5 | Snow | Opaque solid, drops four Snowballs |
| 6 | Sandstone | Opaque solid, tool tier 1, drops Sandstone |
| 7 | Water | Replaceable, translucent, non-solid, targetable |
| 8 | OakLog | Opaque solid, drops OakLog, explicit OakLog item placement mapping |
| 9 | OakLeaves | Cutout, two-sided foliage, solid but non-occluding, no normal drop |
| 10 | CraftingTable | Opaque solid, drops CraftingTable, explicit CraftingTable item placement mapping |

The initial eight state IDs are frozen. Item IDs 1–19 and block-state IDs 0–10 are distinct numeric domains; conversion must use `block_state_from_item` and `block_item_for_state`, never an integer cast. Android save versions 1–6 validate world edits against the original state range 0–7. Save-v7 is the first version that permits the appended values 8–10.

## 5. ECS, combat and navigation records

### TransformComponent — 56 bytes, align 8

- Offset 0: world position X/Y/Z as three float64 (24 bytes).
- Offset 24: orientation quaternion X/Y/Z/W as four float32 (16 bytes).
- Offset 40: scale X/Y/Z as three float32 (12 bytes).
- Offset 52: flags uint32 (12 bytes total?); `flags` occupies bytes 52–55, total 56.

### VelocityComponent — 16 bytes, align 4

Three float32 world-space metres/second at offsets 0,4,8; flags uint32 at offset 12. Projectile drag/gravity state uses a separate projectile component.

### NavigationNode — 28 bytes, align 4

X/Y/Z int32 at offsets 0,4,8; G-cost Q16.16 uint32 at 12; H-cost Q16.16 uint32 at 16; parent-node index uint32 at 20; open/closed flags uint8 at 24; hazard class uint8 at 25; reserved uint16 at 26. Node storage is job-local and discarded after path publication.

### CombatDamageEvent — 32 bytes, align 8

| Offset | Size | Field |
|---:|---:|---|
| 0 | 8 | Tick uint64 |
| 8 | 4 | Source entity ID uint32 |
| 12 | 4 | Target entity ID uint32 |
| 16 | 2 | Damage Q8.8 uint16 |
| 18 | 2 | Knockback X int16 Q8.8 |
| 20 | 2 | Knockback Y int16 Q8.8 |
| 22 | 2 | Knockback Z int16 Q8.8 |
| 24 | 1 | Damage type uint8 |
| 25 | 1 | Flags uint8 |
| 26 | 2 | Reserved uint16 |
| 28 | 4 | Event sequence uint32 |

The event is queued and resolved server-side in stable sequence order.

## 6. Weather, audio, region files and UI

### WeatherRegionState — 16 bytes

Weather type uint8 (clear/rain/thunder), transition target uint8, precipitation uint8 Q0.8, thunder intensity uint8 Q0.8, transition ticks uint32, next lightning check tick uint32, deterministic region salt uint32. Weather is replicated per region, while lightning strikes are entities/events.

### AudioEmitter logical record — 64 bytes, align 8

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | Entity ID uint32 |
| 4 | 2 | Sound category uint16 |
| 6 | 2 | Flags uint16 |
| 8 | 24 | World position XYZ float64 |
| 32 | 12 | Velocity XYZ float32 |
| 44 | 4 | Gain float32 |
| 48 | 4 | Reference distance float32 |
| 52 | 4 | Maximum distance float32 |
| 56 | 2 | Occlusion cache age uint16 |
| 58 | 2 | Reverb send uint16 |
| 60 | 4 | Reserved uint32 |

HRTF filter state is mixer-private and is not serialized with the entity.

### RegionFileHeader — 64 bytes (metadata v1/v2)

Serialized explicitly in little-endian order; the implementation never writes a native C++ struct. Offsets: magic uint32 at 0; version uint16 at 4; header bytes uint16 at 6; region X int64 at 8; region Z int64 at 16; dimension ID uint16 at 24; flags uint16 at 26 (zero); directory entry count uint16 at 28 (=1024); directory-entry bytes uint16 at 30 (=24); saved revision uint64 at 32; directory offset uint64 at 40 (=64); payload offset uint64 at 48 (=24,640); header CRC32C uint32 at 56; directory CRC32C uint32 at 60 for metadata v2 (zero for metadata v1). The header checksum is CRC32C over all 64 header bytes with its own field zeroed. For v2, the directory checksum covers all 24,576 bytes of directory entries; the header checksum protects the directory checksum value. Readers accept v1 only with a zero final word and accept v2 only when both checksums validate. Region coordinates are signed 64-bit to match world addressing.

### RegionDirectoryEntry — 24 bytes (stable across metadata v1/v2)

Data offset uint64; stored payload bytes uint32 (does not include the 24-byte chunk-record header); raw payload bytes uint32; raw payload CRC32C uint32; schema/codec flags uint32 (codec ID in bits 0–7, schema major in 8–15, schema minor in 16–23, flags in 24–31). V1 accepts codec ID 0 (uncompressed), schema 1.0, flags 0; stored and raw lengths must match. Offset zero with all fields zero means an unused slot. There are 1,024 entries following the 64-byte header, so the metadata prefix is 24,640 bytes.

### ChunkRecordHeader — 24 bytes (v1 codec)

Magic `CHNK` uint32; record version uint16 (=1); header bytes uint16 (=24); generation uint32; payload bytes uint32; payload CRC32C uint32; header CRC32C uint32 over the preceding 20 bytes. The directory offset points to this header; payload immediately follows. Region codec validation checks bounds, arithmetic overflow, overlapping record extents, version, reserved fields, schema/codec flags and both checksums. The codec and `RegionFileStore` are implemented. The file store assembles and validates bounded images, writes a unique same-directory temporary file, syncs it, retains the previous primary only when it validates and matches region identity, atomically replaces the primary, and syncs the parent directory on POSIX. It takes a non-blocking per-region writer lock and enforces monotonic saved revisions against both validated primary and backup copies (stale writes and same-revision conflicting payloads are rejected; byte-identical retries are idempotent). Reads validate the primary and all records before publishing data, then fall back to a validated `.bak`; optional repair rechecks the primary under the writer lock. Windows uses `FlushFileBuffers` and `MoveFileExW`, but requires Windows CI. Process-kill, disk-full and target-filesystem crash-consistency tests remain open. World-level entity, block-entity, POI and registry serializers, compression and schema data-fixer migrations are not implemented.

### Retained UI node — 48 bytes

Stable node ID uint32; parent ID uint32; first-child index uint32; child count uint16; node type uint8; flags uint8; layout X/Y/W/H float32 (16 bytes); style ID uint16; accessibility role uint16; accessibility label ID uint32; action ID uint32; reserved uint32. Text and localized strings live in a separate string table; UI nodes are not saved as raw structs.

## 7. Reserved bits and schema evolution

All reserved bits and bytes must be zero in version 1. Readers reject unknown mandatory flags and skip unknown optional extension records by length. Persistent records carry schema versions. Network protocol uses protocol version and packet ID. Struct layout changes require a new protocol/schema version and migration tests; never infer version from payload length alone.


### Android save-v8 crafting-session extension

Save-v8 retains the v7 player/world-edit/inventory/survival fields and appends: `CraftingMode` uint32, active grid dimension uint32, then nine fixed item records (`ItemId` uint32, count uint16-compatible unsigned value, durability uint16-compatible unsigned value). `Closed` and `Player` modes require a 2×2 grid; `Station`, `Recovery` and `Stashed` require 3×3. `Stashed` keeps a recovery grid persisted while the player returns to the world to free inventory space; reopening the crafting control resumes Recovery. Empty slots must have zero count and durability; tools are not accepted in crafting grids. On load, a saved `Station` is converted to `Recovery` until the station target is revalidated, preventing crafting against a missing block while preserving ingredients. The block-state compatibility boundary remains v7: save versions 1–6 only accept IDs 0–7; v7 and v8 accept registered IDs 0–10.
