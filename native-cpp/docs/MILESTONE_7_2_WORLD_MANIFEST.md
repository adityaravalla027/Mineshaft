# Milestone 7.2a — canonical world snapshot manifest

**Project version:** 0.10.0  
**Base:** Mineshaft Native 0.9.0 and its durable region-file primitive.  
**Scope:** allocation-free v1 world-manifest encoding/decoding, canonical payload/region directory metadata, CRC32C protection and strict snapshot-revision validation.  
**Not included:** player/entity/block-entity serializers, payload file storage, save scheduling, multi-file commit/journaling, backup retention, schema fixers, compression or world-load integration.

## Purpose and transaction boundary

A region file is an independently durable unit. A playable world save requires one coherent snapshot spanning the region images plus player, entity and block-entity state. The manifest introduced here is the deterministic index for that future transaction. It records the world identity and seed, snapshot revision, generator/schema versions, three fixed payload descriptors and a canonical list of immutable region-image descriptors.

This increment does **not** claim that payloads are serialized, that referenced images are present, or that a world-level commit is atomic. The future `WorldSnapshotStore` must write and validate all payloads first, then publish one manifest as the commit point; an interrupted save must leave the prior manifest loadable.

## Binary format v1

All integers are explicitly little-endian. Native C++ structs are never written directly.

### Header — 64 bytes

| Offset | Width | Field |
|---:|---:|---|
| 0 | 4 | Magic `MWLD` |
| 4 | 2 | Format version `1` |
| 6 | 2 | Header size `64` |
| 8 | 16 | Non-zero world UUID |
| 24 | 8 | World seed |
| 32 | 8 | Snapshot revision |
| 40 | 4 | Generator version, non-zero |
| 44 | 2 | World schema major, non-zero |
| 46 | 2 | World schema minor |
| 48 | 2 | Payload descriptor count, exactly `3` |
| 50 | 2 | Payload descriptor size, exactly `32` |
| 52 | 4 | Region descriptor count, at most `16,384` |
| 56 | 4 | CRC32C over the complete directory |
| 60 | 4 | Header CRC32C with this field zeroed; includes directory CRC |

### Fixed payload directory — 96 bytes

Three 32-byte descriptors are always present in this order: Player, Entities, BlockEntities. Each stores kind, raw encoding identifier, payload schema major/minor, stored length, raw length and payload CRC32C. Reserved bytes must be zero. V1 supports raw/uncompressed payloads only, so stored and raw lengths must match. An absent optional payload uses zero lengths and a zero checksum. Payload bytes are separate files and are not checked by the manifest codec itself.

### Region directory — 40 bytes per entry

Each entry stores dimension, zero reserved bits, signed 64-bit region X/Z, saved revision, complete image byte length and image CRC32C. Entries must be strictly ordered by `(dimension, region_z, region_x)`, which also rejects duplicate region identities. Every region revision must be less than or equal to the enclosing snapshot revision; image length must be at least the fixed region metadata prefix (`24,640` bytes).

The total manifest size is exactly `64 + 96 + 40 * region_count`. The decoder rejects truncated or trailing bytes, unknown versions, invalid fixed sizes, excess region counts, checksum failures, malformed descriptors and non-canonical directory ordering.

## API and failure behavior

`encode_world_manifest` accepts caller-owned descriptors and a caller-owned output span. It performs no heap allocation and leaves output untouched on validation or capacity failure. It writes only the required prefix; trailing output bytes remain unchanged.

`decode_world_manifest` validates the header and complete directory before publishing outputs. The caller supplies region descriptor storage. The manifest, decoded region list and output count remain unchanged on every failure, including an undersized destination list.

CRC32C detects accidental corruption, not malicious modification or authenticity. Future payload readers must verify payload checksums before publishing any world state.

## Verification

The dependency-free suite adds 14 named checks covering deterministic round trips, signed coordinate extremes, optional empty payloads, exact encoded length, header and directory corruption, short output preservation, invalid UUIDs, unsupported compressed lengths, duplicate/order rejection, region revisions newer than the snapshot, undersized decode output and excessive descriptor counts. Catch2 v3 coverage mirrors round-trip, checksum, output-preservation and malformed-input behavior.

## Remaining M7.2 work

1. Define versioned player, entity and block-entity payload schemas and bounded serializers.
2. Implement immutable payload files and a world snapshot save scheduler with dirty-region epochs.
3. Implement a crash-safe world-level commit protocol whose manifest publication is the single commit point.
4. Add backup retention, schema migrations/data fixers and recovery tests for process termination at every commit phase.
5. Integrate world loading and validate that every referenced payload/region is present, correctly sized and checksummed before exposing the snapshot.
