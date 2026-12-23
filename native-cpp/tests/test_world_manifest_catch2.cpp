#include "mineshaft/persistence/world_manifest.hpp"
#include "mineshaft/persistence/region_codec.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

using namespace mineshaft::persistence;

namespace {
WorldManifest make_manifest() {
    WorldManifest manifest{};
    for (std::size_t index = 0U; index < manifest.world_uuid.size(); ++index) {
        manifest.world_uuid[index] = static_cast<std::byte>(index + 1U);
    }
    manifest.world_seed = 0x123456789ABCDEF0ULL;
    manifest.snapshot_revision = 8U;
    manifest.generator_version = 2U;
    manifest.schema_major = 1U;
    manifest.schema_minor = 3U;
    manifest.payloads = {{
        {WorldPayloadKind::Player, 1U, 0U, 64U, 64U, 0x1234U},
        {WorldPayloadKind::Entities, 1U, 1U, 256U, 256U, 0x5678U},
        {WorldPayloadKind::BlockEntities, 1U, 0U, 0U, 0U, 0U}}};
    return manifest;
}

std::array<WorldRegionDescriptor, 2> make_regions() {
    return {{{0U, -1, -2, 7U, 25'000U, 0xAABBCCDDU},
             {1U, 3, 4, 8U, 30'000U, 0x11223344U}}};
}
}

TEST_CASE("World manifest round-trips deterministic world and region metadata", "[persistence][world-manifest]") {
    const WorldManifest manifest = make_manifest();
    const auto regions = make_regions();
    const std::size_t size = world_manifest_encoded_size(static_cast<std::uint32_t>(regions.size()));
    REQUIRE(size == kWorldManifestHeaderBytes + kWorldManifestFixedDirectoryBytes
        + regions.size() * kWorldRegionDescriptorBytes);

    std::array<std::byte, 512U> encoded{};
    std::array<std::byte, 512U> encoded_again{};
    REQUIRE(encode_world_manifest(manifest, regions, encoded) == WorldManifestError::None);
    REQUIRE(encode_world_manifest(manifest, regions, encoded_again) == WorldManifestError::None);
    CHECK(std::equal(encoded.begin(), encoded.begin() + static_cast<std::ptrdiff_t>(size), encoded_again.begin()));

    WorldManifest decoded{};
    std::array<WorldRegionDescriptor, 2> decoded_regions{};
    std::uint32_t decoded_count = 0U;
    REQUIRE(decode_world_manifest(std::span<const std::byte>{encoded}.first(size),
        decoded, decoded_regions, decoded_count) == WorldManifestError::None);
    CHECK(decoded.world_uuid == manifest.world_uuid);
    CHECK(decoded.world_seed == manifest.world_seed);
    CHECK(decoded.snapshot_revision == manifest.snapshot_revision);
    CHECK(decoded.generator_version == manifest.generator_version);
    CHECK(decoded.payloads[1].payload_crc32c == manifest.payloads[1].payload_crc32c);
    CHECK(decoded.payloads[2].stored_bytes == 0U);
    CHECK(decoded_count == regions.size());
    CHECK(decoded_regions[0].region_x == -1);
    CHECK(decoded_regions[1].dimension == 1U);
}

TEST_CASE("World manifest CRCs and output guarantees reject corrupt data", "[persistence][world-manifest]") {
    const WorldManifest manifest = make_manifest();
    const auto regions = make_regions();
    const std::size_t size = world_manifest_encoded_size(static_cast<std::uint32_t>(regions.size()));
    std::array<std::byte, 512U> encoded{};
    REQUIRE(encode_world_manifest(manifest, regions, encoded) == WorldManifestError::None);

    WorldManifest preserved{};
    preserved.snapshot_revision = 777U;
    std::array<WorldRegionDescriptor, 1> too_small{};
    too_small[0].region_x = 99;
    std::uint32_t count = 555U;
    CHECK(decode_world_manifest(std::span<const std::byte>{encoded}.first(size),
        preserved, too_small, count) == WorldManifestError::RegionOutputTooSmall);
    CHECK(preserved.snapshot_revision == 777U);
    CHECK(too_small[0].region_x == 99);
    CHECK(count == 555U);

    auto bad_header = encoded;
    bad_header[24U] ^= std::byte{0x01};
    std::array<WorldRegionDescriptor, 2> output_regions{};
    CHECK(decode_world_manifest(std::span<const std::byte>{bad_header}.first(size),
        preserved, output_regions, count) == WorldManifestError::BadHeaderChecksum);
    CHECK(preserved.snapshot_revision == 777U);

    auto bad_directory = encoded;
    bad_directory[kWorldManifestHeaderBytes + 8U] ^= std::byte{0x01};
    CHECK(decode_world_manifest(std::span<const std::byte>{bad_directory}.first(size),
        preserved, output_regions, count) == WorldManifestError::BadDirectoryChecksum);
    CHECK(preserved.snapshot_revision == 777U);
}

TEST_CASE("World manifest rejects invalid identities, payload layouts and region order", "[persistence][world-manifest]") {
    const auto regions = make_regions();
    auto manifest = make_manifest();
    std::array<std::byte, 512U> encoded{};

    manifest.world_uuid.fill(std::byte{0});
    CHECK(encode_world_manifest(manifest, regions, encoded) == WorldManifestError::InvalidUuid);
    manifest = make_manifest();
    manifest.payloads[0].stored_bytes += 1U;
    CHECK(encode_world_manifest(manifest, regions, encoded) == WorldManifestError::UnsupportedPayloadEncoding);
    manifest = make_manifest();
    auto duplicate = regions;
    duplicate[1] = duplicate[0];
    CHECK(encode_world_manifest(manifest, duplicate, encoded) == WorldManifestError::RegionOrderViolation);
    auto future = regions;
    future[0].saved_revision = manifest.snapshot_revision + 1U;
    CHECK(encode_world_manifest(manifest, future, encoded) == WorldManifestError::RevisionOutOfRange);
}

TEST_CASE("World manifest parser requires exact bounded input sizes", "[persistence][world-manifest]") {
    const WorldManifest manifest = make_manifest();
    const auto regions = make_regions();
    const std::size_t size = world_manifest_encoded_size(static_cast<std::uint32_t>(regions.size()));
    std::array<std::byte, 512U> encoded{};
    REQUIRE(encode_world_manifest(manifest, regions, encoded) == WorldManifestError::None);
    WorldManifest decoded{};
    std::array<WorldRegionDescriptor, 2> decoded_regions{};
    std::uint32_t count = 0U;
    CHECK(world_manifest_encoded_size(kMaximumWorldRegionDescriptors + 1U) == 0U);
    CHECK(decode_world_manifest(std::span<const std::byte>{encoded}.first(size - 1U),
        decoded, decoded_regions, count) == WorldManifestError::InputSizeMismatch);
    CHECK(decode_world_manifest(std::span<const std::byte>{encoded}.first(size + 1U),
        decoded, decoded_regions, count) == WorldManifestError::InputSizeMismatch);
}

TEST_CASE("Empty world manifests use fixed payload ordering and require full region images", "[persistence][world-manifest]") {
    WorldManifest empty{};
    empty.world_uuid[0] = std::byte{0x01};
    std::array<std::byte, kWorldManifestHeaderBytes + kWorldManifestFixedDirectoryBytes> encoded{};
    REQUIRE(encode_world_manifest(empty, std::span<const WorldRegionDescriptor>{}, encoded)
        == WorldManifestError::None);
    WorldManifest decoded{};
    std::uint32_t count = 99U;
    REQUIRE(decode_world_manifest(encoded, decoded, std::span<WorldRegionDescriptor>{}, count)
        == WorldManifestError::None);
    CHECK(count == 0U);
    CHECK(decoded.payloads[0].kind == WorldPayloadKind::Player);
    CHECK(decoded.payloads[1].kind == WorldPayloadKind::Entities);
    CHECK(decoded.payloads[2].kind == WorldPayloadKind::BlockEntities);

    const WorldRegionDescriptor too_small{0U, 0, 0, 0U, kRegionMetadataBytes - 1U, 0U};
    CHECK(encode_world_manifest(decoded, std::span<const WorldRegionDescriptor>{&too_small, 1U}, encoded)
        == WorldManifestError::InvalidRegionDescriptor);
}
