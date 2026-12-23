#include "mineshaft/game/block_registry.hpp"
#include "mineshaft/game/crafting.hpp"
#include "mineshaft/game/mining.hpp"
#include "mineshaft/game/voxel_world.hpp"
#include "mineshaft/generation/terrain_generator.hpp"
#include "mineshaft/world/coordinates.hpp"
#include "mineshaft/persistence/native_save_compat.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string_view>

namespace {
std::uint32_t checks = 0U;
std::uint32_t failures = 0U;

void check(bool condition, std::string_view message) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

[[nodiscard]] std::int64_t floor_mod_16(std::int64_t value) noexcept {
    const auto remainder = value % 16;
    return remainder < 0 ? remainder + 16 : remainder;
}

struct TreeScan final {
    std::uint32_t logs{};
    std::uint32_t leaves{};
    std::uint32_t cross_chunk_leaves{};
    std::uint32_t trunk_bases{};
    std::int64_t first_leaf_x{};
    std::int32_t first_leaf_y{};
    std::int64_t first_leaf_z{};
    bool has_leaf{};
    bool biome_valid{true};
};

TreeScan scan_trees(const mineshaft::game::VoxelWorld& world, std::uint64_t seed,
                    mineshaft::world::ChunkPos center) {
    using namespace mineshaft;
    generation::TerrainGenerator terrain{seed};
    TreeScan result{};
    const std::int64_t min_x = (center.x - game::VoxelWorld::kGeneratedRadius) * 16;
    const std::int64_t max_x = (center.x + game::VoxelWorld::kGeneratedRadius + 1) * 16;
    const std::int64_t min_z = (center.z - game::VoxelWorld::kGeneratedRadius) * 16;
    const std::int64_t max_z = (center.z + game::VoxelWorld::kGeneratedRadius + 1) * 16;
    for (std::int64_t z = min_z; z < max_z; ++z) {
        for (std::int64_t x = min_x; x < max_x; ++x) {
            const auto sample = terrain.sample(x, z);
            for (std::int32_t dy = 1; dy <= 6; ++dy) {
                const auto state = world.get_block(x, sample.surface_y + dy, z);
                if (state == static_cast<BlockStateId>(game::BlockId::OakLog)) {
                    ++result.logs;
                    if (dy == 1) {
                        ++result.trunk_bases;
                        const bool biome_ok = sample.biome == generation::BiomeId::Forest ||
                                              sample.biome == generation::BiomeId::Plains;
                        result.biome_valid = result.biome_valid && biome_ok &&
                            world.get_block(x, sample.surface_y, z) ==
                                static_cast<BlockStateId>(game::BlockId::Grass);
                    }
                } else if (state == static_cast<BlockStateId>(game::BlockId::OakLeaves)) {
                    ++result.leaves;
                    if (!result.has_leaf) {
                        result.first_leaf_x = x;
                        result.first_leaf_y = sample.surface_y + dy;
                        result.first_leaf_z = z;
                        result.has_leaf = true;
                    }
                    if (floor_mod_16(x) == 0 || floor_mod_16(z) == 0) {
                        ++result.cross_chunk_leaves;
                    }
                }
            }
        }
    }
    return result;
}

} // namespace

int main() {
    using namespace mineshaft;
    using namespace mineshaft::game;
using GameItemId = mineshaft::game::ItemId;

    // The first eight persistent world state IDs remain fixed; new states append.
    check(block_definitions().size() == kBlockDefinitionCount, "registry has eleven stable definitions");
    check(static_cast<BlockStateId>(BlockId::Stone) == 1U &&
          static_cast<BlockStateId>(BlockId::Water) == 7U &&
          static_cast<BlockStateId>(BlockId::OakLog) == 8U &&
          static_cast<BlockStateId>(BlockId::OakLeaves) == 9U &&
          static_cast<BlockStateId>(BlockId::CraftingTable) == 10U,
          "stable base IDs and append-only feature IDs");
    check(block_definition(11U) == nullptr && block_definition(65535U) == nullptr,
          "unknown block-state IDs fail closed");

    check(persistence::is_supported_native_save_version(1U) &&
          persistence::is_supported_native_save_version(6U) &&
          persistence::is_supported_native_save_version(7U) &&
          persistence::is_supported_native_save_version(8U),
          "save compatibility accepts supported historical versions through v8");
    check(!persistence::is_supported_native_save_version(0U) &&
          !persistence::is_supported_native_save_version(9U),
          "save compatibility rejects zero and future unrecognized versions");
    check(persistence::is_valid_native_save_block_state(6U, 7U, 11U),
          "save-v6 continues to accept original water state");
    check(!persistence::is_valid_native_save_block_state(6U, 8U, 11U),
          "save-v6 cannot reinterpret newly appended oak-log state");
    check(persistence::is_valid_native_save_block_state(7U, 8U, 11U) &&
          persistence::is_valid_native_save_block_state(7U, 10U, 11U),
          "save-v7 accepts appended oak-log and crafting-table states");
    check(!persistence::is_valid_native_save_block_state(7U, 11U, 11U),
          "save-v7 rejects unknown state beyond the registered block catalog");

    BlockStateId state{};
    check(block_state_from_item(GameItemId::OakLog, state) &&
          state == static_cast<BlockStateId>(BlockId::OakLog),
          "oak log item maps explicitly to oak-log block");
    check(block_state_from_item(GameItemId::CraftingTable, state) &&
          state == static_cast<BlockStateId>(BlockId::CraftingTable),
          "crafting-table item maps explicitly to station block");
    check(block_state_from_item(GameItemId::Grass, state) &&
          state == static_cast<BlockStateId>(BlockId::Grass),
          "grass block item retains its explicit mapping");
    check(!block_state_from_item(GameItemId::OakPlanks, state) &&
          !block_state_from_item(GameItemId::Stick, state) &&
          !block_state_from_item(GameItemId::Cobblestone, state) &&
          !block_state_from_item(GameItemId::Snowball, state),
          "non-block items cannot be cast into world states");
    GameItemId item{};
    check(block_item_for_state(static_cast<BlockStateId>(BlockId::CraftingTable), item) &&
          item == GameItemId::CraftingTable,
          "crafting table block converts back to its placeable item");
    check(!block_item_for_state(static_cast<BlockStateId>(BlockId::OakLeaves), item),
          "leaves have no direct block item without shears/silk touch");

    BlockDrop drop{};
    check(block_drop_for_state(static_cast<BlockStateId>(BlockId::OakLog), true, drop) &&
          drop == BlockDrop{GameItemId::OakLog, 1U}, "oak log has one harvest-gated log drop");
    check(block_drop_for_state(static_cast<BlockStateId>(BlockId::CraftingTable), true, drop) &&
          drop == BlockDrop{GameItemId::CraftingTable, 1U}, "crafting table drops itself");
    check(!block_drop_for_state(static_cast<BlockStateId>(BlockId::OakLeaves), true, drop) &&
          drop == BlockDrop{}, "oak leaves have no normal drop in this milestone");
    check(!block_drop_for_state(static_cast<BlockStateId>(BlockId::OakLog), false, drop),
          "unharvestable oak log yields no item");

    float hardness{};
    MiningToolTier tier{};
    bool requires_tool{};
    check(mining_profile(static_cast<BlockStateId>(BlockId::OakLog), hardness, tier,
                         requires_tool) && std::abs(hardness - 2.0F) < 0.0001F &&
          tier == MiningToolTier::Hand && !requires_tool,
          "oak log mining profile is registered");
    check(mining_profile(static_cast<BlockStateId>(BlockId::OakLeaves), hardness, tier,
                         requires_tool) && std::abs(hardness - 0.2F) < 0.0001F,
          "oak leaves mining profile is registered");
    check(mining_profile(static_cast<BlockStateId>(BlockId::CraftingTable), hardness, tier,
                         requires_tool) && std::abs(hardness - 2.5F) < 0.0001F,
          "crafting table mining profile is registered");
    check(!mining_profile(static_cast<BlockStateId>(BlockId::Water), hardness, tier,
                          requires_tool), "water remains unmineable");

    const world::ChunkPos center{-1, 0};
    VoxelWorld first{5U, center};
    VoxelWorld second{5U, center};
    check(first.generate(), "negative-coordinate world generation succeeds");
    check(second.generate(), "same-seed world generation repeats");
    check(first.edits().empty() && second.edits().empty(),
          "natural features do not pollute the player-edit persistence journal");
    const TreeScan a = scan_trees(first, 5U, center);
    const TreeScan b = scan_trees(second, 5U, center);
    check(a.logs >= 4U && a.trunk_bases > 0U, "deterministic oak features include trunk logs");
    check(a.leaves >= 20U, "oak trees include foliage canopy");
    check(a.biome_valid, "oak trees are restricted to forest/plains surfaces");
    check(a.logs == b.logs && a.leaves == b.leaves &&
          a.cross_chunk_leaves == b.cross_chunk_leaves,
          "same seed and negative chunk coordinates produce identical tree output");
    check(a.cross_chunk_leaves > 0U, "oak canopy writes across at least one chunk seam");

    const auto* leaf_definition = block_definition(BlockId::OakLeaves);
    check(leaf_definition != nullptr && leaf_definition->has_flag(BlockFlagSolid) &&
          !leaf_definition->has_flag(BlockFlagOccludes) &&
          leaf_definition->render_pass == RenderPass::Cutout,
          "leaves have solid collision but cutout non-occluding render semantics");
    check(first.materials().size() == kBlockDefinitionCount &&
          first.materials()[static_cast<std::size_t>(BlockId::OakLeaves)].render_pass == RenderPass::Cutout,
          "voxel renderer material table includes registered foliage material");
    check(a.has_leaf && first.intersects_solid_aabb(
              static_cast<double>(a.first_leaf_x) + 0.1,
              static_cast<double>(a.first_leaf_y) + 0.1,
              static_cast<double>(a.first_leaf_z) + 0.1,
              static_cast<double>(a.first_leaf_x) + 0.9,
              static_cast<double>(a.first_leaf_y) + 0.9,
              static_cast<double>(a.first_leaf_z) + 0.9),
          "registered foliage blocks player collision while remaining non-occluding");

    generation::TerrainGenerator terrain{5U};
    const std::int64_t test_x = 0;
    const std::int64_t test_z = 0;
    const std::int32_t open_y = static_cast<std::int32_t>(terrain.sample(test_x, test_z).surface_y) + 10;
    check(first.get_block(test_x, open_y, test_z) == static_cast<BlockStateId>(BlockId::Air),
          "test placement coordinate is clear air");

    CraftingGrid unavailable_table_grid{};
    const BlockHit unplaced_table_hit{test_x, open_y, test_z,
        static_cast<BlockStateId>(BlockId::CraftingTable), HitFace::NegativeZ, {}, 3.0};
    const Vec3d player_eye{0.5, static_cast<double>(open_y) + 0.5, -3.5};
    check(!first.open_crafting_table(unplaced_table_hit, player_eye, unavailable_table_grid, 5.0),
          "3x3 crafting grid cannot open when no station block exists");

    Inventory placement_inventory{};
    check(placement_inventory.add(GameItemId::CraftingTable, 1U), "crafting table enters inventory");
    check(placement_inventory.select(7U), "select crafting table item slot");
    check(first.place_selected_block(placement_inventory, test_x, open_y, test_z),
          "selected crafting-table item places through explicit block mapping");
    check(first.is_crafting_table_at(test_x, open_y, test_z) &&
          placement_inventory.count(GameItemId::CraftingTable) == 0U,
          "placing table consumes item and writes persistent station state");

    CraftingGrid table_grid{};
    const BlockHit station_hit{test_x, open_y, test_z, static_cast<BlockStateId>(BlockId::CraftingTable),
                               HitFace::NegativeZ,
                               Vec3d{0.5, static_cast<double>(open_y) + 0.5, 0.0}, 3.0};
    check(first.open_crafting_table(station_hit, player_eye, table_grid, 5.0) &&
          table_grid.dimension() == 3U,
          "3x3 crafting interface opens only from a visible in-reach table target");
    const BlockHit false_station{test_x, open_y, test_z + 1,
        static_cast<BlockStateId>(BlockId::CraftingTable), HitFace::NegativeZ, {}, 1.0};
    check(!first.open_crafting_table(false_station, player_eye, table_grid, 5.0),
          "forged or stale crafting-table target is rejected");
    check(first.has_crafting_table_within_reach(player_eye, 5.0),
          "station range query sees the placed crafting table");
    check(first.set_block(test_x, open_y, -2, static_cast<BlockStateId>(BlockId::Stone)),
          "place opaque obstruction between player and station");
    check(!first.open_crafting_table(station_hit, player_eye, table_grid, 5.0),
          "crafting table interaction rejects an occluded station");

    // World-break transaction: stale targets and full inventories must leave
    // the block intact; successful breaks atomically add the mapped drop.
    const std::int64_t log_x = -8;
    const std::int64_t log_z = 8;
    const std::int32_t log_y = static_cast<std::int32_t>(terrain.sample(log_x, log_z).surface_y) + 1;
    check(first.set_block(log_x, log_y, log_z, static_cast<BlockStateId>(BlockId::OakLog)),
          "test oak log can be inserted into world edit journal");
    Inventory full_inventory{};
    Inventory::SlotArray full_slots{};
    for (auto& slot : full_slots) slot = ItemStack{GameItemId::OakLog, 64U, 0U};
    check(full_inventory.restore(full_slots, 0U), "construct valid full inventory state");
    check(!first.break_block(full_inventory, log_x, log_y, log_z,
                             static_cast<BlockStateId>(BlockId::OakLog), true) &&
          first.get_block(log_x, log_y, log_z) == static_cast<BlockStateId>(BlockId::OakLog),
          "full inventory prevents log destruction");
    Inventory collector{};
    check(!first.break_block(collector, log_x, log_y, log_z,
                             static_cast<BlockStateId>(BlockId::OakLeaves), true) &&
          first.get_block(log_x, log_y, log_z) == static_cast<BlockStateId>(BlockId::OakLog),
          "stale block-state target cannot remove a different block");
    BlockDrop collected{};
    check(first.break_block(collector, log_x, log_y, log_z,
                            static_cast<BlockStateId>(BlockId::OakLog), true, &collected) &&
          collected == BlockDrop{GameItemId::OakLog, 1U} &&
          collector.count(GameItemId::OakLog) == 1U &&
          first.get_block(log_x, log_y, log_z) == static_cast<BlockStateId>(BlockId::Air),
          "successful log break commits world removal and one inventory drop");

    // Failed edit-journal insertion must roll the reserved inventory drop back.
    VoxelWorld bounded{5U, center};
    check(bounded.generate(), "bounded transaction world generates");
    generation::TerrainGenerator bounded_terrain{5U};
    std::int64_t rollback_x = std::numeric_limits<std::int64_t>::min();
    std::int64_t rollback_z = 0;
    std::int32_t rollback_y = 0;
    for (std::int64_t z = -32; z < 48 && rollback_x == std::numeric_limits<std::int64_t>::min(); ++z) {
        for (std::int64_t x = -48; x < 32; ++x) {
            const auto surface = bounded_terrain.sample(x, z).surface_y;
            for (std::int32_t dy = 1; dy <= 4; ++dy) {
                if (bounded.get_block(x, surface + dy, z) ==
                    static_cast<BlockStateId>(BlockId::OakLog)) {
                    rollback_x = x;
                    rollback_z = z;
                    rollback_y = surface + dy;
                    break;
                }
            }
            if (rollback_x != std::numeric_limits<std::int64_t>::min()) break;
        }
    }
    check(rollback_x != std::numeric_limits<std::int64_t>::min(),
          "find an unjournaled naturally-generated oak log for rollback test");

    std::size_t filled = 0U;
    for (std::int32_t y = world::kWorldMaxY; y >= world::kWorldMaxY - 1 &&
         filled < VoxelWorld::kMaximumPersistedEdits; --y) {
        for (std::int64_t z = -32; z < 48 && filled < VoxelWorld::kMaximumPersistedEdits; ++z) {
            for (std::int64_t x = -48; x < 32 && filled < VoxelWorld::kMaximumPersistedEdits; ++x) {
                if (x == rollback_x && z == rollback_z && y == rollback_y) continue;
                if (!bounded.set_block(x, y, z, static_cast<BlockStateId>(BlockId::Stone))) {
                    check(false, "fill the bounded edit journal with unique top-layer positions");
                    break;
                }
                ++filled;
            }
        }
    }
    check(filled == VoxelWorld::kMaximumPersistedEdits &&
          bounded.edits().size() == VoxelWorld::kMaximumPersistedEdits,
          "edit journal reaches its exact fixed capacity");
    Inventory rollback_inventory{};
    const auto before_rollback_count = rollback_inventory.count(GameItemId::OakLog);
    check(!bounded.break_block(rollback_inventory, rollback_x, rollback_y, rollback_z,
                               static_cast<BlockStateId>(BlockId::OakLog), true) &&
          bounded.get_block(rollback_x, rollback_y, rollback_z) ==
              static_cast<BlockStateId>(BlockId::OakLog) &&
          rollback_inventory.count(GameItemId::OakLog) == before_rollback_count,
          "full edit journal rolls reserved log drop back and preserves world block");
    Inventory table_rollback_inventory{};
    check(table_rollback_inventory.add(GameItemId::CraftingTable, 1U) &&
          table_rollback_inventory.select(7U), "prepare selected crafting table for rollback test");
    const std::int64_t failed_place_x = 2;
    const std::int64_t failed_place_z = 2;
    const auto failed_place_y = static_cast<std::int32_t>(terrain.sample(
        failed_place_x, failed_place_z).surface_y) + 10;
    check(!bounded.place_selected_block(table_rollback_inventory, failed_place_x,
                                        failed_place_y, failed_place_z) &&
          table_rollback_inventory.count(GameItemId::CraftingTable) == 1U &&
          bounded.get_block(failed_place_x, failed_place_y, failed_place_z) ==
              static_cast<BlockStateId>(BlockId::Air),
          "full edit journal rolls placed table item back without a world mutation");

    std::cout << "Mineshaft Native v0.22.1 world-feature checks: " << checks
              << " checks, " << failures << " failures\n";
    return failures == 0U ? 0 : 1;
}
