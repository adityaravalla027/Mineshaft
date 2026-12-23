#include "mineshaft/persistence/region_file.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

using namespace mineshaft::persistence;

namespace {
struct Fault final { RegionFileFaultPoint point; };
bool fail_at(RegionFileFaultPoint point, void* context) noexcept {
    return point == static_cast<Fault*>(context)->point;
}
}

TEST_CASE("Region file save is atomic and has a validated recovery copy", "[persistence][region]") {
    const auto name = std::string{"mineshaft-region-catch2-"}
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto root = std::filesystem::temp_directory_path() / name;
    const auto file = root / "r.0.0.mrgn";
    const std::array<std::byte, 4> old_payload{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}};
    const std::array<std::byte, 3> new_payload{std::byte{9}, std::byte{8}, std::byte{7}};
    const RegionChunkInput old_chunk{0U, 1U, old_payload};
    const RegionChunkInput new_chunk{1U, 2U, new_payload};

    REQUIRE(RegionFileStore::write_atomic(file, RegionIdentity{0, 0, 0U, 1U},
        std::span<const RegionChunkInput>{&old_chunk, 1U}));
    REQUIRE(RegionFileStore::write_atomic(file, RegionIdentity{0, 0, 0U, 2U},
        std::span<const RegionChunkInput>{&new_chunk, 1U}));
    CHECK(RegionFileStore::write_atomic(file, RegionIdentity{0, 0, 0U, 1U},
        std::span<const RegionChunkInput>{&old_chunk, 1U}).error == RegionFileError::StaleRevision);
    CHECK(RegionFileStore::write_atomic(file, RegionIdentity{0, 0, 0U, 2U},
        std::span<const RegionChunkInput>{&new_chunk, 1U}));
    CHECK(RegionFileStore::write_atomic(file, RegionIdentity{0, 0, 0U, 2U},
        std::span<const RegionChunkInput>{&old_chunk, 1U}).error == RegionFileError::RevisionConflict);

    Fault fault{RegionFileFaultPoint::AfterTemporaryFileSynced};
    RegionFileOptions injected{};
    injected.fault_hook = fail_at;
    injected.fault_context = &fault;
    REQUIRE(RegionFileStore::write_atomic(file, RegionIdentity{0, 0, 0U, 3U},
        std::span<const RegionChunkInput>{&new_chunk, 1U}, injected).error == RegionFileError::InjectedFailure);

    {
        std::fstream output(file, std::ios::binary | std::ios::in | std::ios::out);
        REQUIRE(output.good());
        const char corrupt = 0;
        output.seekp(0);
        output.write(&corrupt, 1);
        output.flush();
        REQUIRE(output.good());
    }
    LoadedRegion loaded{};
    const auto result = RegionFileStore::read_with_recovery(file, loaded);
    REQUIRE(result);
    CHECK(loaded.recovered_from_backup);
    CHECK(loaded.metadata.identity.saved_revision == 1U);
    REQUIRE(loaded.chunks.size() == 1U);
    CHECK(loaded.chunks.front().payload == std::vector<std::byte>(old_payload.begin(), old_payload.end()));

    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
}
