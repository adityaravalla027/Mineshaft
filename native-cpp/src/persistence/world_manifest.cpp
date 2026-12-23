#include "mineshaft/persistence/world_manifest.hpp"

#include "mineshaft/persistence/region_codec.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <limits>

namespace mineshaft::persistence {
namespace {

inline constexpr std::size_t kHeaderDirectoryCrcOffset = 56U;
inline constexpr std::size_t kHeaderCrcOffset = 60U;
inline constexpr std::size_t kPayloadDirectoryOffset = kWorldManifestHeaderBytes;
inline constexpr std::size_t kRegionDirectoryOffset =
    kPayloadDirectoryOffset + kWorldManifestFixedDirectoryBytes;
inline constexpr std::uint16_t kPayloadEncodingRaw = 0U;

[[nodiscard]] constexpr std::uint16_t read_u16(const std::byte* data) noexcept {
    return static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[0]))
        | static_cast<std::uint16_t>(static_cast<std::uint16_t>(
            std::to_integer<std::uint8_t>(data[1])) << 8U);
}

[[nodiscard]] constexpr std::uint32_t read_u32(const std::byte* data) noexcept {
    std::uint32_t value = 0U;
    for (unsigned int index = 0U; index < 4U; ++index) {
        value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[index]))
            << (index * 8U);
    }
    return value;
}

[[nodiscard]] constexpr std::uint64_t read_u64(const std::byte* data) noexcept {
    std::uint64_t value = 0U;
    for (unsigned int index = 0U; index < 8U; ++index) {
        value |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(data[index]))
            << (index * 8U);
    }
    return value;
}

constexpr void write_u16(std::byte* data, std::uint16_t value) noexcept {
    data[0] = static_cast<std::byte>(value & 0xFFU);
    data[1] = static_cast<std::byte>((value >> 8U) & 0xFFU);
}

constexpr void write_u32(std::byte* data, std::uint32_t value) noexcept {
    for (unsigned int index = 0U; index < 4U; ++index) {
        data[index] = static_cast<std::byte>((value >> (index * 8U)) & 0xFFU);
    }
}

constexpr void write_u64(std::byte* data, std::uint64_t value) noexcept {
    for (unsigned int index = 0U; index < 8U; ++index) {
        data[index] = static_cast<std::byte>((value >> (index * 8U)) & 0xFFU);
    }
}

[[nodiscard]] bool uuid_is_zero(const WorldUuid& uuid) noexcept {
    return std::all_of(uuid.begin(), uuid.end(), [](std::byte value) {
        return value == std::byte{0};
    });
}

[[nodiscard]] constexpr std::uint8_t payload_kind_value(WorldPayloadKind kind) noexcept {
    return static_cast<std::uint8_t>(kind);
}

[[nodiscard]] bool payload_kind_matches(std::size_t index,
                                        WorldPayloadKind kind) noexcept {
    return payload_kind_value(kind) == static_cast<std::uint8_t>(index + 1U);
}

[[nodiscard]] WorldManifestError validate_manifest(const WorldManifest& manifest) noexcept {
    if (uuid_is_zero(manifest.world_uuid)) return WorldManifestError::InvalidUuid;
    if (manifest.generator_version == 0U || manifest.schema_major == 0U) {
        return WorldManifestError::InvalidSchema;
    }
    for (std::size_t index = 0U; index < manifest.payloads.size(); ++index) {
        const WorldPayloadDescriptor& payload = manifest.payloads[index];
        if (!payload_kind_matches(index, payload.kind)) {
            return WorldManifestError::UnsupportedPayloadKind;
        }
        if (payload.schema_major == 0U) return WorldManifestError::InvalidSchema;
        if (payload.stored_bytes != payload.raw_bytes) {
            return WorldManifestError::UnsupportedPayloadEncoding;
        }
        if (payload.stored_bytes == 0U && payload.payload_crc32c != 0U) {
            return WorldManifestError::InvalidPayloadDescriptor;
        }
    }
    return WorldManifestError::None;
}

[[nodiscard]] bool region_less(const WorldRegionDescriptor& left,
                               const WorldRegionDescriptor& right) noexcept {
    if (left.dimension != right.dimension) return left.dimension < right.dimension;
    if (left.region_z != right.region_z) return left.region_z < right.region_z;
    return left.region_x < right.region_x;
}

[[nodiscard]] WorldManifestError validate_region(const WorldRegionDescriptor& region,
                                                 std::uint64_t snapshot_revision) noexcept {
    if (region.image_bytes < kRegionMetadataBytes) {
        return WorldManifestError::InvalidRegionDescriptor;
    }
    if (region.saved_revision > snapshot_revision) return WorldManifestError::RevisionOutOfRange;
    return WorldManifestError::None;
}

[[nodiscard]] std::uint32_t header_crc(std::span<const std::byte> header) noexcept {
    std::array<std::byte, kWorldManifestHeaderBytes> copy{};
    std::memcpy(copy.data(), header.data(), copy.size());
    std::fill(copy.begin() + static_cast<std::ptrdiff_t>(kHeaderCrcOffset),
              copy.end(), std::byte{0});
    return crc32c(copy);
}

void encode_payload(const WorldPayloadDescriptor& payload, std::byte* destination) noexcept {
    destination[0] = static_cast<std::byte>(payload_kind_value(payload.kind));
    destination[1] = static_cast<std::byte>(kPayloadEncodingRaw);
    write_u16(destination + 2U, payload.schema_major);
    write_u16(destination + 4U, payload.schema_minor);
    write_u16(destination + 6U, 0U);
    write_u64(destination + 8U, payload.stored_bytes);
    write_u64(destination + 16U, payload.raw_bytes);
    write_u32(destination + 24U, payload.payload_crc32c);
    write_u32(destination + 28U, 0U);
}

[[nodiscard]] WorldManifestError decode_payload(const std::byte* source,
                                                std::size_t index,
                                                WorldPayloadDescriptor& output) noexcept {
    const std::uint8_t raw_kind = std::to_integer<std::uint8_t>(source[0]);
    if (raw_kind < payload_kind_value(WorldPayloadKind::Player)
        || raw_kind > payload_kind_value(WorldPayloadKind::BlockEntities)) {
        return WorldManifestError::UnsupportedPayloadKind;
    }
    if (raw_kind != static_cast<std::uint8_t>(index + 1U)) {
        return WorldManifestError::UnsupportedPayloadKind;
    }
    if (std::to_integer<std::uint8_t>(source[1]) != kPayloadEncodingRaw) {
        return WorldManifestError::UnsupportedPayloadEncoding;
    }
    if (read_u16(source + 6U) != 0U || read_u32(source + 28U) != 0U) {
        return WorldManifestError::InvalidPayloadDescriptor;
    }
    WorldPayloadDescriptor candidate{};
    candidate.kind = static_cast<WorldPayloadKind>(raw_kind);
    candidate.schema_major = read_u16(source + 2U);
    candidate.schema_minor = read_u16(source + 4U);
    candidate.stored_bytes = read_u64(source + 8U);
    candidate.raw_bytes = read_u64(source + 16U);
    candidate.payload_crc32c = read_u32(source + 24U);
    if (candidate.schema_major == 0U) return WorldManifestError::InvalidSchema;
    if (candidate.stored_bytes != candidate.raw_bytes) {
        return WorldManifestError::UnsupportedPayloadEncoding;
    }
    if (candidate.stored_bytes == 0U && candidate.payload_crc32c != 0U) {
        return WorldManifestError::InvalidPayloadDescriptor;
    }
    output = candidate;
    return WorldManifestError::None;
}

[[nodiscard]] WorldRegionDescriptor decode_region(const std::byte* source) noexcept {
    return WorldRegionDescriptor{
        read_u16(source + 0U),
        std::bit_cast<std::int64_t>(read_u64(source + 4U)),
        std::bit_cast<std::int64_t>(read_u64(source + 12U)),
        read_u64(source + 20U),
        read_u64(source + 28U),
        read_u32(source + 36U)};
}

void encode_region(const WorldRegionDescriptor& region, std::byte* destination) noexcept {
    write_u16(destination + 0U, region.dimension);
    write_u16(destination + 2U, 0U);
    write_u64(destination + 4U, std::bit_cast<std::uint64_t>(region.region_x));
    write_u64(destination + 12U, std::bit_cast<std::uint64_t>(region.region_z));
    write_u64(destination + 20U, region.saved_revision);
    write_u64(destination + 28U, region.image_bytes);
    write_u32(destination + 36U, region.image_crc32c);
}

} // namespace

std::size_t world_manifest_encoded_size(std::uint32_t region_count) noexcept {
    if (region_count > kMaximumWorldRegionDescriptors) return 0U;
    constexpr std::size_t maximum = std::numeric_limits<std::size_t>::max();
    const std::size_t count = static_cast<std::size_t>(region_count);
    if (count > (maximum - kWorldManifestHeaderBytes - kWorldManifestFixedDirectoryBytes)
            / kWorldRegionDescriptorBytes) {
        return 0U;
    }
    return kWorldManifestHeaderBytes + kWorldManifestFixedDirectoryBytes
        + count * kWorldRegionDescriptorBytes;
}

WorldManifestError encode_world_manifest(
    const WorldManifest& manifest,
    std::span<const WorldRegionDescriptor> regions,
    std::span<std::byte> output) noexcept {
    if (regions.size() > kMaximumWorldRegionDescriptors) {
        return WorldManifestError::TooManyRegions;
    }
    const WorldManifestError manifest_error = validate_manifest(manifest);
    if (manifest_error != WorldManifestError::None) return manifest_error;
    for (std::size_t index = 0U; index < regions.size(); ++index) {
        const WorldManifestError region_error = validate_region(regions[index], manifest.snapshot_revision);
        if (region_error != WorldManifestError::None) return region_error;
        if (index > 0U && !region_less(regions[index - 1U], regions[index])) {
            return WorldManifestError::RegionOrderViolation;
        }
    }
    const std::size_t required = world_manifest_encoded_size(static_cast<std::uint32_t>(regions.size()));
    if (required == 0U) return WorldManifestError::TooManyRegions;
    if (output.size() < required) return WorldManifestError::OutputTooSmall;

    std::span<std::byte> encoded = output.first(required);
    std::fill(encoded.begin(), encoded.end(), std::byte{0});
    std::byte* header = encoded.data();
    write_u32(header + 0U, kWorldManifestMagic);
    write_u16(header + 4U, kWorldManifestVersion);
    write_u16(header + 6U, static_cast<std::uint16_t>(kWorldManifestHeaderBytes));
    std::memcpy(header + 8U, manifest.world_uuid.data(), manifest.world_uuid.size());
    write_u64(header + 24U, manifest.world_seed);
    write_u64(header + 32U, manifest.snapshot_revision);
    write_u32(header + 40U, manifest.generator_version);
    write_u16(header + 44U, manifest.schema_major);
    write_u16(header + 46U, manifest.schema_minor);
    write_u16(header + 48U, static_cast<std::uint16_t>(kWorldPayloadDescriptorCount));
    write_u16(header + 50U, static_cast<std::uint16_t>(kWorldPayloadDescriptorBytes));
    write_u32(header + 52U, static_cast<std::uint32_t>(regions.size()));
    write_u32(header + kHeaderDirectoryCrcOffset, 0U);
    write_u32(header + kHeaderCrcOffset, 0U);

    for (std::size_t index = 0U; index < manifest.payloads.size(); ++index) {
        encode_payload(manifest.payloads[index],
            encoded.data() + kPayloadDirectoryOffset + index * kWorldPayloadDescriptorBytes);
    }
    for (std::size_t index = 0U; index < regions.size(); ++index) {
        encode_region(regions[index], encoded.data() + kRegionDirectoryOffset
            + index * kWorldRegionDescriptorBytes);
    }

    const std::span<const std::byte> directory = std::span<const std::byte>{encoded}.subspan(
        kWorldManifestHeaderBytes, required - kWorldManifestHeaderBytes);
    write_u32(header + kHeaderDirectoryCrcOffset, crc32c(directory));
    write_u32(header + kHeaderCrcOffset, header_crc(encoded.first(kWorldManifestHeaderBytes)));
    return WorldManifestError::None;
}

WorldManifestError decode_world_manifest(
    std::span<const std::byte> bytes,
    WorldManifest& output,
    std::span<WorldRegionDescriptor> region_output,
    std::uint32_t& decoded_region_count) noexcept {
    if (bytes.size() < kWorldManifestHeaderBytes) return WorldManifestError::InputSizeMismatch;
    const std::byte* header = bytes.data();
    if (read_u32(header + 0U) != kWorldManifestMagic) return WorldManifestError::BadMagic;
    if (read_u16(header + 4U) != kWorldManifestVersion) return WorldManifestError::UnsupportedVersion;
    if (read_u16(header + 6U) != kWorldManifestHeaderBytes
        || read_u16(header + 48U) != kWorldPayloadDescriptorCount
        || read_u16(header + 50U) != kWorldPayloadDescriptorBytes) {
        return WorldManifestError::InvalidHeader;
    }

    const std::uint32_t region_count = read_u32(header + 52U);
    if (region_count > kMaximumWorldRegionDescriptors) return WorldManifestError::TooManyRegions;
    const std::size_t required = world_manifest_encoded_size(region_count);
    if (required == 0U || bytes.size() != required) return WorldManifestError::InputSizeMismatch;
    if (region_output.size() < region_count) return WorldManifestError::RegionOutputTooSmall;
    if (read_u32(header + kHeaderCrcOffset) != header_crc(bytes.first(kWorldManifestHeaderBytes))) {
        return WorldManifestError::BadHeaderChecksum;
    }
    const std::span<const std::byte> directory = bytes.subspan(
        kWorldManifestHeaderBytes, required - kWorldManifestHeaderBytes);
    if (read_u32(header + kHeaderDirectoryCrcOffset) != crc32c(directory)) {
        return WorldManifestError::BadDirectoryChecksum;
    }

    WorldManifest candidate{};
    std::memcpy(candidate.world_uuid.data(), header + 8U, candidate.world_uuid.size());
    candidate.world_seed = read_u64(header + 24U);
    candidate.snapshot_revision = read_u64(header + 32U);
    candidate.generator_version = read_u32(header + 40U);
    candidate.schema_major = read_u16(header + 44U);
    candidate.schema_minor = read_u16(header + 46U);
    for (std::size_t index = 0U; index < candidate.payloads.size(); ++index) {
        const WorldManifestError payload_error = decode_payload(
            bytes.data() + kPayloadDirectoryOffset + index * kWorldPayloadDescriptorBytes,
            index, candidate.payloads[index]);
        if (payload_error != WorldManifestError::None) return payload_error;
    }
    const WorldManifestError manifest_error = validate_manifest(candidate);
    if (manifest_error != WorldManifestError::None) return manifest_error;

    WorldRegionDescriptor previous{};
    for (std::uint32_t index = 0U; index < region_count; ++index) {
        const std::byte* source = bytes.data() + kRegionDirectoryOffset
            + static_cast<std::size_t>(index) * kWorldRegionDescriptorBytes;
        if (read_u16(source + 2U) != 0U) return WorldManifestError::InvalidRegionDescriptor;
        const WorldRegionDescriptor region = decode_region(source);
        const WorldManifestError region_error = validate_region(region, candidate.snapshot_revision);
        if (region_error != WorldManifestError::None) return region_error;
        if (index > 0U && !region_less(previous, region)) {
            return WorldManifestError::RegionOrderViolation;
        }
        previous = region;
    }

    // All failure conditions have been checked. Only now publish decoded data.
    for (std::uint32_t index = 0U; index < region_count; ++index) {
        const std::byte* source = bytes.data() + kRegionDirectoryOffset
            + static_cast<std::size_t>(index) * kWorldRegionDescriptorBytes;
        region_output[index] = decode_region(source);
    }
    output = candidate;
    decoded_region_count = region_count;
    return WorldManifestError::None;
}

} // namespace mineshaft::persistence
