#pragma once

#include "mineshaft/core/types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace mineshaft::persistence {

inline constexpr std::uint32_t kRegionMagic = 0x4E47524DU; // "MRGN" on disk, little-endian.
inline constexpr std::uint32_t kChunkRecordMagic = 0x4B4E4843U; // "CHNK" on disk.
inline constexpr std::uint16_t kRegionFormatVersionV1 = 1U;
inline constexpr std::uint16_t kRegionFormatVersion = 2U;
inline constexpr std::uint16_t kChunkRecordVersion = 1U;
inline constexpr std::uint32_t kRegionSchemaFlagsV1 = 0x00000100U;
inline constexpr std::uint32_t kCompressionNone = 0U;
inline constexpr std::size_t kRegionSide = 32U;
inline constexpr std::size_t kRegionChunkCount = kRegionSide * kRegionSide;
inline constexpr std::size_t kRegionHeaderBytes = 64U;
inline constexpr std::size_t kRegionDirectoryChecksumOffset = 60U;
inline constexpr std::size_t kRegionHeaderChecksumOffset = 56U;
inline constexpr std::size_t kRegionDirectoryEntryBytes = 24U;
inline constexpr std::size_t kRegionDirectoryBytes = kRegionChunkCount * kRegionDirectoryEntryBytes;
inline constexpr std::size_t kRegionMetadataBytes = kRegionHeaderBytes + kRegionDirectoryBytes;
inline constexpr std::size_t kChunkRecordHeaderBytes = 24U;

struct RegionIdentity final {
    std::int64_t region_x{};
    std::int64_t region_z{};
    DimensionId dimension{};
    std::uint64_t saved_revision{};
};

struct RegionDirectoryEntry final {
    // Zero offset plus zero metadata denotes an unused directory slot.
    // For occupied entries, offset points to the 24-byte chunk-record header;
    // stored_bytes counts the record payload after that header.
    std::uint64_t offset{};
    std::uint32_t stored_bytes{};
    std::uint32_t raw_bytes{};
    std::uint32_t payload_crc32c{};
    // compression ID: bits 0..7; schema major: bits 8..15;
    // schema minor: bits 16..23; flags: bits 24..31.
    std::uint32_t schema_flags{};
};

struct RegionMetadata final {
    RegionIdentity identity{};
    std::array<RegionDirectoryEntry, kRegionChunkCount> entries{};
};

enum class RegionCodecError : std::uint8_t {
    None,
    OutputTooSmall,
    InputTooSmall,
    BadMagic,
    UnsupportedVersion,
    InvalidHeader,
    BadHeaderChecksum,
    BadDirectoryChecksum,
    ReservedBitsNonZero,
    InvalidDirectoryEntry,
    UnsupportedSchemaOrCompression,
    OffsetOverflow,
    RecordOutOfBounds,
    OverlappingRecords,
    BadRecordHeader,
    BadRecordChecksum,
    PayloadTooLarge,
    PayloadSizeMismatch,
    BadPayloadChecksum
};

[[nodiscard]] std::uint32_t crc32c(std::span<const std::byte> bytes) noexcept;
[[nodiscard]] std::optional<std::uint16_t> region_local_index(std::uint32_t local_x,
                                                              std::uint32_t local_z) noexcept;

[[nodiscard]] RegionCodecError encode_region_metadata(const RegionMetadata& metadata,
                                                       std::span<std::byte> output) noexcept;
[[nodiscard]] RegionCodecError decode_region_metadata(std::span<const std::byte> metadata_bytes,
                                                       std::uint64_t complete_file_size,
                                                       RegionMetadata& output) noexcept;

// The v1 record stores an uncompressed, opaque column snapshot payload.
// Region metadata v2 adds a CRC32C for the complete directory and remains
// backward-readable from v1 metadata.
// written_bytes is only changed on success.
[[nodiscard]] RegionCodecError encode_chunk_record(std::uint32_t generation,
                                                    std::span<const std::byte> payload,
                                                    std::span<std::byte> output,
                                                    std::uint32_t& written_bytes) noexcept;

// The record and its directory entry must describe the same v1 raw payload.
// output and generation are unchanged when validation fails.
[[nodiscard]] RegionCodecError decode_chunk_record(std::span<const std::byte> record,
                                                    const RegionDirectoryEntry& directory_entry,
                                                    std::span<std::byte> output,
                                                    std::uint32_t& generation) noexcept;

} // namespace mineshaft::persistence
