# Milestone 2.3 — deterministic canonical column-state hash

**Project version:** 0.4.0  
**Scope:** a stable, versioned fingerprint of canonical block content for regression checks and later generation/persistence validation.

## Contract

`hash_column_state(const ChunkColumn&, DimensionId)` returns a 64-bit FNV-1a fingerprint. It is explicitly non-cryptographic and must not be used for authentication, adversarial integrity, signatures or security decisions.

The byte stream is deterministic and architecture-independent: each integer is folded least-significant byte first, independent of host endianness. The input sequence is:

1. ASCII domain tag `MSHCOL`.
2. `kColumnStateHashVersion` as a 32-bit unsigned integer.
3. Dimension ID as a 16-bit unsigned integer.
4. Signed chunk X and Z, each represented by its modulo-2^64 unsigned bit pattern.
5. Section count as a 32-bit unsigned integer.
6. For each section from zero through 23: its 8-bit section index, then all 4096 `BlockStateId` values in the canonical section-local index order `x + 16*(z + 16*y)`, each encoded as 16-bit little-endian.

The hash deliberately excludes palette width, palette ordering, payload padding, allocator addresses, object addresses, generation revision and completed generation stage. Therefore a palette compaction that preserves all block IDs must preserve the hash. World coordinate and dimension fields are included so different columns or dimensions with identical voxel bytes do not collide by construction of the input stream.

## Versioning and compatibility

`kColumnStateHashVersion` is part of the input stream and is fixed at `1` for this layout. Any change to the stream order, field encoding, coordinate interpretation, section count semantics or state canonicalization must increment the version and update golden test vectors. Do not silently change the version-1 byte stream.

The version-1 empty column at dimension 0 and chunk `(-2,5)` has golden value `0x15E2AC2BDCC70D16`. The dependency-free and Catch2 test suites check this vector, palette-independent equality before/after compaction, mutation sensitivity and coordinate/dimension domain separation.

## Limits

FNV-1a 64-bit is a fast regression fingerprint, not a collision-resistant or cryptographic hash. It does not validate the correctness of a world-generation algorithm, prove cross-platform equivalence of floating-point noise, or replace checksums/authentication in a persistence/network format. A separate cryptographic digest and authenticated protocol are required for untrusted data.
