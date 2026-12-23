# Milestone 6.1 — versioned region and chunk-record codec

**Project version:** 0.6.0  
**Scope:** deterministic, allocation-free metadata/record codec and strict validation for a single 32×32 chunk region.  
**Not included:** filesystem I/O, compression, async save scheduling, fsync/atomic rename, crash recovery, migration or integrated server.

## File layout

A region begins with a 64-byte header followed by 1,024 directory entries of 24 bytes each. The metadata prefix is exactly 24,640 bytes. Region X/Z are signed 64-bit values so the persistent address space matches the world's horizontal coordinate contract. All multi-byte fields are serialized explicitly in little-endian order; native structs are never written directly.

The header contains magic `MRGN`, format version 1, header size, region coordinates, dimension, zero flags, directory count/entry size, saved revision, directory offset (64), payload offset (24,640), CRC32C and four reserved zero bytes. The CRC32C covers all 64 header bytes with the checksum field zeroed.

Each directory entry contains the absolute offset of a 24-byte chunk-record header, stored payload bytes, raw payload bytes, payload CRC32C and packed codec/schema flags. An all-zero entry is empty. V1 supports compression ID 0 only, schema major 1/minor 0, no flags and equal stored/raw payload lengths. The 24-byte `CHNK` header contains record version, header size, generation, payload length, payload CRC32C and a header CRC32C over its preceding 20 bytes.

## Validation rules

- Reject bad magic, unsupported versions, invalid fixed offsets/sizes, non-zero reserved bytes and bad header checksum.
- Reject unknown compression/schema/flag combinations and inconsistent raw/stored lengths.
- Reject offsets before the metadata prefix, arithmetic overflow, extents beyond the supplied file size and overlapping record ranges.
- Validate the record header and both record/payload checksums before copying decoded bytes to caller storage.
- Preserve caller output objects/buffers on failure. The codec uses caller-provided spans and a fixed-size stack array for overlap checks; it performs no heap allocation.

## Verification

The dependency-free test runner adds 27 named checks for CRC32C's `123456789` vector, 32×32 slot indexing, signed 64-bit coordinate round-trip, metadata/record round-trip, generation preservation, corrupted payload rejection, output preservation, wrong magic/version, reserved bytes, checksum failure, truncated prefixes, bounds, overlap, unsupported schema/codec and offset overflow. Catch2 v3 coverage lives in `tests/test_region_codec_catch2.cpp`.

## Deliberate limitations

This increment only defines and validates the binary representation. It does not read or write files, compress payloads, own asynchronous save jobs, fsync files/directories, atomically replace a region, recover interrupted commits or apply schema fixers. These behaviors must be implemented and fault-injection tested before region persistence can be considered durable.
