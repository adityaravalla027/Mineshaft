#include <catch2/catch_test_macros.hpp>

#include "mineshaft/world/stable_hash.hpp"

using namespace mineshaft;
using namespace mineshaft::world;

TEST_CASE("Column hashing is canonical, versioned and independent of palette encoding", "[world][hash]") {
    SubChunkPool pool;
    ChunkColumn empty{{-2, 5}, pool};

    CHECK(hash_column_state(empty, DimensionId{0U}) == 0x15E2AC2BDCC70D16ULL);
    CHECK(hash_column_state(empty, DimensionId{0U}) == hash_column_state(empty, DimensionId{0U}));
    CHECK(hash_column_state(empty, DimensionId{0U}) != hash_column_state(empty, DimensionId{1U}));

    ChunkColumn compactable{{-2, 5}, pool, BlockStateId{1U}};
    ChunkColumn canonical{{-2, 5}, pool, BlockStateId{1U}};
    auto* a = compactable.section(0U);
    auto* b = canonical.section(0U);
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);

    for (std::uint32_t index = 0U; index < 15U; ++index) {
        REQUIRE(a->set(index, static_cast<BlockStateId>(index + 2U)));
        REQUIRE(b->set(index, static_cast<BlockStateId>(index + 2U)));
    }
    REQUIRE(a->set(15U, BlockStateId{17U}));
    REQUIRE(a->set(15U, BlockStateId{1U}));
    CHECK(a->bits_per_entry() == 8U);
    CHECK(hash_column_state(compactable, DimensionId{0U}) == hash_column_state(canonical, DimensionId{0U}));
    REQUIRE(a->compact());
    CHECK(a->bits_per_entry() == 4U);
    CHECK(hash_column_state(compactable, DimensionId{0U}) == hash_column_state(canonical, DimensionId{0U}));

    const auto before_edit = hash_column_state(canonical, DimensionId{0U});
    REQUIRE(b->set(4095U, BlockStateId{99U}));
    CHECK(hash_column_state(canonical, DimensionId{0U}) != before_edit);

    ChunkColumn different_position{{-1, 5}, pool};
    CHECK(hash_column_state(different_position, DimensionId{0U}) != hash_column_state(empty, DimensionId{0U}));
}
