#pragma once

#include "mineshaft/core/types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace mineshaft::persistence {

inline constexpr std::uint32_t kWorldManifestMagic = 0x444C574DU; // "MWLD" on disk.
inline constexpr std::uint16_t kWorldManifestVersion = 1U;
inline constexpr std::size_t kWorldManifestHeaderBytes = 64U;
inline constexpr std::size_t kWorldPayloadDescriptorCount = 3U;
inline constexpr std::size_t kWorldPayloadDescriptorBytes = 32U;
inline constexpr std::size_t kWorldRegionDescriptorBytes = 40U;
inline constexpr std::uint32_t kMaximumWorldRegionDescriptors = 16'384U;
inline constexpr std::size_t kWorldManifestFixedDirectoryBytes =
    kWorldPayloadDescriptorCount * kWorldPayloadDescriptorBytes;

using WorldUuid = std::array<std::byte, 16U>;

enum class WorldPayloadKind : std::uint8_t {
    Player = 1U,
    Entities = 2U,
    BlockEntities = 3U
};

// Describes a separate payload file. The manifest stores lengths and CRC32C;
// payload bytes themselves are committed by the future world snapshot store.
struct WorldPayloadDescriptor final {
    WorldPayloadKind kind{WorldPayloadKind::Player};
    std::uint16_t schema_major{1U};
    std::uint16_t schema_minor{};
    std::uint64_t stored_bytes{};
    std::uint64_t raw_bytes{};
    std::uint32_t payload_crc32c{};
};

// A region image is immutable for this snapshot. Ordering is canonical:
// dimension, then signed region Z, then signed region X.
struct WorldRegionDescriptor final {
    DimensionId dimension{};
    std::int64_t region_x{};
    std::int64_t region_z{};
    std::uint64_t saved_revision{};
    std::uint64_t image_bytes{};
    std::uint32_t image_crc32c{};
};

struct WorldManifest final {
    WorldUuid world_uuid{};
    std::uint64_t world_seed{};
    std::uint64_t snapshot_revision{};
    std::uint32_t generator_version{1U};
    std::uint16_t schema_major{1U};
    std::uint16_t schema_minor{};
    std::array<WorldPayloadDescriptor, kWorldPayloadDescriptorCount> payloads{{
        WorldPayloadDescriptor{WorldPayloadKind::Player},
        WorldPayloadDescriptor{WorldPayloadKind::Entities},
        WorldPayloadDescriptor{WorldPayloadKind::BlockEntities}}};
};

enum class WorldManifestError : std::uint8_t {
    None,
    OutputTooSmall,
    InputSizeMismatch,
    BadMagic,
    UnsupportedVersion,
    InvalidHeader,
    BadHeaderChecksum,
    BadDirectoryChecksum,
    InvalidUuid,
    InvalidSchema,
    InvalidPayloadDescriptor,
    UnsupportedPayloadKind,
    UnsupportedPayloadEncoding,
    TooManyRegions,
    RegionOutputTooSmall,
    InvalidRegionDescriptor,
    RegionOrderViolation,
    RevisionOutOfRange
};

[[nodiscard]] std::size_t world_manifest_encoded_size(std::uint32_t region_count) noexcept;

// Encoding is canonical little-endian and allocation-free. The function only
// writes the required prefix of output; trailing caller bytes are untouched.
[[nodiscard]] WorldManifestError encode_world_manifest(
    const WorldManifest& manifest,
    std::span<const WorldRegionDescriptor> regions,
    std::span<std::byte> output) noexcept;

// Decode validates the complete header and directory before changing either
// output. region_output must hold every descriptor in the manifest.
[[nodiscard]] WorldManifestError decode_world_manifest(
    std::span<const std::byte> bytes,
    WorldManifest& output,
    std::span<WorldRegionDescriptor> region_output,
    std::uint32_t& decoded_region_count) noexcept;

} // namespace mineshaft::persistence
