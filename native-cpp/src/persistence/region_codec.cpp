#include "mineshaft/persistence/region_codec.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <limits>

namespace mineshaft::persistence {
namespace {

struct RecordRange final {
    std::uint64_t begin{};
    std::uint64_t end{};
};

[[nodiscard]] constexpr std::uint16_t read_u16(const std::byte* data) noexcept {
    return static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[0]))
        | static_cast<std::uint16_t>(static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[1])) << 8U);
}

[[nodiscard]] constexpr std::uint32_t read_u32(const std::byte* data) noexcept {
    std::uint32_t value = 0U;
    for (unsigned int i = 0U; i < 4U; ++i) {
        value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[i])) << (i * 8U);
    }
    return value;
}

[[nodiscard]] constexpr std::uint64_t read_u64(const std::byte* data) noexcept {
    std::uint64_t value = 0U;
    for (unsigned int i = 0U; i < 8U; ++i) {
        value |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(data[i])) << (i * 8U);
    }
    return value;
}

constexpr void write_u16(std::byte* data, std::uint16_t value) noexcept {
    data[0] = static_cast<std::byte>(value & 0xFFU);
    data[1] = static_cast<std::byte>((value >> 8U) & 0xFFU);
}

constexpr void write_u32(std::byte* data, std::uint32_t value) noexcept {
    for (unsigned int i = 0U; i < 4U; ++i) {
        data[i] = static_cast<std::byte>((value >> (i * 8U)) & 0xFFU);
    }
}

constexpr void write_u64(std::byte* data, std::uint64_t value) noexcept {
    for (unsigned int i = 0U; i < 8U; ++i) {
        data[i] = static_cast<std::byte>((value >> (i * 8U)) & 0xFFU);
    }
}

[[nodiscard]] constexpr std::uint32_t pack_schema_flags() noexcept {
    return kRegionSchemaFlagsV1;
}

[[nodiscard]] bool is_empty(const RegionDirectoryEntry& entry) noexcept {
    return entry.offset == 0U && entry.stored_bytes == 0U && entry.raw_bytes == 0U
        && entry.payload_crc32c == 0U && entry.schema_flags == 0U;
}

[[nodiscard]] bool add_overflow(std::uint64_t left, std::uint64_t right,
                                std::uint64_t& result) noexcept {
    if (right > std::numeric_limits<std::uint64_t>::max() - left) return true;
    result = left + right;
    return false;
}

[[nodiscard]] RegionCodecError validate_entry(const RegionDirectoryEntry& entry,
                                               std::uint64_t& end) noexcept {
    if (is_empty(entry)) return RegionCodecError::None;
    if (entry.offset < kRegionMetadataBytes || entry.schema_flags != pack_schema_flags()
        || entry.stored_bytes != entry.raw_bytes) {
        return entry.schema_flags != pack_schema_flags()
            ? RegionCodecError::UnsupportedSchemaOrCompression
            : RegionCodecError::InvalidDirectoryEntry;
    }
    std::uint64_t after_header = 0U;
    if (add_overflow(entry.offset, kChunkRecordHeaderBytes, after_header)
        || add_overflow(after_header, entry.stored_bytes, end)) {
        return RegionCodecError::OffsetOverflow;
    }
    return RegionCodecError::None;
}

[[nodiscard]] RegionCodecError validate_entries(const RegionMetadata& metadata,
                                                 std::uint64_t file_size,
                                                 bool check_file_bounds) noexcept {
    std::array<RecordRange, kRegionChunkCount> ranges{};
    std::size_t count = 0U;
    for (const RegionDirectoryEntry& entry : metadata.entries) {
        if (is_empty(entry)) continue;
        std::uint64_t end = 0U;
        const RegionCodecError error = validate_entry(entry, end);
        if (error != RegionCodecError::None) return error;
        if (check_file_bounds && end > file_size) return RegionCodecError::RecordOutOfBounds;
        ranges[count++] = RecordRange{entry.offset, end};
    }
    std::sort(ranges.begin(), ranges.begin() + static_cast<std::ptrdiff_t>(count),
              [](const RecordRange& left, const RecordRange& right) {
                  return left.begin < right.begin;
              });
    for (std::size_t i = 1U; i < count; ++i) {
        if (ranges[i].begin < ranges[i - 1U].end) return RegionCodecError::OverlappingRecords;
    }
    return RegionCodecError::None;
}

[[nodiscard]] std::uint32_t header_crc(std::span<const std::byte> header) noexcept {
    std::array<std::byte, kRegionHeaderBytes> copy{};
    std::memcpy(copy.data(), header.data(), copy.size());
    std::fill(copy.begin() + static_cast<std::ptrdiff_t>(kRegionHeaderChecksumOffset),
              copy.begin() + static_cast<std::ptrdiff_t>(kRegionDirectoryChecksumOffset), std::byte{0});
    return crc32c(copy);
}

[[nodiscard]] std::uint32_t record_header_crc(std::span<const std::byte> header) noexcept {
    return crc32c(header.first(20U));
}

} // namespace

std::uint32_t crc32c(std::span<const std::byte> bytes) noexcept {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const std::byte byte : bytes) {
        crc ^= std::to_integer<std::uint8_t>(byte);
        for (unsigned int bit = 0U; bit < 8U; ++bit) {
            const std::uint32_t mask = 0U - (crc & 1U);
            crc = (crc >> 1U) ^ (0x82F63B78U & mask);
        }
    }
    return ~crc;
}

std::optional<std::uint16_t> region_local_index(std::uint32_t local_x,
                                                std::uint32_t local_z) noexcept {
    if (local_x >= kRegionSide || local_z >= kRegionSide) return std::nullopt;
    return static_cast<std::uint16_t>(local_x + static_cast<std::uint32_t>(kRegionSide) * local_z);
}

RegionCodecError encode_region_metadata(const RegionMetadata& metadata,
                                        std::span<std::byte> output) noexcept {
    if (output.size() < kRegionMetadataBytes) return RegionCodecError::OutputTooSmall;
    const RegionCodecError entries_error = validate_entries(metadata,
        std::numeric_limits<std::uint64_t>::max(), false);
    if (entries_error != RegionCodecError::None) return entries_error;

    std::span<std::byte> prefix = output.first(kRegionMetadataBytes);
    std::fill(prefix.begin(), prefix.end(), std::byte{0});
    std::byte* header = prefix.data();
    write_u32(header + 0U, kRegionMagic);
    write_u16(header + 4U, kRegionFormatVersion);
    write_u16(header + 6U, static_cast<std::uint16_t>(kRegionHeaderBytes));
    write_u64(header + 8U, static_cast<std::uint64_t>(metadata.identity.region_x));
    write_u64(header + 16U, static_cast<std::uint64_t>(metadata.identity.region_z));
    write_u16(header + 24U, metadata.identity.dimension);
    write_u16(header + 26U, 0U);
    write_u16(header + 28U, static_cast<std::uint16_t>(kRegionChunkCount));
    write_u16(header + 30U, static_cast<std::uint16_t>(kRegionDirectoryEntryBytes));
    write_u64(header + 32U, metadata.identity.saved_revision);
    write_u64(header + 40U, static_cast<std::uint64_t>(kRegionHeaderBytes));
    write_u64(header + 48U, static_cast<std::uint64_t>(kRegionMetadataBytes));
    write_u32(header + 56U, 0U);
    write_u32(header + kRegionDirectoryChecksumOffset, 0U);

    std::byte* directory = prefix.data() + kRegionHeaderBytes;
    for (std::size_t index = 0U; index < kRegionChunkCount; ++index) {
        const RegionDirectoryEntry& entry = metadata.entries[index];
        std::byte* destination = directory + index * kRegionDirectoryEntryBytes;
        write_u64(destination + 0U, entry.offset);
        write_u32(destination + 8U, entry.stored_bytes);
        write_u32(destination + 12U, entry.raw_bytes);
        write_u32(destination + 16U, entry.payload_crc32c);
        write_u32(destination + 20U, entry.schema_flags);
    }
    const std::span<const std::byte> directory_bytes = prefix.subspan(
        kRegionHeaderBytes, kRegionDirectoryBytes);
    write_u32(header + kRegionDirectoryChecksumOffset, crc32c(directory_bytes));
    write_u32(header + kRegionHeaderChecksumOffset, header_crc(prefix.first(kRegionHeaderBytes)));
    return RegionCodecError::None;
}

RegionCodecError decode_region_metadata(std::span<const std::byte> metadata_bytes,
                                        std::uint64_t complete_file_size,
                                        RegionMetadata& output) noexcept {
    if (metadata_bytes.size() < kRegionMetadataBytes) return RegionCodecError::InputTooSmall;
    if (complete_file_size < kRegionMetadataBytes) return RegionCodecError::RecordOutOfBounds;
    const std::span<const std::byte> prefix = metadata_bytes.first(kRegionMetadataBytes);
    const std::byte* header = prefix.data();
    if (read_u32(header) != kRegionMagic) return RegionCodecError::BadMagic;
    const std::uint16_t format_version = read_u16(header + 4U);
    if (format_version != kRegionFormatVersionV1 && format_version != kRegionFormatVersion) {
        return RegionCodecError::UnsupportedVersion;
    }
    if (read_u16(header + 6U) != kRegionHeaderBytes
        || read_u16(header + 26U) != 0U
        || read_u16(header + 28U) != kRegionChunkCount
        || read_u16(header + 30U) != kRegionDirectoryEntryBytes
        || read_u64(header + 40U) != kRegionHeaderBytes
        || read_u64(header + 48U) != kRegionMetadataBytes) {
        return RegionCodecError::InvalidHeader;
    }
    if (format_version == kRegionFormatVersionV1) {
        for (std::size_t i = kRegionDirectoryChecksumOffset; i < kRegionHeaderBytes; ++i) {
            if (header[i] != std::byte{0}) return RegionCodecError::ReservedBitsNonZero;
        }
    }
    if (read_u32(header + kRegionHeaderChecksumOffset) != header_crc(prefix.first(kRegionHeaderBytes))) {
        return RegionCodecError::BadHeaderChecksum;
    }
    if (format_version == kRegionFormatVersion) {
        const std::span<const std::byte> directory_bytes = prefix.subspan(
            kRegionHeaderBytes, kRegionDirectoryBytes);
        if (read_u32(header + kRegionDirectoryChecksumOffset) != crc32c(directory_bytes)) {
            return RegionCodecError::BadDirectoryChecksum;
        }
    }

    RegionMetadata candidate{};
    candidate.identity.region_x = std::bit_cast<std::int64_t>(read_u64(header + 8U));
    candidate.identity.region_z = std::bit_cast<std::int64_t>(read_u64(header + 16U));
    candidate.identity.dimension = read_u16(header + 24U);
    candidate.identity.saved_revision = read_u64(header + 32U);

    const std::byte* directory = prefix.data() + kRegionHeaderBytes;
    for (std::size_t index = 0U; index < kRegionChunkCount; ++index) {
        const std::byte* source = directory + index * kRegionDirectoryEntryBytes;
        candidate.entries[index] = RegionDirectoryEntry{
            read_u64(source + 0U), read_u32(source + 8U), read_u32(source + 12U),
            read_u32(source + 16U), read_u32(source + 20U)};
    }
    const RegionCodecError entries_error = validate_entries(candidate, complete_file_size, true);
    if (entries_error != RegionCodecError::None) return entries_error;
    output = candidate;
    return RegionCodecError::None;
}

RegionCodecError encode_chunk_record(std::uint32_t generation,
                                     std::span<const std::byte> payload,
                                     std::span<std::byte> output,
                                     std::uint32_t& written_bytes) noexcept {
    if (payload.size() > std::numeric_limits<std::uint32_t>::max()
        || payload.size() > std::numeric_limits<std::uint32_t>::max() - kChunkRecordHeaderBytes) {
        return RegionCodecError::PayloadTooLarge;
    }
    const std::size_t total = kChunkRecordHeaderBytes + payload.size();
    if (output.size() < total) return RegionCodecError::OutputTooSmall;
    std::byte* destination = output.data();
    // Move payload first to support caller spans that overlap the output buffer.
    if (!payload.empty()) {
        std::memmove(destination + kChunkRecordHeaderBytes, payload.data(), payload.size());
    }
    write_u32(destination + 0U, kChunkRecordMagic);
    write_u16(destination + 4U, kChunkRecordVersion);
    write_u16(destination + 6U, static_cast<std::uint16_t>(kChunkRecordHeaderBytes));
    write_u32(destination + 8U, generation);
    write_u32(destination + 12U, static_cast<std::uint32_t>(payload.size()));
    const std::span<const std::byte> stored_payload{destination + kChunkRecordHeaderBytes, payload.size()};
    write_u32(destination + 16U, crc32c(stored_payload));
    write_u32(destination + 20U, record_header_crc(std::span<const std::byte>{destination, kChunkRecordHeaderBytes}));
    written_bytes = static_cast<std::uint32_t>(total);
    return RegionCodecError::None;
}

RegionCodecError decode_chunk_record(std::span<const std::byte> record,
                                     const RegionDirectoryEntry& directory_entry,
                                     std::span<std::byte> output,
                                     std::uint32_t& generation) noexcept {
    std::uint64_t expected_end = 0U;
    const RegionCodecError directory_error = validate_entry(directory_entry, expected_end);
    (void)expected_end;
    if (directory_error != RegionCodecError::None || is_empty(directory_entry)) {
        return RegionCodecError::InvalidDirectoryEntry;
    }
    const std::size_t payload_bytes = directory_entry.stored_bytes;
    const std::size_t total_bytes = kChunkRecordHeaderBytes + payload_bytes;
    if (record.size() != total_bytes) return RegionCodecError::PayloadSizeMismatch;
    if (output.size() < directory_entry.raw_bytes) return RegionCodecError::OutputTooSmall;

    const std::byte* header = record.data();
    if (read_u32(header + 0U) != kChunkRecordMagic
        || read_u16(header + 4U) != kChunkRecordVersion
        || read_u16(header + 6U) != kChunkRecordHeaderBytes
        || read_u32(header + 12U) != directory_entry.raw_bytes) {
        return RegionCodecError::BadRecordHeader;
    }
    if (read_u32(header + 20U) != record_header_crc(record.first(kChunkRecordHeaderBytes))) {
        return RegionCodecError::BadRecordChecksum;
    }
    const std::span<const std::byte> payload = record.subspan(kChunkRecordHeaderBytes, payload_bytes);
    const std::uint32_t payload_crc = crc32c(payload);
    if (payload_crc != read_u32(header + 16U) || payload_crc != directory_entry.payload_crc32c) {
        return RegionCodecError::BadPayloadChecksum;
    }
    if (!payload.empty()) std::memmove(output.data(), payload.data(), payload.size());
    generation = read_u32(header + 8U);
    return RegionCodecError::None;
}

} // namespace mineshaft::persistence
