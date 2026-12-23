#include "mineshaft/game/block_registry.hpp"
#include "mineshaft/game/crafting.hpp"
#include "mineshaft/game/mining.hpp"
#include "mineshaft/game/voxel_world.hpp"
#include "mineshaft/generation/terrain_generator.hpp"
#include "mineshaft/persistence/native_save_compat.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace mineshaft;
using namespace mineshaft::game;
using GameItemId = mineshaft::game::ItemId;

TEST_CASE("block registry preserves stable IDs and explicit item mappings") {
    CHECK(block_definitions().size() == kBlockDefinitionCount);
    CHECK(static_cast<BlockStateId>(BlockId::Water) == 7U);
    CHECK(static_cast<BlockStateId>(BlockId::OakLog) == 8U);
    CHECK(static_cast<BlockStateId>(BlockId::OakLeaves) == 9U);
    CHECK(static_cast<BlockStateId>(BlockId::CraftingTable) == 10U);

    BlockStateId state{};
    CHECK(block_state_from_item(GameItemId::OakLog, state));
    CHECK(state == static_cast<BlockStateId>(BlockId::OakLog));
    CHECK(block_state_from_item(GameItemId::CraftingTable, state));
    CHECK(state == static_cast<BlockStateId>(BlockId::CraftingTable));
    CHECK_FALSE(block_state_from_item(GameItemId::OakPlanks, state));
    CHECK_FALSE(block_state_from_item(GameItemId::Cobblestone, state));

    BlockDrop drop{};
    CHECK(block_drop_for_state(static_cast<BlockStateId>(BlockId::OakLog), true, drop));
    CHECK(drop == BlockDrop{GameItemId::OakLog, 1U});
    CHECK_FALSE(block_drop_for_state(static_cast<BlockStateId>(BlockId::OakLog), false, drop));
    CHECK_FALSE(block_drop_for_state(static_cast<BlockStateId>(BlockId::OakLeaves), true, drop));
}

TEST_CASE("oak tree generation is deterministic at negative chunk coordinates") {
    constexpr world::ChunkPos center{-1, 0};
    VoxelWorld first{5U, center};
    VoxelWorld second{5U, center};
    REQUIRE(first.generate());
    REQUIRE(second.generate());
    generation::TerrainGenerator terrain{5U};
    std::uint32_t logs = 0U;
    std::uint32_t leaves = 0U;
    for (std::int64_t z = -32; z < 48; ++z) {
        for (std::int64_t x = -48; x < 32; ++x) {
            const auto surface = terrain.sample(x, z).surface_y;
            for (std::int32_t dy = 1; dy <= 6; ++dy) {
                const auto a = first.get_block(x, surface + dy, z);
                const auto b = second.get_block(x, surface + dy, z);
                CHECK(a == b);
                if (a == static_cast<BlockStateId>(BlockId::OakLog)) ++logs;
                if (a == static_cast<BlockStateId>(BlockId::OakLeaves)) ++leaves;
            }
        }
    }
    CHECK(logs >= 4U);
    CHECK(leaves >= 20U);
    CHECK(first.edits().empty());
}

TEST_CASE("block breaking transaction preserves block when inventory or edit journal rejects commit") {
    constexpr world::ChunkPos center{-1, 0};
    VoxelWorld world{5U, center};
    REQUIRE(world.generate());
    generation::TerrainGenerator terrain{5U};
    std::int64_t log_x = -1;
    std::int64_t log_z = -1;
    std::int32_t log_y = 0;
    for (std::int64_t z = -32; z < 48 && log_x == -1; ++z) {
        for (std::int64_t x = -48; x < 32 && log_x == -1; ++x) {
            const auto surface = terrain.sample(x, z).surface_y;
            for (std::int32_t dy = 1; dy <= 4; ++dy) {
                if (world.get_block(x, surface + dy, z) == static_cast<BlockStateId>(BlockId::OakLog)) {
                    log_x = x; log_z = z; log_y = surface + dy; break;
                }
            }
        }
    }
    REQUIRE(log_x != -1);

    Inventory full{};
    Inventory::SlotArray slots{};
    for (auto& slot : slots) slot = ItemStack{GameItemId::OakLog, 64U, 0U};
    REQUIRE(full.restore(slots, 0U));
    CHECK_FALSE(world.break_block(full, log_x, log_y, log_z,
                                  static_cast<BlockStateId>(BlockId::OakLog), true));
    CHECK(world.get_block(log_x, log_y, log_z) == static_cast<BlockStateId>(BlockId::OakLog));

    Inventory collector{};
    CHECK(world.break_block(collector, log_x, log_y, log_z,
                            static_cast<BlockStateId>(BlockId::OakLog), true));
    CHECK(collector.count(GameItemId::OakLog) == 1U);
    CHECK(world.get_block(log_x, log_y, log_z) == static_cast<BlockStateId>(BlockId::Air));
}

TEST_CASE("crafting table item places a station and station targeting opens 3x3 grid") {
    constexpr world::ChunkPos center{-1, 0};
    VoxelWorld world{5U, center};
    REQUIRE(world.generate());
    generation::TerrainGenerator terrain{5U};
    constexpr std::int64_t x = 0;
    constexpr std::int64_t z = 0;
    const auto y = static_cast<std::int32_t>(terrain.sample(x, z).surface_y) + 10;
    REQUIRE(world.get_block(x, y, z) == static_cast<BlockStateId>(BlockId::Air));

    Inventory inventory{};
    REQUIRE(inventory.add(GameItemId::CraftingTable));
    REQUIRE(inventory.select(7U));
    REQUIRE(world.place_selected_block(inventory, x, y, z));
    CHECK(world.is_crafting_table_at(x, y, z));

    const BlockHit target{x, y, z, static_cast<BlockStateId>(BlockId::CraftingTable),
                          HitFace::NegativeZ, {}, 3.0};
    const Vec3d eye{0.5, static_cast<double>(y) + 0.5, -3.5};
    CraftingGrid grid{};
    CHECK(world.open_crafting_table(target, eye, grid, 5.0));
    CHECK(grid.dimension() == 3U);
    REQUIRE(world.set_block(x, y, z - 2, static_cast<BlockStateId>(BlockId::Stone)));
    CHECK_FALSE(world.open_crafting_table(target, eye, grid, 5.0));
}

TEST_CASE("Android save version gates preserve the legacy block-state range") {
    CHECK(persistence::is_supported_native_save_version(1U));
    CHECK(persistence::is_supported_native_save_version(6U));
    CHECK(persistence::is_supported_native_save_version(7U));
    CHECK(persistence::is_supported_native_save_version(8U));
    CHECK_FALSE(persistence::is_supported_native_save_version(9U));
    CHECK(persistence::is_valid_native_save_block_state(6U, 7U, 11U));
    CHECK_FALSE(persistence::is_valid_native_save_block_state(6U, 8U, 11U));
    CHECK(persistence::is_valid_native_save_block_state(7U, 10U, 11U));
    CHECK_FALSE(persistence::is_valid_native_save_block_state(7U, 11U, 11U));
}
