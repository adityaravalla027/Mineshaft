#include <catch2/catch_test_macros.hpp>
#include "mineshaft/generation/seed.hpp"
#include "mineshaft/world/coordinates.hpp"

#include <array>
#include <cstdint>
#include <limits>

using namespace mineshaft;
using namespace mineshaft::generation;
using namespace mineshaft::world;

TEST_CASE("World block addressing uses floor division at negative boundaries", "[coordinates]") {
    BlockAddress minus_one{};
    REQUIRE(locate_block({-1, -1, -1}, minus_one));
    CHECK(minus_one.chunk.x == -1);
    CHECK(minus_one.chunk.z == -1);
    CHECK(minus_one.section_y == 3U);
    CHECK(minus_one.local_x == 15U);
    CHECK(minus_one.local_y == 15U);
    CHECK(minus_one.local_z == 15U);

    BlockAddress minus_sixteen{};
    REQUIRE(locate_block({-16, -64, -16}, minus_sixteen));
    CHECK(minus_sixteen.chunk.x == -1);
    CHECK(minus_sixteen.local_x == 0U);
    CHECK(minus_sixteen.local_z == 0U);
    CHECK(minus_sixteen.section_y == 0U);
    CHECK(minus_sixteen.local_y == 0U);

    BlockAddress minus_seventeen{};
    REQUIRE(locate_block({-17, -17, -17}, minus_seventeen));
    CHECK(minus_seventeen.chunk.x == -2);
    CHECK(minus_seventeen.local_x == 15U);
    CHECK(minus_seventeen.section_y == 2U);
}

TEST_CASE("World addressing respects the 24-section vertical dimension", "[coordinates]") {
    BlockAddress bottom{};
    REQUIRE(locate_block({0, kWorldMinY, 0}, bottom));
    CHECK(bottom.section_y == 0U);
    CHECK(bottom.local_y == 0U);

    BlockAddress top{};
    REQUIRE(locate_block({0, kWorldMaxY, 0}, top));
    CHECK(top.section_y == 23U);
    CHECK(top.local_y == 15U);

    BlockAddress unchanged{.chunk = {77, 88}, .section_y = 9U, .local_x = 1U, .local_y = 2U, .local_z = 3U};
    const BlockAddress before{unchanged};
    CHECK_FALSE(locate_block({0, static_cast<std::int64_t>(kWorldMinY) - 1, 0}, unchanged));
    CHECK_FALSE(locate_block({0, static_cast<std::int64_t>(kWorldMaxY) + 1, 0}, unchanged));
    CHECK(unchanged == before);
}

TEST_CASE("Local voxel indexing is a bijection for all 4096 cells", "[coordinates]") {
    for (std::uint32_t index = 0U; index < kBlocksPerSubChunkCount; ++index) {
        const auto local = local_from_index(static_cast<std::uint16_t>(index));
        const auto round_trip = local_index(local);
        REQUIRE(round_trip.has_value());
        CHECK(*round_trip == index);
    }
    CHECK_FALSE(local_index({16U, 0U, 0U}).has_value());
    CHECK_FALSE(local_index({0U, 16U, 0U}).has_value());
    CHECK_FALSE(local_index({0U, 0U, 16U}).has_value());
}

TEST_CASE("Block position and address compose at signed 64-bit extremes", "[coordinates]") {
    const std::array<BlockPos, 3> positions{{
        {std::numeric_limits<std::int64_t>::min(), 0, std::numeric_limits<std::int64_t>::min()},
        {std::numeric_limits<std::int64_t>::max(), 0, std::numeric_limits<std::int64_t>::max()},
        {-17, -1, -16},
    }};
    for (const BlockPos position : positions) {
        BlockAddress address{};
        BlockPos restored{};
        REQUIRE(locate_block(position, address));
        REQUIRE(compose_block_position(address, restored));
        CHECK(restored == position);
    }

    BlockAddress invalid{};
    invalid.section_y = kSectionsPerColumn;
    BlockPos output{1, 2, 3};
    const BlockPos output_before{1, 2, 3};
    CHECK_FALSE(compose_block_position(invalid, output));
    CHECK(output == output_before);
}

TEST_CASE("Task seeds are reproducible and domain-separated", "[generation][seed]") {
    const auto baseline = derive_task_seed(42U, 0U, -12, 35, 2U, 0xABCDEFU);
    CHECK(derive_task_seed(42U, 0U, -12, 35, 2U, 0xABCDEFU) == baseline);
    CHECK(derive_task_seed(43U, 0U, -12, 35, 2U, 0xABCDEFU) != baseline);
    CHECK(derive_task_seed(42U, 1U, -12, 35, 2U, 0xABCDEFU) != baseline);
    CHECK(derive_task_seed(42U, 0U, -11, 35, 2U, 0xABCDEFU) != baseline);
    CHECK(derive_task_seed(42U, 0U, -12, 36, 2U, 0xABCDEFU) != baseline);
    CHECK(derive_task_seed(42U, 0U, -12, 35, 3U, 0xABCDEFU) != baseline);
    CHECK(derive_task_seed(42U, 0U, -12, 35, 2U, 0xABCDEEU) != baseline);
    CHECK(derive_task_seed(42U, 0U, std::numeric_limits<std::int64_t>::min(), 35, 2U, 0xABCDEFU) != baseline);
}

TEST_CASE("SplitMix64 stream is stable and bounded sampling is valid", "[generation][rng]") {
    SplitMix64Rng random{0U};
    CHECK(random.next_u64() == 0xE220A8397B1DCDAFULL);
    CHECK_FALSE(random.next_bounded(0U).has_value());

    SplitMix64Rng bounded{0x123456789ABCDEF0ULL};
    for (std::uint64_t i = 0U; i < 10'000U; ++i) {
        const auto value = bounded.next_bounded(7U);
        REQUIRE(value.has_value());
        CHECK(*value < 7U);
        const double unit = bounded.next_unit_double();
        CHECK(unit >= 0.0);
        CHECK(unit < 1.0);
    }
}
