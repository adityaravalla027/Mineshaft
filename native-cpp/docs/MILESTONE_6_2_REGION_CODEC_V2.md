# Milestone 6.2 — region codec v2 directory integrity

**Project version:** 0.8.0  
**Base format:** region metadata v1 and chunk records v1 from Milestone 6.1.  
**Scope:** checksummed directory serialization, backward-compatible metadata decoding and overlap-safe payload restoration.  
**Not included:** filesystem I/O, compression, asynchronous save scheduling, fsync/atomic rename, crash recovery, migration or integrated server.

## Why v2

The v1 header protected its fixed 64-byte header, but the 24,576-byte directory itself had no checksum. A bit flip in a directory entry could therefore remain structurally valid and escape the header checksum. V2 uses the four reserved header bytes at offsets 60–63 to store a CRC32C over the complete directory. The header checksum at offsets 56–59 includes this directory checksum, protecting both the directory bytes and the stored directory checksum against accidental corruption.

## On-disk compatibility

The region header remains exactly 64 bytes and the metadata prefix remains 24,640 bytes. No directory entry or chunk-record layout changes.

| Header field | v1 | v2 |
|---|---|---|
| Format version | 1 | 2 |
| Bytes 56–59 | Header CRC32C | Header CRC32C |
| Bytes 60–63 | Reserved; must be zero | Directory CRC32C |
| Header CRC coverage | 64-byte header with bytes 56–59 zeroed | Same; includes bytes 60–63 |
| Directory CRC coverage | None | All 1,024 × 24-byte entries |
| Chunk record format | v1 | v1, unchanged |

The encoder always writes v2. The decoder accepts both v1 and v2. V1 inputs continue to require zero in the reserved field. V2 decoding verifies the header checksum first and then verifies the directory checksum before parsing any entry. Unknown versions are rejected.

CRC32C is an accidental-corruption detector, not a cryptographic authenticity mechanism. A malicious editor able to rewrite both checksums can still construct a self-consistent file; authenticated storage is a separate security requirement.

## Additional safety behavior

- Chunk payload decoding uses `std::memmove`, so caller-provided source and destination spans may overlap without undefined behavior.
- Validation failures continue to preserve caller metadata, generation and output bytes.
- The codec remains allocation-free and uses caller-owned spans plus a fixed-size stack array for record overlap validation.

## Verification

The offline suite adds checks for v2 directory corruption, the header checksum's protection of the stored directory checksum, v1 backward decoding, v1 reserved-byte rejection and overlapping decode spans. The full dependency-free suite passes 131/131 named checks in GCC Debug, GCC Release, GCC ASan/UBSan and Clang Debug. All ten Catch2 v3 translation units pass syntax-only compilation with an external macro shim; this is not an executed Catch2 run. Thirty consecutive Debug test runs each pass 131/131 checks.

## Remaining persistence work

This milestone still defines only an in-memory codec. Durable region storage must be implemented separately, including bounded file reads, atomic same-directory replacement, platform-specific durability barriers, recovery from interrupted saves, and fault-injection tests. Compression and schema migration must be added as separately versioned formats.
