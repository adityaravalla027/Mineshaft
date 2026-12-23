#include "mineshaft/persistence/region_codec.hpp"

#include <algorithm>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

#include <catch2/catch_test_macros.hpp>

using namespace mineshaft::persistence;

TEST_CASE("CRC32C and region slot indexing are stable", "[persistence][codec]") {
    constexpr std::array<std::byte, 9> vector{
        std::byte{'1'}, std::byte{'2'}, std::byte{'3'}, std::byte{'4'}, std::byte{'5'},
        std::byte{'6'}, std::byte{'7'}, std::byte{'8'}, std::byte{'9'}};
    CHECK(crc32c(vector) == 0xE3069283U);
    CHECK(region_local_index(0U, 0U) == 0U);
    CHECK(region_local_index(31U, 31U) == 1023U);
    CHECK_FALSE(region_local_index(32U, 0U).has_value());
}

TEST_CASE("Region metadata and raw chunk records round trip", "[persistence][codec]") {
    constexpr std::array<std::byte, 4> payload{
        std::byte{0x11}, std::byte{0x22}, std::byte{0x33}, std::byte{0x44}};
    std::array<std::byte, kChunkRecordHeaderBytes + payload.size()> record{};
    std::uint32_t record_bytes = 0U;
    REQUIRE(encode_chunk_record(17U, payload, record, record_bytes) == RegionCodecError::None);
    CHECK(record_bytes == record.size());

    RegionMetadata source{};
    source.identity = RegionIdentity{std::numeric_limits<std::int64_t>::min(),
        std::numeric_limits<std::int64_t>::max(), 3U, 55U};
    const auto slot = region_local_index(4U, 9U);
    REQUIRE(slot.has_value());
    source.entries[*slot] = RegionDirectoryEntry{kRegionMetadataBytes,
        static_cast<std::uint32_t>(payload.size()), static_cast<std::uint32_t>(payload.size()),
        crc32c(payload), kRegionSchemaFlagsV1};

    std::array<std::byte, kRegionMetadataBytes> bytes{};
    REQUIRE(encode_region_metadata(source, bytes) == RegionCodecError::None);
    CHECK(std::to_integer<std::uint8_t>(bytes[4U]) == kRegionFormatVersion);
    RegionMetadata decoded{};
    REQUIRE(decode_region_metadata(bytes, kRegionMetadataBytes + record.size(), decoded)
        == RegionCodecError::None);
    CHECK(decoded.identity.region_x == std::numeric_limits<std::int64_t>::min());
    CHECK(decoded.identity.region_z == std::numeric_limits<std::int64_t>::max());
    CHECK(decoded.identity.dimension == 3U);
    CHECK(decoded.identity.saved_revision == 55U);
    CHECK(decoded.entries[*slot].payload_crc32c == crc32c(payload));

    std::array<std::byte, payload.size()> restored{};
    std::uint32_t generation = 0U;
    CHECK(decode_chunk_record(record, decoded.entries[*slot], restored, generation)
        == RegionCodecError::None);
    CHECK(generation == 17U);
    CHECK(restored == payload);
}

TEST_CASE("Region codec rejects corruption, overflow and overlapping records", "[persistence][codec]") {
    constexpr std::array<std::byte, 3> payload{
        std::byte{0xA1}, std::byte{0xB2}, std::byte{0xC3}};
    RegionMetadata source{};
    const auto first = region_local_index(0U, 0U);
    const auto second = region_local_index(1U, 0U);
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    source.entries[*first] = RegionDirectoryEntry{kRegionMetadataBytes, 3U, 3U,
        crc32c(payload), kRegionSchemaFlagsV1};
    source.entries[*second] = source.entries[*first];
    std::array<std::byte, kRegionMetadataBytes> metadata{};
    CHECK(encode_region_metadata(source, metadata) == RegionCodecError::OverlappingRecords);

    source.entries[*second] = RegionDirectoryEntry{};
    source.entries[*first].offset = std::numeric_limits<std::uint64_t>::max() - 2U;
    CHECK(encode_region_metadata(source, metadata) == RegionCodecError::OffsetOverflow);

    source.entries[*first].offset = kRegionMetadataBytes;
    REQUIRE(encode_region_metadata(source, metadata) == RegionCodecError::None);
    metadata[56U] ^= std::byte{0x80};
    RegionMetadata output{};
    output.identity.saved_revision = 777U;
    CHECK(decode_region_metadata(metadata, kRegionMetadataBytes + 24U + 3U, output)
        == RegionCodecError::BadHeaderChecksum);
    CHECK(output.identity.saved_revision == 777U);
}

TEST_CASE("Region v2 checksums its directory and reads legacy v1 metadata", "[persistence][codec]") {
    RegionMetadata source{};
    source.identity = RegionIdentity{-7, 19, 2U, 44U};
    const auto slot = region_local_index(3U, 5U);
    REQUIRE(slot.has_value());
    constexpr std::array<std::byte, 2> payload{std::byte{0xAB}, std::byte{0xCD}};
    source.entries[*slot] = RegionDirectoryEntry{kRegionMetadataBytes, 2U, 2U,
        crc32c(payload), kRegionSchemaFlagsV1};

    std::array<std::byte, kRegionMetadataBytes> encoded{};
    REQUIRE(encode_region_metadata(source, encoded) == RegionCodecError::None);
    std::array<std::byte, kRegionMetadataBytes> corrupt_directory = encoded;
    corrupt_directory[kRegionHeaderBytes + static_cast<std::size_t>(*slot)
        * kRegionDirectoryEntryBytes] ^= std::byte{0x01};
    RegionMetadata preserved{};
    preserved.identity.saved_revision = 123U;
    CHECK(decode_region_metadata(corrupt_directory, kRegionMetadataBytes + 26U, preserved)
        == RegionCodecError::BadDirectoryChecksum);
    CHECK(preserved.identity.saved_revision == 123U);
    std::array<std::byte, kRegionMetadataBytes> corrupt_directory_crc_field = encoded;
    corrupt_directory_crc_field[kRegionDirectoryChecksumOffset] ^= std::byte{0x01};
    CHECK(decode_region_metadata(corrupt_directory_crc_field, kRegionMetadataBytes + 26U, preserved)
        == RegionCodecError::BadHeaderChecksum);

    // Rebuild a v1-compatible header from the same directory bytes.
    std::array<std::byte, kRegionMetadataBytes> legacy = encoded;
    legacy[4U] = std::byte{0x01};
    legacy[5U] = std::byte{0x00};
    for (std::size_t i = 56U; i < 64U; ++i) legacy[i] = std::byte{0};
    const std::uint32_t header_crc = crc32c(
        std::span<const std::byte>{legacy}.first(kRegionHeaderBytes));
    for (unsigned int i = 0U; i < 4U; ++i) {
        legacy[56U + i] = static_cast<std::byte>((header_crc >> (i * 8U)) & 0xFFU);
    }
    RegionMetadata decoded_legacy{};
    CHECK(decode_region_metadata(legacy, kRegionMetadataBytes + 26U, decoded_legacy)
        == RegionCodecError::None);
    CHECK(decoded_legacy.identity.region_x == -7);
    CHECK(decoded_legacy.entries[*slot].payload_crc32c == crc32c(payload));
}

TEST_CASE("Chunk payload corruption never modifies caller buffers", "[persistence][codec]") {
    constexpr std::array<std::byte, 5> payload{
        std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}, std::byte{5}};
    std::array<std::byte, kChunkRecordHeaderBytes + payload.size()> record{};
    std::uint32_t written = 0U;
    REQUIRE(encode_chunk_record(2U, payload, record, written) == RegionCodecError::None);
    RegionDirectoryEntry entry{kRegionMetadataBytes, 5U, 5U, crc32c(payload), kRegionSchemaFlagsV1};
    auto overlapping_record = record;
    std::uint32_t overlapping_generation = 0U;
    CHECK(decode_chunk_record(overlapping_record, entry,
        std::span<std::byte>{overlapping_record}.subspan(kChunkRecordHeaderBytes - 2U, payload.size()),
        overlapping_generation) == RegionCodecError::None);
    CHECK(overlapping_generation == 2U);
    CHECK(std::equal(payload.begin(), payload.end(), overlapping_record.begin()
        + static_cast<std::ptrdiff_t>(kChunkRecordHeaderBytes - 2U)));
    record.back() ^= std::byte{0x01};
    std::array<std::byte, payload.size()> output{};
    output.fill(std::byte{0xEE});
    std::uint32_t generation = 91U;
    CHECK(decode_chunk_record(record, entry, output, generation) == RegionCodecError::BadPayloadChecksum);
    CHECK(output.front() == std::byte{0xEE});
    CHECK(generation == 91U);
}
