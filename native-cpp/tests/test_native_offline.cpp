#include "mineshaft/core/simulation_clock.hpp"
#include "mineshaft/core/world_origin.hpp"
#include "mineshaft/generation/seed.hpp"
#include "mineshaft/generation/job_scheduler.hpp"
#include "mineshaft/lighting/reference_lighting.hpp"
#include "mineshaft/persistence/region_codec.hpp"
#include "mineshaft/persistence/region_file.hpp"
#include "mineshaft/persistence/world_manifest.hpp"
#include "mineshaft/generation/terrain_generator.hpp"
#include "mineshaft/game/game_runtime.hpp"
#include "mineshaft/game/inventory.hpp"
#include "mineshaft/game/mining.hpp"
#include "mineshaft/game/voxel_world.hpp"
#include "mineshaft/render/staging_ring.hpp"
#include "mineshaft/network/packet_header.hpp"
#include "mineshaft/world/coordinates.hpp"
#include "mineshaft/world/chunk_column.hpp"
#include "mineshaft/world/stable_hash.hpp"
#include "mineshaft/world/greedy_mesher.hpp"
#include "mineshaft/world/neighborhood_snapshot.hpp"
#include "mineshaft/world/subchunk.hpp"
#include "mineshaft/world/voxel_raycast.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <chrono>
#include <future>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <queue>
#include <random>
#include <string_view>
#include <thread>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

using namespace mineshaft;
using namespace mineshaft::network;

namespace {
int failures = 0;
int checks = 0;

void check(bool condition, std::string_view name) {
    ++checks;
    if (condition) {
        std::cout << "[PASS] " << name << '\n';
    } else {
        std::cerr << "[FAIL] " << name << '\n';
        ++failures;
    }
}

struct TestWorld { std::array<BlockStateId, 64> cells{}; };
BlockStateId get_block(const void* context, std::int64_t x, std::int64_t y, std::int64_t z) noexcept {
    const auto& world = *static_cast<const TestWorld*>(context);
    if (y != 0 || z != 0 || x < 0 || x >= static_cast<std::int64_t>(world.cells.size())) return 0U;
    return world.cells[static_cast<std::size_t>(x)];
}
bool targetable(BlockStateId state) noexcept { return state != 0U; }

BlockStateId read_local_block(const mineshaft::world::ChunkColumn& column,
                              std::uint32_t x, std::uint32_t z,
                              std::int32_t world_y) {
    const auto offset = static_cast<std::uint32_t>(world_y - mineshaft::world::kWorldMinY);
    const auto section_y = static_cast<std::uint8_t>(offset / 16U);
    const auto local_y = offset % 16U;
    const auto* section = column.section(section_y);
    if (section == nullptr) return 0U;
    return section->get(SubChunk::index_of(x, local_y, z));
}
}

int main() {
    check(sizeof(SubChunk) == 64U && alignof(SubChunk) == 64U, "SubChunk handle ABI is 64 bytes, 64-byte aligned");
    check(sizeof(BlockState) == 2U, "BlockState is canonical uint16 state ID");
    check(sizeof(PackedVertex) == 8U, "PackedVertex is exactly 8 bytes");
    check(sizeof(PacketHeader) == 24U, "PacketHeader is exactly 24 bytes");

    game::GameRuntime game_a{0x123456789ABCDEF0ULL};
    game::GameRuntime game_b{0x123456789ABCDEF0ULL};
    const auto game_sample_a = game_a.sample(-17, 29);
    const auto game_sample_b = game_b.sample(-17, 29);
    check(game_sample_a.surface_y == game_sample_b.surface_y && game_sample_a.biome == game_sample_b.biome,
          "native game runtime terrain sampling is deterministic for a fixed seed");
    const auto initial_player = game_a.player();
    game::GameInput move_input{};
    move_input.move_forward = 1.0F;
    game_a.update(move_input, 0.05);
    check(game_a.player().z < initial_player.z && std::isfinite(game_a.player().y),
          "native player runtime advances forward movement with bounded fixed-step input");
    const double pre_jump_y = game_a.player().y;
    move_input = {};
    move_input.jump = true;
    game_a.update(move_input, 0.05);
    check(game_a.player().y > pre_jump_y && !game_a.player().grounded,
          "native player runtime applies a jump impulse and airborne gravity");
    const auto terrain_mesh = game_b.build_terrain_mesh(0, 0, 2U);
    bool finite_mesh = !terrain_mesh.empty();
    for (const auto& vertex : terrain_mesh) {
        if (!std::isfinite(vertex.x) || !std::isfinite(vertex.y) || !std::isfinite(vertex.z) ||
            !std::isfinite(vertex.r) || !std::isfinite(vertex.g) || !std::isfinite(vertex.b)) {
            finite_mesh = false;
            break;
        }
    }
    check(finite_mesh && terrain_mesh.size() >= 4U * 6U,
          "native runtime emits a finite biome-coloured triangle terrain mesh");
    check(game_a.world_seed() == 0x123456789ABCDEF0ULL,
          "native runtime retains the persistent world seed");

    game::SurvivalState survival{};
    check(survival.snapshot().health == 20.0F && survival.snapshot().food == 20U &&
          survival.snapshot().saturation == 5.0F && !survival.snapshot().dead,
          "survival state starts with full health, food and baseline saturation");
    survival.add_exhaustion(4.0F);
    check(survival.snapshot().saturation == 4.0F && survival.snapshot().food == 20U,
          "exhaustion consumes saturation before food");
    survival.add_exhaustion(16.0F);
    check(survival.snapshot().saturation == 0.0F && survival.snapshot().food == 20U,
          "five exhaustion thresholds consume saturation without reducing food");
    survival.add_exhaustion(4.0F);
    check(survival.snapshot().food == 19U && survival.snapshot().exhaustion == 0.0F,
          "food decreases only after saturation is depleted");

    game::SurvivalState nutrition{};
    auto nutrition_snapshot = nutrition.snapshot();
    nutrition_snapshot.food = 8U;
    nutrition_snapshot.saturation = 2.0F;
    check(nutrition.restore(nutrition_snapshot) && nutrition.eat(4U, 0.6F) &&
          nutrition.snapshot().food == 12U && std::abs(nutrition.snapshot().saturation - 6.8F) < 0.001F,
          "food consumption restores nutrition and saturation using its modifier");
    check(!nutrition.eat(4U, 3.0F) && nutrition.snapshot().food == 12U,
          "food rejects invalid saturation modifiers without mutating hunger");

    game::SurvivalState regeneration{};
    auto injured = regeneration.snapshot();
    injured.health = 10.0F;
    check(regeneration.restore(injured), "valid injured survival snapshot restores");
    for (int i = 0; i < 10; ++i) regeneration.tick();
    check(regeneration.snapshot().health == 11.0F && regeneration.snapshot().exhaustion > 0.0F,
          "high-saturation natural regeneration heals one point every ten ticks and costs exhaustion");

    game::SurvivalState starvation{};
    auto starving = starvation.snapshot();
    starving.food = 0U;
    starving.saturation = 0.0F;
    check(starvation.restore(starving), "empty-food survival snapshot restores");
    for (int i = 0; i < 80; ++i) starvation.tick();
    check(starvation.snapshot().health == 19.0F,
          "starvation applies periodic damage after eighty simulation ticks");

    game::SurvivalState easy_starvation{};
    auto easy = easy_starvation.snapshot();
    easy.food = 0U; easy.saturation = 0.0F; easy.health = 10.0F; easy.difficulty = game::Difficulty::Easy;
    check(easy_starvation.restore(easy), "easy difficulty starvation snapshot restores");
    for (int i = 0; i < 160; ++i) easy_starvation.tick();
    check(easy_starvation.snapshot().health == 10.0F,
          "easy difficulty starvation cannot reduce health below five hearts");

    game::SurvivalState peaceful{};
    auto peaceful_state = peaceful.snapshot();
    peaceful_state.health = 7.0F; peaceful_state.food = 2U; peaceful_state.saturation = 0.0F;
    peaceful_state.difficulty = game::Difficulty::Peaceful;
    check(peaceful.restore(peaceful_state), "peaceful difficulty survival snapshot restores");
    for (int i = 0; i < 10; ++i) peaceful.tick();
    check(peaceful.snapshot().health == 8.0F && peaceful.snapshot().food == 20U,
          "peaceful difficulty restores food and regenerates health");

    game::SurvivalState falling{};
    check(falling.apply_fall_damage(3.9F) && falling.snapshot().health == 20.0F &&
          falling.apply_fall_damage(4.0F) && falling.snapshot().health == 19.0F,
          "fall damage begins after three blocks and rounds down");
    check(falling.apply_damage(30.0F) && falling.snapshot().dead && falling.snapshot().health == 0.0F &&
          !falling.apply_damage(1.0F),
          "lethal damage enters a terminal dead state and dead players cannot take extra damage");
    falling.respawn();
    check(!falling.snapshot().dead && falling.snapshot().health == 20.0F &&
          falling.snapshot().difficulty == game::Difficulty::Normal,
          "respawn restores survival resources while retaining difficulty");

    game::SurvivalState restored_survival{};
    auto invalid_survival = restored_survival.snapshot();
    invalid_survival.saturation = 21.0F;
    check(!restored_survival.restore(invalid_survival) && restored_survival.snapshot().health == 20.0F,
          "survival restore rejects saturation above food atomically");
    const auto ticks_before = game_b.survival().snapshot().total_ticks;
    game_b.update({}, 0.05);
    check(game_b.survival().snapshot().total_ticks == ticks_before + 1U,
          "game runtime advances survival at exactly twenty ticks per second");
    game::GameRuntime walking_runtime{0x8877665544332211ULL};
    game::GameRuntime sprinting_runtime{0x8877665544332211ULL};
    game::GameInput walking_input{};
    walking_input.move_forward = 1.0F;
    game::GameInput sprinting_input = walking_input;
    sprinting_input.sprint = true;
    for (int i = 0; i < 5; ++i) {
        walking_runtime.update(walking_input, 0.05);
        sprinting_runtime.update(sprinting_input, 0.05);
    }
    check(sprinting_runtime.survival().snapshot().exhaustion >
          walking_runtime.survival().snapshot().exhaustion,
          "sprinting accumulates more exhaustion than walking over the same interval");
    game::GameRuntime dead_runtime{0x8877665544332211ULL};
    auto dead_snapshot = dead_runtime.survival().snapshot();
    dead_snapshot.health = 0.0F;
    dead_snapshot.dead = true;
    check(dead_runtime.survival_for_restore().restore(dead_snapshot),
          "dead player state can be restored from a validated snapshot");
    const auto dead_player_before = dead_runtime.player();
    game::GameInput blocked_input{};
    blocked_input.move_forward = 1.0F;
    blocked_input.jump = true;
    dead_runtime.update(blocked_input, 0.05);
    check(dead_runtime.player().x == dead_player_before.x && dead_runtime.player().z == dead_player_before.z &&
          dead_runtime.player().y == dead_player_before.y,
          "dead player cannot move or jump before respawning");
    dead_runtime.respawn();
    check(!dead_runtime.survival().snapshot().dead && dead_runtime.survival().snapshot().health == 20.0F,
          "game runtime respawn resets survival health and restores the spawn position");

    game::Inventory inventory{};
    check(inventory.selected_slot() == 1U && inventory.selected_stack().item == game::ItemId::Dirt
          && inventory.selected_stack().count == 64U,
          "sandbox inventory starts with a deterministic nine-slot hotbar and selected dirt stack");
    check(inventory.add(game::ItemId::Stone, 40U) && inventory.count(game::ItemId::Stone) == 72U,
          "inventory merges newly mined blocks into existing stacks before using empty slots");
    check(inventory.remove(game::ItemId::Stone, 65U) && inventory.count(game::ItemId::Stone) == 7U,
          "inventory removal spans multiple stacks without underflow");
    const auto inventory_before_full_add = inventory.slots();
    const bool rejected_partial_add = !inventory.add(game::ItemId::Dirt, 500U);
    check(rejected_partial_add && inventory.slots() == inventory_before_full_add,
          "inventory rejects over-capacity additions atomically without partially mutating slots");
    check(inventory.consume_selected() && inventory.selected_stack().count == 63U
          && inventory.select(8U) && !inventory.select(9U),
          "selected hotbar stack consumes one item and slot selection is bounds checked");
    game::Inventory restored_inventory{};
    check(restored_inventory.restore(inventory.slots(), inventory.selected_slot())
          && restored_inventory.slots() == inventory.slots()
          && restored_inventory.selected_slot() == inventory.selected_slot(),
          "inventory snapshot restores exact slot contents and selected hotbar slot");
    auto invalid_inventory = inventory.slots();
    invalid_inventory[0] = {game::ItemId::Stone, 65U};
    check(!restored_inventory.restore(invalid_inventory, 0U)
          && restored_inventory.slots() == inventory.slots(),
          "inventory rejects corrupt overstack snapshots without changing live state");
    BlockStateId mapped_block = 0U;
    game::ItemId mapped_item = game::ItemId::None;
    check(game::Inventory::to_block(game::ItemId::Sandstone, mapped_block)
          && mapped_block == 6U && game::Inventory::from_block(6U, mapped_item)
          && mapped_item == game::ItemId::Sandstone
          && !game::Inventory::from_block(7U, mapped_item),
          "inventory item and solid-block mapping is stable and excludes non-item water");
    game::BlockDrop block_drop{};
    check(game::Inventory::drop_for_block(1U, true, block_drop) &&
          block_drop == game::BlockDrop{game::ItemId::Cobblestone, 1U},
          "stone yields cobblestone instead of incorrectly returning a stone block");
    check(game::Inventory::drop_for_block(3U, true, block_drop) &&
          block_drop == game::BlockDrop{game::ItemId::Dirt, 1U},
          "grass block yields dirt without silk touch");
    check(game::Inventory::drop_for_block(5U, true, block_drop) &&
          block_drop == game::BlockDrop{game::ItemId::Snowball, 4U},
          "snow block yields four snowballs in the current normal-harvest rule");
    check(!game::Inventory::drop_for_block(1U, false, block_drop) &&
          block_drop == game::BlockDrop{},
          "blocks mined below the required tool tier do not create inventory drops");
    check(!game::Inventory::to_block(game::ItemId::Cobblestone, mapped_block) &&
          !game::Inventory::to_block(game::ItemId::Snowball, mapped_block) &&
          !game::Inventory::to_block(game::ItemId::WoodenPickaxe, mapped_block),
          "drops and mining tools cannot be used as block placement states");
    check(inventory.selected_slot() == 8U && inventory.slots()[6].item == game::ItemId::WoodenPickaxe &&
          inventory.slots()[6].count == 1U && inventory.slots()[6].durability == 59U &&
          game::Inventory::maximum_stack_size(game::ItemId::WoodenPickaxe) == 1U &&
          game::Inventory::maximum_stack_size(game::ItemId::Cobblestone) == 64U,
          "pickaxes are non-stackable while ordinary survival drops retain 64-item stacks");
    check(inventory.add(game::ItemId::WoodenPickaxe, 2U) &&
          inventory.count(game::ItemId::WoodenPickaxe) == 3U,
          "multiple pickaxes occupy separate inventory slots instead of stacking");
    auto corrupt_tool_slots = inventory.slots();
    corrupt_tool_slots[6].count = 2U;
    check(!restored_inventory.restore(corrupt_tool_slots, inventory.selected_slot()),
          "inventory restore rejects a corrupt stacked pickaxe");
    check(game::mining_tool_for_item(game::ItemId::WoodenPickaxe).tier == game::MiningToolTier::Wood &&
          game::mining_tool_for_item(game::ItemId::WoodenPickaxe).speed == 2.0F &&
          game::mining_tool_for_item(game::ItemId::GoldPickaxe).tier == game::MiningToolTier::Gold &&
          game::mining_tool_for_item(game::ItemId::GoldPickaxe).speed == 12.0F &&
          game::mining_tool_for_item(game::ItemId::StonePickaxe).speed == 4.0F &&
          game::mining_tool_for_item(game::ItemId::CopperPickaxe).tier == game::MiningToolTier::Copper &&
          game::mining_tool_for_item(game::ItemId::CopperPickaxe).speed == 5.0F &&
          game::mining_tool_for_item(game::ItemId::IronPickaxe).speed == 6.0F &&
          game::mining_tool_for_item(game::ItemId::DiamondPickaxe).speed == 8.0F &&
          game::mining_tool_for_item(game::ItemId::NetheritePickaxe).tier == game::MiningToolTier::Netherite &&
          game::mining_tool_for_item(game::ItemId::NetheritePickaxe).speed == 9.0F &&
          game::mining_tool_for_item(game::ItemId::Dirt).tier == game::MiningToolTier::Hand,
          "all seven pickaxe IDs resolve to their Java Edition mining levels and speed profiles");
    check(game::Inventory::maximum_stack_size(game::ItemId::WoodenPickaxe) == 1U &&
          game::Inventory::maximum_stack_size(game::ItemId::GoldPickaxe) == 1U &&
          game::Inventory::maximum_stack_size(game::ItemId::StonePickaxe) == 1U &&
          game::Inventory::maximum_stack_size(game::ItemId::CopperPickaxe) == 1U &&
          game::Inventory::maximum_stack_size(game::ItemId::IronPickaxe) == 1U &&
          game::Inventory::maximum_stack_size(game::ItemId::DiamondPickaxe) == 1U &&
          game::Inventory::maximum_stack_size(game::ItemId::NetheritePickaxe) == 1U,
          "all seven registered pickaxe materials remain non-stackable");
    check(game::Inventory::maximum_durability(game::ItemId::WoodenPickaxe) == 59U &&
          game::Inventory::maximum_durability(game::ItemId::GoldPickaxe) == 32U &&
          game::Inventory::maximum_durability(game::ItemId::StonePickaxe) == 131U &&
          game::Inventory::maximum_durability(game::ItemId::CopperPickaxe) == 190U &&
          game::Inventory::maximum_durability(game::ItemId::IronPickaxe) == 250U &&
          game::Inventory::maximum_durability(game::ItemId::DiamondPickaxe) == 1561U &&
          game::Inventory::maximum_durability(game::ItemId::NetheritePickaxe) == 2031U &&
          game::Inventory::maximum_durability(game::ItemId::Cobblestone) == 0U,
          "all seven Java Edition pickaxe materials expose their canonical durability values");
    game::Inventory durability_inventory{};
    check(durability_inventory.select(6U) &&
          durability_inventory.damage_selected_tool() == game::ToolDamageResult::Damaged &&
          durability_inventory.selected_stack().durability == 58U,
          "successful mining consumes one point of selected pickaxe durability");
    check(durability_inventory.damage_selected_tool(58U) == game::ToolDamageResult::Broken &&
          durability_inventory.selected_stack() == game::ItemStack{},
          "a pickaxe is removed from its hotbar slot when durability reaches zero");
    check(durability_inventory.damage_selected_tool() == game::ToolDamageResult::NotTool &&
          durability_inventory.select(1U) &&
          durability_inventory.damage_selected_tool() == game::ToolDamageResult::NotTool,
          "empty slots, ordinary items and invalid damage amounts cannot acquire durability wear");
    auto legacy_tool_slots = inventory.slots();
    legacy_tool_slots[6].durability = 0U;
    game::Inventory migrated_inventory{};
    check(migrated_inventory.restore_legacy(legacy_tool_slots, inventory.selected_slot()) &&
          migrated_inventory.slots()[6].durability == 59U,
          "save formats without durability migrate existing pickaxes to full durability");
    auto invalid_durability_slots = migrated_inventory.slots();
    invalid_durability_slots[6].durability = 0U;
    check(!migrated_inventory.restore(invalid_durability_slots, inventory.selected_slot()) &&
          migrated_inventory.slots()[6].durability == 59U,
          "current inventory restore rejects zero-durability live tools without mutating state");
    auto invalid_stack_durability = migrated_inventory.slots();
    invalid_stack_durability[1].durability = 1U;
    check(!migrated_inventory.restore(invalid_stack_durability, inventory.selected_slot()),
          "non-damageable stack items cannot carry tool durability fields");
    auto over_maximum_durability = migrated_inventory.slots();
    over_maximum_durability[6].durability = static_cast<std::uint16_t>(
        game::Inventory::maximum_durability(game::ItemId::WoodenPickaxe) + 1U);
    check(!migrated_inventory.restore(over_maximum_durability, inventory.selected_slot()),
          "inventory restore rejects durability values above a tool material maximum");

    game::MiningController mining{};
    const game::MiningTool hand_tool{};
    const game::MiningTarget dirt_target{4, 64, -2, 2U};
    check(mining.update(true, true, dirt_target, hand_tool, 0.25) == game::MiningEvent::Progressing &&
          mining.snapshot().active && mining.snapshot().progress > 0.30F && mining.snapshot().harvestable,
          "held mining begins deterministic dirt progress and exposes harvestability");
    check(mining.update(true, true, dirt_target, hand_tool, 0.25) == game::MiningEvent::Progressing,
          "mining progress accumulates across consecutive frame updates");
    check(mining.update(true, true, dirt_target, hand_tool, 0.25) == game::MiningEvent::BlockBroken &&
          mining.snapshot().progress == 1.0F,
          "soft block completes after its defined bare-hand break duration");
    mining.reset();
    const game::MiningTarget stone_target{4, 20, -2, 1U};
    check(mining.update(true, true, stone_target, hand_tool, 0.25) == game::MiningEvent::Progressing &&
          !mining.snapshot().harvestable,
          "bare hands damage stone slowly but cannot harvest its drop");
    const auto stone_progress = mining.snapshot().progress;
    const game::MiningTool wooden_pick{game::MiningToolTier::Wood, 2.0F};
    check(mining.update(true, true, stone_target, wooden_pick, 0.25) == game::MiningEvent::Progressing &&
          mining.snapshot().progress > stone_progress && mining.snapshot().harvestable,
          "a qualifying wooden pickaxe accelerates stone mining and enables harvesting");
    check(mining.update(true, true, game::MiningTarget{5, 20, -2, 1U}, wooden_pick, 0.05) ==
          game::MiningEvent::Progressing && mining.snapshot().progress < 0.10F,
          "changing the targeted block restarts progress instead of carrying it over");
    check(mining.update(false, false, {}, hand_tool, 0.05) == game::MiningEvent::Inactive &&
          !mining.snapshot().active && mining.snapshot().progress == 0.0F,
          "releasing the mine control cancels the current crack state");
    check(mining.update(true, true, game::MiningTarget{1, 4, 1, 7U}, hand_tool, 0.05) ==
          game::MiningEvent::Unbreakable && !mining.snapshot().active,
          "non-mineable water is rejected without creating progress");
    check(mining.update(true, true, dirt_target, hand_tool, 5.0) == game::MiningEvent::Progressing &&
          mining.snapshot().progress < 0.5F,
          "a long frame delta is bounded to prevent instant block breaking");
    check(mining.update(true, true, dirt_target, hand_tool,
          std::numeric_limits<double>::quiet_NaN()) == game::MiningEvent::Progressing,
          "non-finite frame deltas do not corrupt existing mining state");
    check(mining.update(true, true, dirt_target, game::MiningTool{game::MiningToolTier::Hand, -4.0F}, 0.25) ==
          game::MiningEvent::Progressing,
          "invalid mining tool speed safely falls back to bare hands");

    game::VoxelWorld voxel_world{0x123456789ABCDEF0ULL};
    const bool voxel_world_generated = voxel_world.generate();
    check(voxel_world_generated && voxel_world.generated(),
          "native voxel world generates its 5x5 column window through versioned terrain stages");
    const auto surface_sample = voxel_world_generated ? voxel_world.get_block(
        0, game_a.sample(0, 0).surface_y, 0) : 0U;
    check(surface_sample != 0U,
          "native voxel world contains generated solid/surface terrain at the origin");
    const std::int64_t editable_y = std::max<std::int64_t>(
        static_cast<std::int64_t>(game_a.sample(0, 0).surface_y) + 2, 66);
    const bool placed_voxel = voxel_world_generated && voxel_world.set_block(0, editable_y, 0, 1U);
    check(placed_voxel && voxel_world.get_block(0, editable_y, 0) == 1U,
          "native voxel world accepts a bounded block edit in a loaded chunk");
    BlockHit voxel_hit{};
    const RaycastQuery voxel_query{.origin = {0.5, static_cast<double>(editable_y) + 2.5, 0.5},
        .direction = {0.0, -1.0, 0.0}, .max_distance = 6.0,
        .context = nullptr, .get_block = nullptr, .is_targetable = nullptr};
    const bool voxel_raycast_hit = voxel_world.raycast(voxel_query, voxel_hit);
    check(voxel_raycast_hit && voxel_hit.x == 0 && voxel_hit.y == editable_y && voxel_hit.z == 0,
          "native voxel world exposes block interaction through its shared DDA raycast");
    check(voxel_world.intersects_solid_aabb(0.1, static_cast<double>(editable_y) + 0.1, 0.1,
                                             0.9, static_cast<double>(editable_y) + 1.8, 0.9),
          "player AABB detects overlap with a solid edited voxel");
    check(!voxel_world.intersects_solid_aabb(0.1, static_cast<double>(editable_y) + 1.0, 0.1,
                                              0.9, static_cast<double>(editable_y) + 2.0, 0.9),
          "player AABB uses half-open bounds so touching a block face is not penetration");
    check(voxel_world.intersects_solid_aabb(0.0, static_cast<double>(editable_y), 0.0,
                                             1.0e30, static_cast<double>(editable_y) + 1.0, 1.0),
          "player collision query rejects unbounded coordinates safely");
    check(voxel_world.set_block(1, editable_y, 0, 7U) &&
          !voxel_world.intersects_solid_aabb(1.1, static_cast<double>(editable_y) + 0.1, 0.1,
                                              1.9, static_cast<double>(editable_y) + 0.9, 0.9),
          "non-occluding water does not block the player collision volume");
    check(voxel_world.intersects_solid_aabb(0.1, static_cast<double>(editable_y), 0.1,
                                             0.9, static_cast<double>(editable_y) + 1.0, 0.9),
          "solid voxel still blocks movement after water material is placed nearby");
    check(voxel_world.set_block(6, editable_y, 4, 1U),
          "swept collision fixture creates a solid wall voxel");
    game::VoxelSweepResult horizontal_sweep{};
    const bool horizontal_sweep_ok = voxel_world.sweep_solid_aabb(
        4.2, static_cast<double>(editable_y) + 0.1, 4.1,
        4.8, static_cast<double>(editable_y) + 1.8, 4.9,
        4.0, 0.0, 2.5, horizontal_sweep);
    check(horizontal_sweep_ok && horizontal_sweep.collided_x &&
          std::abs(horizontal_sweep.dx - 1.2) < 1.0e-9 &&
          std::abs(horizontal_sweep.dz - 2.5) < 1.0e-9,
          "swept AABB prevents high-speed wall tunnelling and preserves axis-separated wall sliding");
    game::VoxelSweepResult reverse_sweep{};
    const bool reverse_sweep_ok = voxel_world.sweep_solid_aabb(
        7.2, static_cast<double>(editable_y) + 0.1, 4.1,
        7.8, static_cast<double>(editable_y) + 1.8, 4.9,
        -4.0, 0.0, 0.0, reverse_sweep);
    check(reverse_sweep_ok && reverse_sweep.collided_x &&
          std::abs(reverse_sweep.dx + 0.2) < 1.0e-9,
          "negative-axis sweep clips against the near face of a solid voxel");
    game::VoxelSweepResult vertical_sweep{};
    const bool vertical_sweep_ok = voxel_world.sweep_solid_aabb(
        0.1, static_cast<double>(editable_y) + 2.0, 0.1,
        0.9, static_cast<double>(editable_y) + 3.8, 0.9,
        0.0, -4.0, 0.0, vertical_sweep);
    check(vertical_sweep_ok && vertical_sweep.collided_y &&
          std::abs(vertical_sweep.dy + 1.0) < 1.0e-9,
          "downward swept AABB stops exactly on a voxel floor without tunnelling");
    game::VoxelSweepResult endpoint_contact{};
    const bool endpoint_contact_ok = voxel_world.sweep_solid_aabb(
        0.1, static_cast<double>(editable_y) + 2.0, 0.1,
        0.9, static_cast<double>(editable_y) + 3.8, 0.9,
        0.0, -1.0, 0.0, endpoint_contact);
    check(endpoint_contact_ok && endpoint_contact.collided_y &&
          std::abs(endpoint_contact.dy + 1.0) < 1.0e-9,
          "exact end-of-step floor contact is reported even when no penetration occurs");
    check(voxel_world.set_block(0, editable_y + 4, 0, 1U),
          "swept collision fixture creates a ceiling voxel");
    game::VoxelSweepResult ceiling_sweep{};
    const bool ceiling_sweep_ok = voxel_world.sweep_solid_aabb(
        0.1, static_cast<double>(editable_y) + 2.0, 0.1,
        0.9, static_cast<double>(editable_y) + 3.8, 0.9,
        0.0, 2.0, 0.0, ceiling_sweep);
    check(ceiling_sweep_ok && ceiling_sweep.collided_y &&
          std::abs(ceiling_sweep.dy - 0.2) < 1.0e-9,
          "upward swept AABB clips at a voxel ceiling");
    check(voxel_world.set_block(8, editable_y, 4, 7U),
          "swept collision fixture creates non-occluding water");
    game::VoxelSweepResult water_sweep{};
    const bool water_sweep_ok = voxel_world.sweep_solid_aabb(
        7.2, static_cast<double>(editable_y) + 0.1, 4.1,
        7.8, static_cast<double>(editable_y) + 1.8, 4.9,
        2.0, 0.0, 0.0, water_sweep);
    check(water_sweep_ok && !water_sweep.collided_x &&
          std::abs(water_sweep.dx - 2.0) < 1.0e-9,
          "swept collision passes through non-occluding water");
    game::VoxelSweepResult window_edge_sweep{};
    const bool window_edge_sweep_ok = voxel_world.sweep_solid_aabb(
        47.2, static_cast<double>(editable_y) + 0.1, 0.1,
        47.8, static_cast<double>(editable_y) + 1.8, 0.9,
        1.0, 0.0, 0.0, window_edge_sweep);
    check(window_edge_sweep_ok && window_edge_sweep.collided_x &&
          std::abs(window_edge_sweep.dx - 0.2) < 1.0e-9,
          "bounded generated-window edge behaves as a solid collision boundary instead of missing chunks becoming air");
    game::VoxelSweepResult overlap_sweep{};
    const bool overlap_sweep_ok = voxel_world.sweep_solid_aabb(
        0.1, static_cast<double>(editable_y) + 0.1, 0.1,
        0.9, static_cast<double>(editable_y) + 1.8, 0.9,
        1.0, 1.0, 1.0, overlap_sweep);
    check(overlap_sweep_ok && overlap_sweep.started_overlapping &&
          overlap_sweep.dx == 0.0 && overlap_sweep.dy == 0.0 && overlap_sweep.dz == 0.0,
          "swept AABB fails closed when the starting player volume already overlaps a solid voxel");
    game::VoxelSweepResult invalid_sweep{};
    check(!voxel_world.sweep_solid_aabb(
        0.1, static_cast<double>(editable_y) + 2.0, 0.1,
        0.9, static_cast<double>(editable_y) + 3.8, 0.9,
        17.0, 0.0, 0.0, invalid_sweep),
          "swept AABB rejects unbounded displacement requests");
    const auto voxel_mesh = voxel_world.build_mesh();
    bool voxel_mesh_finite = !voxel_mesh.empty();
    for (const auto& vertex : voxel_mesh) {
        if (!std::isfinite(vertex.x) || !std::isfinite(vertex.y) || !std::isfinite(vertex.z) ||
            !std::isfinite(vertex.r) || !std::isfinite(vertex.g) || !std::isfinite(vertex.b)) {
            voxel_mesh_finite = false;
            break;
        }
    }
    check(voxel_mesh_finite,
          "native voxel world builds finite greedy-meshed geometry from real 18-cubed chunk snapshots");
    game::VoxelWorld restored_world{0x123456789ABCDEF0ULL};
    const bool restored_generated = restored_world.generate();
    const bool restored_edits = restored_generated && restored_world.restore_edits(voxel_world.edits());
    check(restored_edits && restored_world.get_block(0, editable_y, 0) == 1U,
          "native voxel block edits replay deterministically into a regenerated world");
    game::VoxelWorld invalid_edge_world{0x123456789ABCDEF0ULL,
        world::ChunkPos{std::numeric_limits<std::int64_t>::max(), 0}};
    check(!invalid_edge_world.generate() && !invalid_edge_world.generated(),
          "native voxel world rejects an overflowing generated-window origin without mutation");

    SubChunkPool pool;
    SubChunk voxels{pool};
    check(voxels.get(0U) == 0U && voxels.bits_per_entry() == 0U, "new subchunk is one 0-bit air palette entry");
    const bool first_change = voxels.set(7U, 1U);
    (void)first_change;
    check(voxels.get(7U) == 1U && voxels.get(8U) == 0U && voxels.bits_per_entry() == 4U,
          "first distinct state promotes uniform storage to 4-bit palette");
    for (std::uint32_t state = 2U; state <= 15U; ++state) { const bool changed = voxels.set(state, static_cast<BlockStateId>(state)); (void)changed; }
    check(voxels.bits_per_entry() == 4U && voxels.palette_size() == 16U, "16 palette entries fit the 4-bit representation");
    const bool preserved_4_to_8 = voxels.get(2U) == 2U && voxels.get(7U) == 7U && voxels.get(15U) == 15U;
    check(preserved_4_to_8, "4-bit palette values survive writes before promotion");
    const bool seventeenth_change = voxels.set(17U, 17U);
    (void)seventeenth_change;
    check(voxels.bits_per_entry() == 8U && voxels.get(17U) == 17U, "17th state promotes storage to 8-bit palette");
    check(voxels.get(2U) == 2U && voxels.get(7U) == 7U && voxels.get(15U) == 15U,
          "4-to-8 bit promotion preserves all existing voxel values");

    SubChunk direct{pool};
    for (std::uint32_t i = 0U; i < 257U; ++i) { const bool changed = direct.set(i, static_cast<BlockStateId>(i)); (void)changed; }
    check(direct.bits_per_entry() == 16U && direct.get(256U) == 256U, "257th unique state promotes to direct 16-bit storage");
    check(direct.total_logical_bytes() == 8256U, "direct mode uses 64-byte handle plus 8192-byte voxel payload");
    check(direct.get(0U) == 0U && direct.get(15U) == 15U && direct.get(256U) == 256U,
          "8-to-16 bit promotion preserves canonical state IDs");

    SubChunk randomized{pool};
    std::array<BlockStateId, kSubChunkVoxelCount> reference{};
    std::mt19937_64 rng{0x4D494E4553484146ULL};
    for (std::uint32_t operation = 0U; operation < 20000U; ++operation) {
        const auto index = static_cast<std::uint32_t>(rng() % kSubChunkVoxelCount);
        const auto value = static_cast<BlockStateId>(rng() % 350U);
        const bool changed = randomized.set(index, value);
        (void)changed;
        reference[index] = value;
    }
    bool matches_reference = true;
    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
        if (randomized.get(i) != reference[i]) { matches_reference = false; break; }
    }
    check(matches_reference, "20,000 deterministic random palette writes match uint16 reference storage");
    check(!randomized.compact() && randomized.bits_per_entry() == 16U,
          "palette compaction leaves direct storage unchanged when more than 256 states are live");

    SubChunk compact_to_4{pool, 1U};
    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
        const bool changed = compact_to_4.set(i, static_cast<BlockStateId>(i == 16U ? 17U : (i % 16U) + 1U));
        (void)changed;
    }
    const bool removed_seventeenth = compact_to_4.set(16U, 1U);
    const auto revision_before_4 = compact_to_4.revision();
    const bool compacted_8_to_4 = removed_seventeenth && compact_to_4.bits_per_entry() == 8U
        && compact_to_4.palette_size() == 17U && compact_to_4.compact();
    bool compacted_4_values_match = compacted_8_to_4 && compact_to_4.bits_per_entry() == 4U
        && compact_to_4.palette_size() == 16U && compact_to_4.revision() == revision_before_4 + 1U;
    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount && compacted_4_values_match; ++i) {
        const auto expected = i == 16U ? 1U : static_cast<unsigned int>((i % 16U) + 1U);
        if (compact_to_4.get(i) != expected) compacted_4_values_match = false;
    }
    check(compacted_4_values_match, "palette compaction shrinks 17 live states to a 16-entry 4-bit palette");

    SubChunk compact_direct{pool};
    for (std::uint32_t i = 0U; i < 257U; ++i) {
        const bool changed = compact_direct.set(i, static_cast<BlockStateId>(i));
        (void)changed;
    }
    const bool direct_retains_width = compact_direct.bits_per_entry() == 16U
        && !compact_direct.compact() && compact_direct.bits_per_entry() == 16U;
    const bool removed_one_state = compact_direct.set(256U, 0U);
    const bool direct_to_8 = removed_one_state && compact_direct.compact()
        && compact_direct.bits_per_entry() == 8U && compact_direct.palette_size() == 256U
        && compact_direct.get(255U) == 255U && compact_direct.get(256U) == 0U;
    check(direct_retains_width && direct_to_8,
          "direct 16-bit storage compacts to 8-bit palette after live states fall to 256");

    SubChunk compact_uniform{pool};
    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
        const bool changed = compact_uniform.set(i, 7U);
        (void)changed;
    }
    check(compact_uniform.bits_per_entry() == 4U && compact_uniform.compact()
          && compact_uniform.bits_per_entry() == 0U && compact_uniform.palette_size() == 1U
          && compact_uniform.payload_bytes() == 0U && compact_uniform.get(4095U) == 7U,
          "palette compaction returns a uniform sub-chunk to zero-payload storage");

    PackedVertex packed = PackedVertex::encode(16U, 15U, 14U, Face::NegativeZ, 3U, 2U, 15U, 9U, 65530U, 0xA55AU);
    check(packed.x() == 16U && packed.y() == 15U && packed.z() == 14U, "PackedVertex position fields round trip");
    check(packed.face() == Face::NegativeZ && packed.uv_corner() == 3U && packed.ao() == 2U,
          "PackedVertex face/UV/AO fields round trip");
    check(packed.sky_light() == 15U && packed.block_light() == 9U && packed.texture_layer() == 65530U,
          "PackedVertex light and texture fields round trip");
    check(packed.flags() == 0xA55AU && packed.reserved() == 0U, "PackedVertex flags and reserved bits round trip");

    std::array<BlockMaterial, 2> materials{};
    materials[1] = BlockMaterial{{1U, 2U, 3U}, RenderPass::Opaque,
        static_cast<std::uint8_t>(MaterialRenderable | MaterialOccludes)};
    ChunkSnapshot18 one_cube{};
    one_cube.at(1U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    const auto cube_mesh = BinaryGreedyMesher::build(one_cube, materials);
    check(cube_mesh.pass(RenderPass::Opaque).vertices.size() == 24U,
          "single voxel produces six greedy quads (24 vertices)");
    check(cube_mesh.pass(RenderPass::Opaque).indices.size() == 36U,
          "single voxel produces 36 triangle indices");

    ChunkSnapshot18 two_cubes{};
    two_cubes.at(1U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    two_cubes.at(2U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    const auto joined_mesh = BinaryGreedyMesher::build(two_cubes, materials);
    check(joined_mesh.pass(RenderPass::Opaque).vertices.size() == 24U,
          "adjacent equal voxels merge to six exterior quads and cull shared face");

    ChunkSnapshot18 border_cube{};
    border_cube.at(16U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    border_cube.at(17U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    const auto border_mesh = BinaryGreedyMesher::build(border_cube, materials);
    check(border_mesh.pass(RenderPass::Opaque).vertices.size() == 20U,
          "18-cubed neighbour halo removes a boundary face");

    bool all_six_halos = true;
    const std::array<std::array<std::uint32_t, 6>, 6> halo_cases{{
        {{16U, 1U, 1U, 17U, 1U, 1U}}, {{1U, 1U, 1U, 0U, 1U, 1U}},
        {{1U, 16U, 1U, 1U, 17U, 1U}}, {{1U, 1U, 1U, 1U, 0U, 1U}},
        {{1U, 1U, 16U, 1U, 1U, 17U}}, {{1U, 1U, 1U, 1U, 1U, 0U}},
    }};
    for (const auto& item : halo_cases) {
        ChunkSnapshot18 halo{};
        halo.at(item[0], item[1], item[2]) = VoxelCell{1U, 0xF0U, 0U};
        halo.at(item[3], item[4], item[5]) = VoxelCell{1U, 0xF0U, 0U};
        const auto output = BinaryGreedyMesher::build(halo, materials);
        if (output.pass(RenderPass::Opaque).vertices.size() != 20U) all_six_halos = false;
    }
    check(all_six_halos, "neighbour halo suppresses faces on all six sub-chunk boundaries");

    std::array<BlockMaterial, 3> pass_materials{};
    pass_materials[1] = materials[1];
    pass_materials[2] = BlockMaterial{{4U, 5U, 6U}, RenderPass::Cutout,
        static_cast<std::uint8_t>(MaterialRenderable)};
    ChunkSnapshot18 cutout_snapshot{};
    cutout_snapshot.at(1U, 1U, 1U) = VoxelCell{2U, 0xF0U, 0U};
    const auto cutout_mesh = BinaryGreedyMesher::build(cutout_snapshot, pass_materials);
    check(cutout_mesh.pass(RenderPass::Opaque).vertices.empty() &&
          cutout_mesh.pass(RenderPass::Cutout).vertices.size() == 24U,
          "cutout material is emitted into its own render pass");

    TestWorld world{};
    world.cells[3U] = 9U;
    RaycastQuery query{
        .origin = {0.5, 0.5, 0.5}, .direction = {1.0, 0.0, 0.0}, .max_distance = 8.0,
        .context = &world, .get_block = get_block, .is_targetable = targetable,
    };
    BlockHit hit{};
    check(raycast_voxels(query, hit), "DDA hits a non-air voxel");
    check(hit.x == 3 && hit.state == 9U && hit.entered_face == HitFace::NegativeX,
          "DDA reports the correct cell, state and entry face");
    check(std::abs(hit.distance - 2.5) < 1.0e-9, "DDA returns metric block-space distance");

    TestWorld negative_world{};
    negative_world.cells[0U] = 5U;
    RaycastQuery negative_query{
        .origin = {1.0, 0.5, 0.5}, .direction = {-1.0, 0.0, 0.0}, .max_distance = 2.0,
        .context = &negative_world, .get_block = get_block, .is_targetable = targetable,
    };
    check(raycast_voxels(negative_query, hit) && hit.x == 0 && hit.distance == 0.0,
          "DDA handles negative rays starting exactly on a voxel boundary");
    query.max_distance = 2.49;
    check(!raycast_voxels(query, hit), "DDA does not report a hit beyond max distance");
    query.max_distance = 8.0;
    query.direction = {0.0, 0.0, 0.0};
    check(!raycast_voxels(query, hit), "DDA rejects a zero-length direction vector");

    // Exact edge/corner crossings advance every tied axis. A voxel touched only
    // at a zero-area edge is not considered entered by the ray.
    struct GridWorld3D { std::array<BlockStateId, 64> cells{}; } grid{};
    const auto grid_index = [](std::int64_t x, std::int64_t y, std::int64_t z) -> std::size_t {
        return static_cast<std::size_t>(x + 4 * (y + 4 * z));
    };
    const auto grid_get = [](const void* context, std::int64_t x, std::int64_t y, std::int64_t z) noexcept -> BlockStateId {
        const auto& data = *static_cast<const GridWorld3D*>(context);
        if (x < 0 || y < 0 || z < 0 || x >= 4 || y >= 4 || z >= 4) return 0U;
        return data.cells[static_cast<std::size_t>(x + 4 * (y + 4 * z))];
    };
    grid.cells[grid_index(1, 1, 1)] = 6U;
    RaycastQuery corner_query{
        .origin = {0.5, 0.5, 0.5}, .direction = {1.0, 1.0, 1.0}, .max_distance = 4.0,
        .context = &grid, .get_block = grid_get, .is_targetable = targetable,
    };
    const bool corner_hit = raycast_voxels(corner_query, hit);
    check(corner_hit && hit.x == 1 && hit.y == 1 && hit.z == 1 &&
          hit.entered_face == HitFace::NegativeX,
          "DDA advances all tied axes and chooses stable X-priority corner face");
    grid.cells.fill(0U);
    grid.cells[grid_index(1, 0, 0)] = 6U;
    check(!raycast_voxels(corner_query, hit),
          "DDA does not hit a voxel touched only at a zero-area corner");

    // Faces with different packed lighting must remain separate mesh keys.
    ChunkSnapshot18 lit_pair{};
    lit_pair.at(1U, 1U, 1U) = VoxelCell{1U, 0xF0U, 0U};
    lit_pair.at(2U, 1U, 1U) = VoxelCell{1U, 0xE0U, 0U};
    const auto lit_mesh = BinaryGreedyMesher::build(lit_pair, materials);
    check(lit_mesh.pass(RenderPass::Opaque).vertices.size() == 40U,
          "greedy mesher does not merge adjacent faces with different light values");

    FixedStepClock clock{};
    std::uint32_t steps = 0U;
    const auto result = clock.advance(0.1, [&steps](double step) {
        if (std::abs(step - 0.05) < 1.0e-12) ++steps;
    });
    check(result.steps == 2U && steps == 2U && clock.tick() == 2U,
          "fixed-step clock executes two 50ms ticks for a 100ms frame");
    const auto stall = clock.advance(5.0, [](double) {});
    check(stall.steps == 5U && stall.dropped_seconds > 4.0,
          "fixed-step clock bounds catch-up after a long stall");

    using namespace mineshaft::core;
    using namespace mineshaft::render;

    WorldOriginRebaser origin{};
    auto origin_result = origin.update({191.0, 0.0, 0.0});
    check(origin_result.valid && !origin_result.changed, "render origin remains stable inside the 192-block hysteresis threshold");
    origin_result = origin.update({193.0, 0.0, 0.0});
    check(origin_result.valid && origin_result.changed && origin.origin_blocks()[0] == 256 && origin_result.origin_delta.x == 256.0,
          "render origin snaps to a 256-block grid after the threshold");
    Vec3f relative{};
    check(origin.to_render_relative({10'001.0, 4.0, -2.0}, relative) && relative.x == 9'745.0F,
          "camera-relative transform subtracts the exact double-precision origin");
    WorldOriginRebaser far_origin{};
    const auto positive_update = far_origin.update({10'001.0, 0.0, 0.0});
    check(positive_update.changed && far_origin.origin_blocks()[0] == 9'984,
          "10,001-block camera position rebases to the nearest 256-block grid point");
    WorldOriginRebaser negative_origin{};
    check(negative_origin.update({-10'001.0, 0.0, 0.0}).changed && negative_origin.origin_blocks()[0] == -9'984,
          "negative world coordinates use symmetric nearest-grid origin rebasing");
    check(!negative_origin.update({std::numeric_limits<double>::infinity(), 0.0, 0.0}).valid
          && !negative_origin.to_render_relative({0.0, std::numeric_limits<double>::quiet_NaN(), 0.0}, relative),
          "render origin rejects non-finite coordinates without mutating state");

    alignas(256) std::array<std::byte, 1024> staging_memory{};
    StagingRing staging{staging_memory};
    const auto first = staging.reserve(700U, 256U);
    check(staging.valid() && static_cast<bool>(first) && first.slice.offset == 0U,
          "GPU staging ring reserves an aligned slice from mapped memory");
    if (first) {
        const auto bytes = staging.view(first.slice);
        check(bytes.size() == 700U, "staging slice exposes exactly its reserved mapped byte range");
        bytes[0] = std::byte{0x5AU};
        check(staging.commit(first.slice, 5U) == StagingError::None,
              "staging reservation commits against a timeline-semaphore value");
        check(staging.view(first.slice).empty(), "committed staging slices are no longer exposed for CPU mutation");
    }
    check(staging.reserve(400U, 16U).error == StagingError::OutOfSpace,
          "staging ring does not overwrite data still referenced by the GPU");
    check(staging.retire(4U) == 0U && staging.retire(5U) == 1U && staging.free_bytes() == 1024U,
          "staging ring reclaims only allocations whose timeline value has completed");

    alignas(256) std::array<std::byte, 1024> wrap_memory{};
    StagingRing wrap_ring{wrap_memory};
    const auto old_slice = wrap_ring.reserve(700U, 4U);
    const bool old_committed = old_slice && wrap_ring.commit(old_slice.slice, 10U) == StagingError::None;
    const auto old_retired = wrap_ring.retire(10U);
    const auto wrapped = wrap_ring.reserve(400U, 4U);
    const auto after_wrap = wrap_ring.reserve(300U, 4U);
    check(old_committed && old_retired == 1U && wrapped && wrapped.slice.offset == 0U
          && after_wrap && after_wrap.slice.offset == 400U,
          "staging ring wraps without returning a physically non-contiguous slice");
    check(wrap_ring.commit(wrapped.slice, 12U) == StagingError::None
          && wrap_ring.commit(after_wrap.slice, 11U) == StagingError::TimelineValueOutOfOrder
          && wrap_ring.commit(after_wrap.slice, 12U) == StagingError::None,
          "staging ring enforces monotonic GPU timeline commit order");
    check(wrap_ring.retire(11U) == 0U && wrap_ring.retire(12U) == 2U,
          "staging ring retires wrapped allocations in FIFO timeline order");

    alignas(256) std::array<std::byte, 4096> invalid_memory{};
    StagingRing validation_ring{invalid_memory};
    check(validation_ring.reserve(0U, 4U).error == StagingError::InvalidSize
          && validation_ring.reserve(8U, 3U).error == StagingError::InvalidAlignment,
          "staging ring rejects empty allocations and non-power-of-two alignment");
    const auto stale = validation_ring.reserve(4U, 4U);
    const bool stale_commit = stale && validation_ring.commit(stale.slice, 1U) == StagingError::None;
    const auto stale_retire = validation_ring.retire(1U);
    check(stale_commit && stale_retire == 1U
          && validation_ring.commit(stale.slice, 2U) == StagingError::InvalidOrStaleSlice,
          "staging ring rejects double commits and stale allocation tokens");
    bool queue_filled = true;
    for (std::size_t i = 0U; i < StagingRing::kMaxInFlightAllocations; ++i) {
        if (!validation_ring.reserve(1U, 1U)) { queue_filled = false; break; }
    }
    check(queue_filled && validation_ring.reserve(1U, 1U).error == StagingError::RecordQueueFull,
          "staging ring bounds metadata to 512 in-flight allocation records");

    alignas(256) std::array<std::byte, 1024> cycle_memory{};
    StagingRing cycle_ring{cycle_memory};
    const auto cycle_first = cycle_ring.reserve(700U, 4U);
    const bool cycle_commit = cycle_first && cycle_ring.commit(cycle_first.slice, 3U) == StagingError::None;
    const auto cycle_retired = cycle_ring.retire(3U);
    const auto full_cycle = cycle_ring.reserve(1024U, 256U);
    check(cycle_commit && cycle_retired == 1U && full_cycle && full_cycle.slice.offset == 0U,
          "empty staging ring resets absolute cursors and recovers alignment padding");

    alignas(256) std::array<std::byte, 1024> cancel_memory{};
    StagingRing cancel_ring{cancel_memory};
    const auto cancel_a = cancel_ring.reserve(128U, 16U);
    const auto cancel_b = cancel_ring.reserve(256U, 16U);
    check(cancel_a && cancel_b
          && cancel_ring.cancel(cancel_a.slice) == StagingError::NotMostRecentReservation
          && cancel_ring.cancel(cancel_b.slice) == StagingError::None
          && cancel_ring.cancel(cancel_b.slice) == StagingError::InvalidOrStaleSlice,
          "staging ring permits safe LIFO cancellation of unsubmitted reservations only");
    check(cancel_ring.commit(cancel_a.slice, 1U) == StagingError::None
          && cancel_ring.view(cancel_a.slice).empty() && cancel_ring.retire(1U) == 1U,
          "committing a staging slice removes its writable CPU view until GPU retirement");

    using namespace mineshaft::world;
    using namespace mineshaft::generation;

    BlockAddress negative_address{};
    const bool located_negative = locate_block({-17, -1, -16}, negative_address);
    check(located_negative
          && negative_address.chunk.x == -2
          && negative_address.section_y == 3U
          && negative_address.chunk.z == -1
          && negative_address.local_x == 15U
          && negative_address.local_y == 15U
          && negative_address.local_z == 0U,
          "world block addressing uses floor division and zero-based vertical sections");

    BlockAddress bottom_address{};
    BlockAddress top_address{};
    const bool bottom_valid = locate_block({0, kWorldMinY, 0}, bottom_address);
    const bool top_valid = locate_block({0, kWorldMaxY, 0}, top_address);
    BlockAddress unchanged{.chunk = {77, 88}, .section_y = 9U, .local_x = 1U, .local_y = 2U, .local_z = 3U};
    const BlockAddress before_invalid = unchanged;
    const bool below_invalid = locate_block({0, static_cast<std::int64_t>(kWorldMinY) - 1, 0}, unchanged);
    const bool above_invalid = locate_block({0, static_cast<std::int64_t>(kWorldMaxY) + 1, 0}, unchanged);
    check(bottom_valid && top_valid
          && bottom_address.section_y == 0U && bottom_address.local_y == 0U
          && top_address.section_y == 23U && top_address.local_y == 15U
          && !below_invalid && !above_invalid && unchanged == before_invalid,
          "world addressing enforces Y=-64..319 across 24 sections without modifying failed output");

    bool all_indices_round_trip = true;
    for (std::uint32_t index = 0U; index < kBlocksPerSubChunkCount; ++index) {
        const auto local = local_from_index(static_cast<std::uint16_t>(index));
        const auto round_trip = local_index(local);
        if (!round_trip || *round_trip != index) { all_indices_round_trip = false; break; }
    }
    check(all_indices_round_trip && !local_index({16U, 0U, 0U}),
          "all 4096 local voxel indices round-trip through canonical XYZ coordinates");

    const BlockPos extreme_positions[] = {
        {std::numeric_limits<std::int64_t>::min(), 0, std::numeric_limits<std::int64_t>::min()},
        {std::numeric_limits<std::int64_t>::max(), 0, std::numeric_limits<std::int64_t>::max()},
    };
    bool extremes_round_trip = true;
    for (const BlockPos position : extreme_positions) {
        BlockAddress address{};
        BlockPos restored{};
        if (!locate_block(position, address) || !compose_block_position(address, restored) || restored != position) {
            extremes_round_trip = false;
            break;
        }
    }
    check(extremes_round_trip,
          "block addressing composes losslessly at signed 64-bit horizontal extremes");

    const auto task_seed = derive_task_seed(42U, 0U, -12, 35, 2U, 0xABCDEFU);
    check(derive_task_seed(42U, 0U, -12, 35, 2U, 0xABCDEFU) == task_seed
          && derive_task_seed(43U, 0U, -12, 35, 2U, 0xABCDEFU) != task_seed
          && derive_task_seed(42U, 1U, -12, 35, 2U, 0xABCDEFU) != task_seed
          && derive_task_seed(42U, 0U, -11, 35, 2U, 0xABCDEFU) != task_seed
          && derive_task_seed(42U, 0U, -12, 36, 2U, 0xABCDEFU) != task_seed
          && derive_task_seed(42U, 0U, -12, 35, 3U, 0xABCDEFU) != task_seed
          && derive_task_seed(42U, 0U, -12, 35, 2U, 0xABCDEEU) != task_seed
          && derive_task_seed(42U, 0U, std::numeric_limits<std::int64_t>::min(), 35, 2U, 0xABCDEFU) != task_seed,
          "generation task seed is reproducible and domain-separates all task identity fields");
    SplitMix64Rng splitmix_rng{0U};
    const bool rng_stable = splitmix_rng.next_u64() == 0xE220A8397B1DCDAFULL;
    const auto bounded_value = splitmix_rng.next_bounded(7U);
    const double unit_value = splitmix_rng.next_unit_double();
    check(rng_stable && !splitmix_rng.next_bounded(0U) && bounded_value && *bounded_value < 7U
          && unit_value >= 0.0 && unit_value < 1.0,
          "SplitMix64 stream has fixed reference output, unbiased bounds and [0,1) double samples");

    {
        SubChunkPool column_pool;
        ChunkColumn column{{-7, 12}, column_pool};
        bool sections_valid = column.position() == ChunkPos{-7, 12}
            && column.section_count() == 24U
            && column.section(0U) != nullptr
            && column.section(23U) != nullptr
            && column.section(24U) == nullptr
            && column.section(0U)->bits_per_entry() == 0U
            && column.section(23U)->get(0U) == 0U;
        for (std::uint8_t section_y = 0U; section_y < 24U; ++section_y) {
            const auto* current = column.section(section_y);
            if (current == nullptr || current->bits_per_entry() != 0U || current->get(0U) != 0U) {
                sections_valid = false;
                break;
            }
        }
        const bool last_section_write = column.section(23U)->set(4095U, BlockStateId{9U})
            && column.section(23U)->get(4095U) == 9U;
        check(sections_valid && last_section_write,
              "chunk column owns 24 addressable palette sub-chunks across the full vertical range");

        const GenerationTicket first_ticket = column.generation_ticket();
        std::atomic<std::uint32_t> wins{};
        std::thread first_worker([&] {
            if (column.try_advance(first_ticket, GenerationStage::StructureStarts)) {
                wins.fetch_add(1U, std::memory_order_relaxed);
            }
        });
        std::thread second_worker([&] {
            if (column.try_advance(first_ticket, GenerationStage::StructureStarts)) {
                wins.fetch_add(1U, std::memory_order_relaxed);
            }
        });
        first_worker.join();
        second_worker.join();
        check(wins.load(std::memory_order_relaxed) == 1U
              && column.generation_ticket().completed_stage == GenerationStage::StructureStarts
              && !column.try_advance(first_ticket, GenerationStage::StructureRefs)
              && !column.try_advance(column.generation_ticket(), GenerationStage::Features),
              "generation stage CAS allows one winner and rejects stale or skipped transitions");

        const GenerationTicket stale_ticket = column.generation_ticket();
        const bool invalidated = column.invalidate_generation();
        const GenerationTicket new_ticket = column.generation_ticket();
        check(invalidated && new_ticket.revision == stale_ticket.revision + 1U
              && new_ticket.completed_stage == GenerationStage::Empty
              && !column.try_advance(stale_ticket, GenerationStage::StructureRefs)
              && column.try_advance(new_ticket, GenerationStage::StructureStarts),
              "generation invalidation advances revision and rejects outstanding worker tickets");

        bool completed_all_stages = true;
        while (completed_all_stages) {
            const GenerationTicket ticket = column.generation_ticket();
            const auto current = static_cast<std::uint8_t>(ticket.completed_stage);
            if (ticket.completed_stage == GenerationStage::Full) break;
            const auto next = static_cast<GenerationStage>(static_cast<std::uint8_t>(current + 1U));
            if (!column.try_advance(ticket, next)) completed_all_stages = false;
        }
        check(completed_all_stages
              && column.generation_ticket().completed_stage == GenerationStage::Full
              && !column.try_advance(column.generation_ticket(), GenerationStage::Full),
              "generation pipeline advances through every ordered stage exactly once");
    }

    {
        SubChunkPool hash_pool;
        ChunkColumn empty_column{{-2, 5}, hash_pool};
        const std::uint64_t empty_hash = hash_column_state(empty_column, DimensionId{0U});
        check(empty_hash == 0x15E2AC2BDCC70D16ULL,
              "column state hash matches the version-1 canonical empty-column reference value");
        check(hash_column_state(empty_column, DimensionId{0U}) == empty_hash
              && hash_column_state(empty_column, DimensionId{1U}) != empty_hash,
              "column state hash is stable and includes the dimension identifier");

        ChunkColumn other_position{{-1, 5}, hash_pool};
        check(hash_column_state(other_position, DimensionId{0U}) != empty_hash,
              "column state hash includes full signed horizontal chunk coordinates");

        ChunkColumn compactable{{-2, 5}, hash_pool, BlockStateId{1U}};
        ChunkColumn canonical{{-2, 5}, hash_pool, BlockStateId{1U}};
        auto* compact_section = compactable.section(0U);
        auto* canonical_section = canonical.section(0U);
        bool initialized = compact_section != nullptr && canonical_section != nullptr;
        if (initialized) {
            for (std::uint32_t index = 0U; index < 15U; ++index) {
                initialized = initialized
                    && compact_section->set(index, static_cast<BlockStateId>(index + 2U))
                    && canonical_section->set(index, static_cast<BlockStateId>(index + 2U));
            }
            initialized = initialized && compact_section->set(15U, BlockStateId{17U})
                && compact_section->set(15U, BlockStateId{1U});
        }
        const std::uint64_t before_compaction = hash_column_state(compactable, DimensionId{0U});
        const std::uint64_t canonical_hash = hash_column_state(canonical, DimensionId{0U});
        const bool compacted = initialized && compact_section->bits_per_entry() == 8U
            && compact_section->compact();
        check(initialized && compacted && compact_section->bits_per_entry() == 4U
              && before_compaction == canonical_hash
              && hash_column_state(compactable, DimensionId{0U}) == canonical_hash,
              "canonical column hash ignores palette representation and survives compaction");

        const std::uint64_t before_edit = hash_column_state(canonical, DimensionId{0U});
        const bool edited = canonical_section != nullptr
            && canonical_section->set(4095U, BlockStateId{99U});
        check(edited && hash_column_state(canonical, DimensionId{0U}) != before_edit,
              "column state hash changes when a canonical voxel state changes");
    }

    {
        TerrainGenerator terrain_a{0x4D494E4553484146ULL, DimensionId{0U}};
        TerrainGenerator terrain_b{0x4D494E4553484146ULL, DimensionId{0U}};
        TerrainGenerator terrain_other_dimension{0x4D494E4553484146ULL, DimensionId{1U}};
        const auto first_sample = terrain_a.sample(-12'345, 9'876);
        const auto second_sample = terrain_b.sample(-12'345, 9'876);
        const auto dimension_sample = terrain_other_dimension.sample(-12'345, 9'876);
        check(terrain_a.noise_version() == 1U
              && first_sample.surface_y == 43
              && first_sample.biome == BiomeId::Ocean
              && first_sample.fields.continentalness == -15'906
              && first_sample.fields.erosion == -12'608
              && first_sample.fields.peaks_valleys == -3'382
              && first_sample.fields.temperature == -11'022
              && first_sample.fields.humidity == -5'930
              && first_sample.fields.weirdness == 9'545,
              "terrain generator version 1 matches its fixed-point golden sample");
        check(first_sample.surface_y == second_sample.surface_y
              && first_sample.biome == second_sample.biome
              && first_sample.fields.continentalness == second_sample.fields.continentalness
              && first_sample.fields.erosion == second_sample.fields.erosion
              && first_sample.fields.peaks_valleys == second_sample.fields.peaks_valleys
              && first_sample.fields.temperature == second_sample.fields.temperature
              && first_sample.fields.humidity == second_sample.fields.humidity
              && first_sample.fields.weirdness == second_sample.fields.weirdness,
              "fixed-point multi-field terrain sampler is deterministic for identical world identity");
        check(first_sample.fields.continentalness != dimension_sample.fields.continentalness
              || first_sample.fields.weirdness != dimension_sample.fields.weirdness
              || first_sample.surface_y != dimension_sample.surface_y,
              "terrain noise domains include the dimension identifier");
        const auto min_sample = terrain_a.sample(std::numeric_limits<std::int64_t>::min(),
                                                 std::numeric_limits<std::int64_t>::min());
        const auto max_sample = terrain_a.sample(std::numeric_limits<std::int64_t>::max(),
                                                 std::numeric_limits<std::int64_t>::max());
        check(min_sample.surface_y >= world::kWorldMinY && min_sample.surface_y <= world::kWorldMaxY
              && max_sample.surface_y >= world::kWorldMinY && max_sample.surface_y <= world::kWorldMaxY,
              "terrain sampling handles signed 64-bit horizontal coordinate extremes without overflow");

        SubChunkPool terrain_pool;
        ChunkColumn terrain_column{{-7, 12}, terrain_pool};
        TerrainGenerator test_sea_terrain{0x123456789ABCDEF0ULL, DimensionId{0U},
                                          TerrainGeneratorConfig{319}};
        const auto wrong_stage = test_sea_terrain.generate_noise(terrain_column);
        const auto first_stage = terrain_column.generation_ticket();
        const bool to_structures = terrain_column.try_advance(first_stage, GenerationStage::StructureStarts);
        const auto second_stage = terrain_column.generation_ticket();
        const bool to_refs = terrain_column.try_advance(second_stage, GenerationStage::StructureRefs);
        const auto third_stage = terrain_column.generation_ticket();
        const bool to_biomes = terrain_column.try_advance(third_stage, GenerationStage::Biomes);
        const auto known_sample = test_sea_terrain.sample((-7 * 16) + 3, (12 * 16) + 5);
        const auto noise_result = test_sea_terrain.generate_noise(terrain_column);
        const bool base_is_stone = read_local_block(terrain_column, 3U, 5U, known_sample.surface_y)
            == static_cast<BlockStateId>(TerrainBlockId::Stone);
        const bool base_above_is_air = read_local_block(terrain_column, 3U, 5U,
            static_cast<std::int32_t>(known_sample.surface_y) + 1)
            == static_cast<BlockStateId>(TerrainBlockId::Air);
        check(wrong_stage.error == TerrainGenerationError::WrongGenerationStage
              && to_structures && to_refs && to_biomes && static_cast<bool>(noise_result)
              && terrain_column.generation_ticket().completed_stage == GenerationStage::Noise
              && noise_result.stats.solid_blocks_written > 0U
              && base_is_stone && base_above_is_air,
              "base terrain stage fills solid stone columns and advances Biomes to Noise");
        const auto surface_result = test_sea_terrain.apply_surface_rules(terrain_column);
        check(static_cast<bool>(surface_result)
              && terrain_column.generation_ticket().completed_stage == GenerationStage::Surface
              && surface_result.stats.surface_blocks_written >= 256U
              && surface_result.stats.water_blocks_written > 0U
              && read_local_block(terrain_column, 3U, 5U, known_sample.surface_y + 1)
                  == static_cast<BlockStateId>(TerrainBlockId::Water)
              && read_local_block(terrain_column, 3U, 5U, 319)
                  == static_cast<BlockStateId>(TerrainBlockId::Water)
              && test_sea_terrain.apply_surface_rules(terrain_column).error
                  == TerrainGenerationError::WrongGenerationStage,
              "surface rules apply biome top layers, ocean fill and the Noise-to-Surface transition");

        check(hash_column_state(terrain_column, DimensionId{0U}) == 0x4E8831B6C8D8D522ULL,
              "version-1 terrain generation matches its golden whole-column content hash");

        SubChunkPool overflow_pool;
        ChunkColumn overflow_column{{std::numeric_limits<std::int64_t>::max(), 0}, overflow_pool};
        const auto overflow_ticket = overflow_column.generation_ticket();
        const bool overflow_1 = overflow_column.try_advance(overflow_ticket, GenerationStage::StructureStarts);
        const auto overflow_ticket_2 = overflow_column.generation_ticket();
        const bool overflow_2 = overflow_column.try_advance(overflow_ticket_2, GenerationStage::StructureRefs);
        const auto overflow_ticket_3 = overflow_column.generation_ticket();
        const bool overflow_3 = overflow_column.try_advance(overflow_ticket_3, GenerationStage::Biomes);
        check(overflow_1 && overflow_2 && overflow_3
              && test_sea_terrain.generate_noise(overflow_column).error
                  == TerrainGenerationError::UnrepresentableChunkCoordinate
              && overflow_column.generation_ticket().completed_stage == GenerationStage::Biomes,
              "terrain generation rejects chunk origins whose 16-block extent overflows int64");
    }

    {
        using namespace mineshaft::lighting;
        LightInput sky_input{};
        sky_input.incoming_sky.fill(15U);
        LightVolume sky_volume{};
        const bool sky_solved = solve_reference_light(sky_input, sky_volume);
        check(sky_solved && sky_volume.at(7U, 0U, 9U).sky() == 15U
              && sky_volume.at(7U, 15U, 9U).sky() == 15U
              && sky_volume.at(7U, 8U, 9U).block() == 0U,
              "reference lighting preserves full direct skylight through transparent columns");

        LightInput blocked_sky_input{};
        blocked_sky_input.incoming_sky.fill(15U);
        for (std::uint32_t z = 0U; z < 16U; ++z) {
            for (std::uint32_t x = 0U; x < 16U; ++x) {
                blocked_sky_input.materials[LightVolume::index(x, 8U, z)].opacity = 15U;
            }
        }
        LightVolume blocked_sky{};
        const bool blocked_solved = solve_reference_light(blocked_sky_input, blocked_sky);
        check(blocked_solved && blocked_sky.at(7U, 9U, 9U).sky() == 15U
              && blocked_sky.at(7U, 8U, 9U).sky() == 0U
              && blocked_sky.at(7U, 7U, 9U).sky() == 0U,
              "opaque full-section ceiling stops direct and propagated skylight");

        LightInput emitter_input{};
        const std::uint32_t emitter = LightVolume::index(7U, 8U, 8U);
        emitter_input.materials[emitter].block_emission = 15U;
        LightVolume emitter_light{};
        const bool emitter_solved = solve_reference_light(emitter_input, emitter_light);
        check(emitter_solved && emitter_light.at(7U, 8U, 8U).block() == 15U
              && emitter_light.at(8U, 8U, 8U).block() == 14U
              && emitter_light.at(9U, 8U, 8U).block() == 13U,
              "block emission propagates six-directionally with one-level air attenuation");

        LightInput wall_input{};
        wall_input.materials[emitter].block_emission = 15U;
        for (std::uint32_t z = 0U; z < 16U; ++z) {
            for (std::uint32_t y = 0U; y < 16U; ++y) {
                wall_input.materials[LightVolume::index(8U, y, z)].opacity = 15U;
            }
        }
        wall_input.materials[LightVolume::index(6U, 8U, 8U)].opacity = 3U;
        LightVolume wall_light{};
        const bool wall_solved = solve_reference_light(wall_input, wall_light);
        check(wall_solved && wall_light.at(6U, 8U, 8U).block() == 12U
              && wall_light.at(9U, 8U, 8U).block() == 0U,
              "material opacity attenuates entry and a full opaque wall blocks light leakage");

        ChunkSnapshot18 light_snapshot{};
        light_snapshot.at(1U, 1U, 1U).state_id = 42U;
        light_snapshot.at(1U, 1U, 1U).packed_ao_flags = 3U;
        light_snapshot.at(0U, 0U, 0U).packed_light = 0xA5U;
        apply_to_snapshot(emitter_light, light_snapshot);
        check(light_snapshot.at(8U, 9U, 9U).packed_light
                  == LightChannels::encode(0U, 15U).packed
              && light_snapshot.at(1U, 1U, 1U).state_id == 42U
              && light_snapshot.at(1U, 1U, 1U).packed_ao_flags == 3U
              && light_snapshot.at(0U, 0U, 0U).packed_light == 0xA5U,
              "lighting result copies only into padded snapshot interior and preserves state, AO and halo");

        LightInput random_input{};
        std::mt19937_64 light_rng{0x4C49474854494E47ULL};
        for (std::uint32_t index = 0U; index < kLightVoxelCount; ++index) {
            random_input.materials[index].opacity = static_cast<std::uint8_t>(light_rng() % 16U);
        }
        for (std::uint32_t source = 0U; source < 48U; ++source) {
            const auto index = static_cast<std::uint32_t>(light_rng() % kLightVoxelCount);
            const auto emission = static_cast<std::uint8_t>(1U + (light_rng() % 15U));
            random_input.materials[index].block_emission =
                std::max(random_input.materials[index].block_emission, emission);
        }
        LightVolume random_light{};
        bool random_solved = solve_reference_light(random_input, random_light);
        std::array<std::uint8_t, kLightVoxelCount> expected_block{};
        std::priority_queue<std::pair<std::uint8_t, std::uint16_t>> oracle_queue;
        for (std::uint32_t index = 0U; index < kLightVoxelCount; ++index) {
            const auto emission = random_input.materials[index].block_emission;
            if (emission != 0U) {
                expected_block[index] = emission;
                oracle_queue.emplace(emission, static_cast<std::uint16_t>(index));
            }
        }
        while (!oracle_queue.empty()) {
            const auto [level, raw_index] = oracle_queue.top();
            oracle_queue.pop();
            const std::uint32_t index = raw_index;
            if (expected_block[index] != level || level <= 1U) continue;
            const std::uint32_t x = index % 16U;
            const std::uint32_t z = (index / 16U) % 16U;
            const std::uint32_t y = index / 256U;
            const auto oracle_relax = [&](std::uint32_t nx, std::uint32_t ny, std::uint32_t nz) {
                const std::uint32_t next = LightVolume::index(nx, ny, nz);
                const std::uint8_t cost = std::max<std::uint8_t>(1U, random_input.materials[next].opacity);
                if (level <= cost) return;
                const std::uint8_t candidate = static_cast<std::uint8_t>(level - cost);
                if (candidate > expected_block[next]) {
                    expected_block[next] = candidate;
                    oracle_queue.emplace(candidate, static_cast<std::uint16_t>(next));
                }
            };
            if (x < 15U) oracle_relax(x + 1U, y, z);
            if (x > 0U) oracle_relax(x - 1U, y, z);
            if (y < 15U) oracle_relax(x, y + 1U, z);
            if (y > 0U) oracle_relax(x, y - 1U, z);
            if (z < 15U) oracle_relax(x, y, z + 1U);
            if (z > 0U) oracle_relax(x, y, z - 1U);
        }
        bool matches_oracle = random_solved;
        for (std::uint32_t index = 0U; index < kLightVoxelCount && matches_oracle; ++index) {
            const std::uint32_t x = index % 16U;
            const std::uint32_t z = (index / 16U) % 16U;
            const std::uint32_t y = index / 256U;
            matches_oracle = random_light.at(x, y, z).block() == expected_block[index];
        }
        check(matches_oracle,
              "bounded light queue matches an independent priority-queue oracle on randomized opacity and emitters");

        LightVolume unchanged_output{};
        unchanged_output.packed.fill(0xA5U);
        LightInput invalid_input{};
        invalid_input.materials[0U].opacity = 16U;
        const bool invalid_accepted = solve_reference_light(invalid_input, unchanged_output);
        check(!invalid_accepted && unchanged_output.packed[0U] == 0xA5U
              && unchanged_output.packed.back() == 0xA5U,
              "lighting solver rejects non-4-bit material inputs without mutating output");
    }


    {
        using namespace mineshaft::world;
        ChunkColumn nw{{-11, 19}, pool};
        ChunkColumn north{{-10, 19}, pool};
        ChunkColumn ne{{-9, 19}, pool};
        ChunkColumn west{{-11, 20}, pool};
        ChunkColumn center{{-10, 20}, pool};
        ChunkColumn east{{-9, 20}, pool};
        ChunkColumn sw{{-11, 21}, pool};
        ChunkColumn south{{-10, 21}, pool};
        ChunkColumn se{{-9, 21}, pool};
        const std::array<const ChunkColumn*, 9> columns{
            &nw, &north, &ne, &west, &center, &east, &sw, &south, &se};
        const ChunkNeighborhoodView view{columns};
        constexpr std::uint8_t target_section = 12U;
        constexpr std::uint32_t base_y = static_cast<std::uint32_t>(target_section) * 16U;
        (void)center.section(target_section)->set(SubChunk::index_of(0U, 0U, 0U), 101U);
        (void)west.section(target_section)->set(SubChunk::index_of(15U, 0U, 0U), 102U);
        (void)east.section(target_section)->set(SubChunk::index_of(0U, 0U, 0U), 103U);
        (void)center.section(static_cast<std::uint8_t>(target_section - 1U))->set(SubChunk::index_of(0U, 15U, 0U), 104U);
        (void)center.section(static_cast<std::uint8_t>(target_section + 1U))->set(SubChunk::index_of(0U, 0U, 0U), 105U);
        (void)nw.section(target_section)->set(SubChunk::index_of(15U, 0U, 15U), 106U);

        ChunkSnapshot18 snapshot{};
        ChunkSnapshotStamp snapshot_stamp{};
        const auto built = build_chunk_snapshot(view, target_section, snapshot, snapshot_stamp);
        check(built && snapshot.at(1U, 1U, 1U).state_id == 101U
              && snapshot.at(0U, 1U, 1U).state_id == 102U
              && snapshot.at(17U, 1U, 1U).state_id == 103U,
              "neighbour snapshot copies center and both horizontal face halos");
        check(snapshot.at(1U, 0U, 1U).state_id == 104U
              && snapshot.at(1U, 17U, 1U).state_id == 105U,
              "neighbour snapshot crosses the vertical sub-chunk boundary in both directions");
        check(snapshot.at(0U, 1U, 0U).state_id == 106U
              && snapshot_stamp.center == ChunkPos{-10, 20}
              && snapshot_stamp.section_y == target_section,
              "neighbour snapshot includes diagonal corner halos and deterministic stamp identity");
        check(is_chunk_snapshot_current(view, snapshot_stamp),
              "neighbour snapshot remains current while all captured columns are unchanged");

        (void)center.section(target_section)->set(SubChunk::index_of(1U, 0U, 0U), 107U);
        check(!is_chunk_snapshot_current(view, snapshot_stamp),
              "a voxel edit invalidates the captured neighbour snapshot revision stamp");

        ChunkSnapshot18 bottom_snapshot{};
        ChunkSnapshotStamp bottom_stamp{};
        const auto bottom_build = build_chunk_snapshot(view, 0U, bottom_snapshot, bottom_stamp);
        ChunkSnapshot18 top_snapshot{};
        ChunkSnapshotStamp top_stamp{};
        const auto top_build = build_chunk_snapshot(view, 23U, top_snapshot, top_stamp);
        check(bottom_build && bottom_snapshot.at(1U, 0U, 1U).state_id == 0U
              && top_build && top_snapshot.at(1U, 17U, 1U).state_id == 0U,
              "neighbour snapshot treats world Y=-65 and Y=320 as air boundaries");

        std::array<const ChunkColumn*, 9> sparse_columns{};
        sparse_columns[4U] = &center;
        ChunkNeighborhoodView sparse_view{sparse_columns};
        ChunkSnapshot18 sparse_snapshot{};
        ChunkSnapshotStamp sparse_stamp{};
        const auto sparse_build = build_chunk_snapshot(sparse_view, target_section, sparse_snapshot, sparse_stamp);
        check(sparse_build && sparse_snapshot.at(0U, 1U, 1U).state_id == 0U
              && is_chunk_snapshot_current(sparse_view, sparse_stamp),
              "missing neighbour columns are explicit air in a valid streaming snapshot");
        sparse_columns[3U] = &west;
        const ChunkNeighborhoodView loaded_view{sparse_columns};
        check(!is_chunk_snapshot_current(loaded_view, sparse_stamp),
              "a newly loaded neighbour invalidates the earlier air-halo snapshot");

        ChunkSnapshot18 unchanged_snapshot{};
        unchanged_snapshot.at(1U, 1U, 1U).state_id = 777U;
        ChunkSnapshotStamp unchanged_stamp{};
        unchanged_stamp.center = {77, 88};
        const auto bad_section = build_chunk_snapshot(view, 24U, unchanged_snapshot, unchanged_stamp);
        check(bad_section.error == SnapshotBuildError::InvalidSection
              && unchanged_snapshot.at(1U, 1U, 1U).state_id == 777U
              && unchanged_stamp.center == ChunkPos{77, 88},
              "snapshot builder rejects invalid section indexes without mutating outputs");

        ChunkColumn wrong_east{{500, 500}, pool};
        auto wrong_columns = columns;
        wrong_columns[5U] = &wrong_east;
        ChunkSnapshotStamp mismatch_stamp{};
        const auto mismatch = build_chunk_snapshot(ChunkNeighborhoodView{wrong_columns},
            target_section, unchanged_snapshot, mismatch_stamp);
        check(mismatch.error == SnapshotBuildError::NeighborCoordinateMismatch
              && unchanged_snapshot.at(1U, 1U, 1U).state_id == 777U,
              "snapshot builder rejects a neighbour installed at the wrong chunk coordinate");

        std::array<const ChunkColumn*, 9> absent_center_columns{};
        ChunkSnapshotStamp absent_center_stamp{};
        const auto absent_center = build_chunk_snapshot(ChunkNeighborhoodView{absent_center_columns},
            target_section, unchanged_snapshot, absent_center_stamp);
        check(absent_center.error == SnapshotBuildError::MissingCenter,
              "snapshot builder requires the center column to exist");
        (void)base_y;
    }

    using namespace mineshaft::persistence;
    constexpr std::array<std::byte, 9> codec_crc_reference{
        std::byte{'1'}, std::byte{'2'}, std::byte{'3'}, std::byte{'4'}, std::byte{'5'},
        std::byte{'6'}, std::byte{'7'}, std::byte{'8'}, std::byte{'9'}};
    check(crc32c(codec_crc_reference) == 0xE3069283U,
          "CRC32C matches the standard 123456789 reference vector");
    const auto first_region_slot = region_local_index(0U, 0U);
    const auto last_region_slot = region_local_index(31U, 31U);
    check(first_region_slot == 0U && last_region_slot == 1023U
          && !region_local_index(32U, 0U).has_value(),
          "32x32 region slot mapping is bounded and row-major");

    constexpr std::array<std::byte, 7> saved_payload{
        std::byte{0x10}, std::byte{0x20}, std::byte{0x30}, std::byte{0x40},
        std::byte{0x50}, std::byte{0x60}, std::byte{0x70}};
    std::array<std::byte, kChunkRecordHeaderBytes + saved_payload.size()> encoded_record{};
    std::uint32_t encoded_record_bytes = 999U;
    const bool codec_record_encoded = encode_chunk_record(0x12345678U, saved_payload,
        encoded_record, encoded_record_bytes) == RegionCodecError::None;
    RegionMetadata codec_region_metadata{};
    codec_region_metadata.identity = RegionIdentity{std::numeric_limits<std::int64_t>::min(),
        std::numeric_limits<std::int64_t>::max(), 7U, 0x1122334455667788ULL};
    const auto saved_slot = region_local_index(1U, 2U);
    if (saved_slot.has_value()) {
        codec_region_metadata.entries[*saved_slot] = RegionDirectoryEntry{
            kRegionMetadataBytes, static_cast<std::uint32_t>(saved_payload.size()),
            static_cast<std::uint32_t>(saved_payload.size()), crc32c(saved_payload),
            kRegionSchemaFlagsV1};
    }
    std::array<std::byte, kRegionMetadataBytes> codec_metadata_bytes{};
    const auto encoded_metadata_error = encode_region_metadata(codec_region_metadata, codec_metadata_bytes);
    check(codec_record_encoded && encoded_record_bytes == encoded_record.size()
          && encoded_metadata_error == RegionCodecError::None
          && std::to_integer<std::uint8_t>(codec_metadata_bytes[4U]) == kRegionFormatVersion,
          "region metadata v2 and a version-1 raw chunk record encode into fixed-size buffers");

    RegionMetadata codec_decoded_metadata{};
    const std::uint64_t codec_complete_region_bytes = kRegionMetadataBytes + encoded_record.size();
    const auto decoded_metadata_error = decode_region_metadata(codec_metadata_bytes,
        codec_complete_region_bytes, codec_decoded_metadata);
    check(decoded_metadata_error == RegionCodecError::None
          && codec_decoded_metadata.identity.region_x == std::numeric_limits<std::int64_t>::min()
          && codec_decoded_metadata.identity.region_z == std::numeric_limits<std::int64_t>::max()
          && codec_decoded_metadata.identity.dimension == 7U
          && codec_decoded_metadata.identity.saved_revision == 0x1122334455667788ULL
          && codec_decoded_metadata.entries[*saved_slot].offset == kRegionMetadataBytes,
          "region header round-trips signed 64-bit region coordinates and directory metadata");

    std::array<std::byte, saved_payload.size()> codec_decoded_payload{};
    codec_decoded_payload.fill(std::byte{0xA5});
    std::uint32_t codec_decoded_generation = 0U;
    const auto codec_record_decode_error = decode_chunk_record(encoded_record,
        codec_decoded_metadata.entries[*saved_slot], codec_decoded_payload, codec_decoded_generation);
    check(codec_record_decode_error == RegionCodecError::None && codec_decoded_generation == 0x12345678U
          && codec_decoded_payload == saved_payload,
          "chunk record validates header and payload CRC32C before restoring bytes");

    auto codec_overlapping_record = encoded_record;
    const auto codec_overlap_error = decode_chunk_record(
        codec_overlapping_record, codec_decoded_metadata.entries[*saved_slot],
        std::span<std::byte>{codec_overlapping_record}.subspan(kChunkRecordHeaderBytes - 2U,
            saved_payload.size()), codec_decoded_generation);
    check(codec_overlap_error == RegionCodecError::None
          && std::equal(saved_payload.begin(), saved_payload.end(),
              codec_overlapping_record.begin() + static_cast<std::ptrdiff_t>(kChunkRecordHeaderBytes - 2U)),
          "chunk record decode safely supports overlapping source and destination spans");

    auto codec_bad_record = encoded_record;
    codec_bad_record.back() ^= std::byte{0x01};
    codec_decoded_payload.fill(std::byte{0xA5});
    codec_decoded_generation = 55U;
    const auto codec_bad_payload_error = decode_chunk_record(codec_bad_record,
        codec_decoded_metadata.entries[*saved_slot], codec_decoded_payload, codec_decoded_generation);
    check(codec_bad_payload_error == RegionCodecError::BadPayloadChecksum
          && codec_decoded_payload.front() == std::byte{0xA5} && codec_decoded_generation == 55U,
          "corrupt chunk payload is rejected without modifying caller output");

    auto codec_bad_header_crc = codec_metadata_bytes;
    codec_bad_header_crc[56U] ^= std::byte{0x01};
    RegionMetadata codec_preserved_metadata{};
    codec_preserved_metadata.identity.saved_revision = 123U;
    const auto codec_bad_header_crc_error = decode_region_metadata(codec_bad_header_crc,
        codec_complete_region_bytes, codec_preserved_metadata);
    check(codec_bad_header_crc_error == RegionCodecError::BadHeaderChecksum
          && codec_preserved_metadata.identity.saved_revision == 123U,
          "region header checksum failure preserves the prior metadata object");
    auto codec_bad_directory_crc_field = codec_metadata_bytes;
    codec_bad_directory_crc_field[kRegionDirectoryChecksumOffset] ^= std::byte{0x01};
    check(decode_region_metadata(codec_bad_directory_crc_field, codec_complete_region_bytes,
              codec_preserved_metadata) == RegionCodecError::BadHeaderChecksum,
          "region header checksum also protects the stored directory checksum");

    auto codec_bad_magic = codec_metadata_bytes;
    codec_bad_magic[0U] ^= std::byte{0x01};
    check(decode_region_metadata(codec_bad_magic, codec_complete_region_bytes, codec_preserved_metadata)
              == RegionCodecError::BadMagic,
          "region parser rejects an incorrect file magic");
    auto codec_bad_version = codec_metadata_bytes;
    codec_bad_version[4U] = std::byte{0x03};
    check(decode_region_metadata(codec_bad_version, codec_complete_region_bytes, codec_preserved_metadata)
              == RegionCodecError::UnsupportedVersion,
          "region parser rejects unknown format versions");
    auto codec_directory_corrupt = codec_metadata_bytes;
    codec_directory_corrupt[kRegionHeaderBytes + static_cast<std::size_t>(*saved_slot)
        * kRegionDirectoryEntryBytes] ^= std::byte{0x01};
    check(decode_region_metadata(codec_directory_corrupt, codec_complete_region_bytes, codec_preserved_metadata)
              == RegionCodecError::BadDirectoryChecksum
          && codec_preserved_metadata.identity.saved_revision == 123U,
          "region parser detects directory corruption and preserves caller metadata");

    // Convert a v2 in-memory fixture to the original v1 header layout. The
    // v1 reserved word is zero and its header checksum covers the full header.
    auto codec_legacy_v1 = codec_metadata_bytes;
    codec_legacy_v1[4U] = std::byte{0x01};
    codec_legacy_v1[5U] = std::byte{0x00};
    for (std::size_t byte = 56U; byte < 64U; ++byte) codec_legacy_v1[byte] = std::byte{0};
    const std::uint32_t legacy_header_crc = crc32c(
        std::span<const std::byte>{codec_legacy_v1}.first(kRegionHeaderBytes));
    for (unsigned int byte = 0U; byte < 4U; ++byte) {
        codec_legacy_v1[56U + byte] = static_cast<std::byte>((legacy_header_crc >> (byte * 8U)) & 0xFFU);
    }
    RegionMetadata codec_legacy_decoded{};
    check(decode_region_metadata(codec_legacy_v1, codec_complete_region_bytes, codec_legacy_decoded)
              == RegionCodecError::None
          && codec_legacy_decoded.identity.saved_revision == codec_region_metadata.identity.saved_revision,
          "region parser remains backward-compatible with v1 metadata");
    auto codec_nonzero_reserved = codec_legacy_v1;
    codec_nonzero_reserved[60U] = std::byte{0x01};
    check(decode_region_metadata(codec_nonzero_reserved, codec_complete_region_bytes, codec_preserved_metadata)
              == RegionCodecError::ReservedBitsNonZero,
          "legacy v1 parser rejects non-zero reserved header bytes");

    RegionMetadata codec_out_of_bounds_source = codec_region_metadata;
    codec_out_of_bounds_source.entries[*saved_slot].offset = codec_complete_region_bytes + 100U;
    std::array<std::byte, kRegionMetadataBytes> codec_out_of_bounds_metadata{};
    const auto codec_out_of_bounds_encode = encode_region_metadata(
        codec_out_of_bounds_source, codec_out_of_bounds_metadata);
    check(codec_out_of_bounds_encode == RegionCodecError::None
          && decode_region_metadata(codec_out_of_bounds_metadata, codec_complete_region_bytes,
              codec_preserved_metadata) == RegionCodecError::RecordOutOfBounds,
          "region parser rejects directory records extending beyond the file size");

    auto codec_overlapping_metadata = codec_region_metadata;
    const auto codec_second_slot = region_local_index(2U, 2U);
    codec_overlapping_metadata.entries[*codec_second_slot] = codec_overlapping_metadata.entries[*saved_slot];
    std::array<std::byte, kRegionMetadataBytes> codec_rejected_metadata_buffer{};
    check(encode_region_metadata(codec_overlapping_metadata, codec_rejected_metadata_buffer)
              == RegionCodecError::OverlappingRecords,
          "region encoder rejects overlapping record extents");

    auto codec_unsupported_entry_metadata = codec_region_metadata;
    codec_unsupported_entry_metadata.entries[*saved_slot].schema_flags = 2U;
    check(encode_region_metadata(codec_unsupported_entry_metadata, codec_rejected_metadata_buffer)
              == RegionCodecError::UnsupportedSchemaOrCompression,
          "region encoder rejects unsupported compression and schema flags");

    std::array<std::byte, 4> codec_too_small_record{};
    std::uint32_t codec_preserved_written_bytes = 4321U;
    check(encode_chunk_record(1U, saved_payload, codec_too_small_record, codec_preserved_written_bytes)
              == RegionCodecError::OutputTooSmall && codec_preserved_written_bytes == 4321U,
          "chunk encoder rejects short output and preserves the caller byte count");
    check(decode_region_metadata(std::span<const std::byte>{codec_metadata_bytes}.first(32U),
              codec_complete_region_bytes, codec_preserved_metadata) == RegionCodecError::InputTooSmall,
          "region parser rejects truncated metadata prefixes");

    auto codec_overflow_metadata = codec_region_metadata;
    codec_overflow_metadata.entries[*saved_slot].offset = std::numeric_limits<std::uint64_t>::max() - 4U;
    check(encode_region_metadata(codec_overflow_metadata, codec_rejected_metadata_buffer)
              == RegionCodecError::OffsetOverflow,
          "region encoder rejects offset arithmetic overflow");

    {
        using namespace mineshaft::persistence;
        WorldManifest world_manifest{};
        for (std::size_t index = 0U; index < world_manifest.world_uuid.size(); ++index) {
            world_manifest.world_uuid[index] = static_cast<std::byte>(index + 1U);
        }
        world_manifest.world_seed = 0xFEDCBA9876543210ULL;
        world_manifest.snapshot_revision = 9U;
        world_manifest.generator_version = 3U;
        world_manifest.schema_major = 2U;
        world_manifest.schema_minor = 1U;
        world_manifest.payloads = {{
            {WorldPayloadKind::Player, 1U, 2U, 128U, 128U, 0x11112222U},
            {WorldPayloadKind::Entities, 1U, 0U, 4096U, 4096U, 0x33334444U},
            {WorldPayloadKind::BlockEntities, 1U, 0U, 0U, 0U, 0U}}};
        const std::array<WorldRegionDescriptor, 3> world_regions{{
            {0U, -1, std::numeric_limits<std::int64_t>::min(), 7U, 25'000U, 0xAABBCCDDU},
            {0U, 4, std::numeric_limits<std::int64_t>::min(), 8U, 30'000U, 0x11223344U},
            {2U, std::numeric_limits<std::int64_t>::max(), 0, 9U, 40'000U, 0x55667788U}}};
        const std::size_t manifest_bytes = world_manifest_encoded_size(
            static_cast<std::uint32_t>(world_regions.size()));
        std::array<std::byte, 300U> encoded_manifest{};
        encoded_manifest.fill(std::byte{0xCC});
        const auto manifest_encode_result = encode_world_manifest(
            world_manifest, world_regions, encoded_manifest);
        std::array<std::byte, 300U> encoded_manifest_again{};
        const auto repeat_encode_result = encode_world_manifest(
            world_manifest, world_regions, encoded_manifest_again);
        WorldManifest decoded_manifest{};
        std::array<WorldRegionDescriptor, 3> decoded_regions{};
        std::uint32_t decoded_region_count = 999U;
        const auto manifest_decode_result = decode_world_manifest(
            std::span<const std::byte>{encoded_manifest}.first(manifest_bytes),
            decoded_manifest, decoded_regions, decoded_region_count);
        check(manifest_bytes == kWorldManifestHeaderBytes + kWorldManifestFixedDirectoryBytes
                  + world_regions.size() * kWorldRegionDescriptorBytes
              && manifest_encode_result == WorldManifestError::None
              && repeat_encode_result == WorldManifestError::None
              && std::equal(encoded_manifest.begin(), encoded_manifest.begin()
                    + static_cast<std::ptrdiff_t>(manifest_bytes), encoded_manifest_again.begin())
              && encoded_manifest[manifest_bytes] == std::byte{0xCC}
              && manifest_decode_result == WorldManifestError::None
              && decoded_region_count == world_regions.size()
              && decoded_manifest.world_uuid == world_manifest.world_uuid
              && decoded_manifest.world_seed == world_manifest.world_seed
              && decoded_manifest.snapshot_revision == world_manifest.snapshot_revision
              && decoded_manifest.generator_version == world_manifest.generator_version
              && decoded_manifest.schema_major == world_manifest.schema_major
              && decoded_manifest.schema_minor == world_manifest.schema_minor
              && decoded_manifest.payloads[1].payload_crc32c == 0x33334444U
              && decoded_manifest.payloads[2].stored_bytes == 0U
              && decoded_regions[0].region_x == -1
              && decoded_regions[0].region_z == std::numeric_limits<std::int64_t>::min()
              && decoded_regions[2].region_x == std::numeric_limits<std::int64_t>::max(),
              "world manifest v1 round-trips world identity, payload descriptors and sorted signed region references deterministically");

        WorldManifest preserved_manifest{};
        preserved_manifest.snapshot_revision = 777U;
        std::array<WorldRegionDescriptor, 2> preserved_regions{};
        preserved_regions[0].region_x = 555;
        std::uint32_t preserved_count = 444U;
        check(decode_world_manifest(std::span<const std::byte>{encoded_manifest}.first(manifest_bytes),
                  preserved_manifest, preserved_regions, preserved_count)
                  == WorldManifestError::RegionOutputTooSmall
              && preserved_manifest.snapshot_revision == 777U
              && preserved_regions[0].region_x == 555
              && preserved_count == 444U,
              "world manifest decoder rejects undersized region output without publishing partial state");

        auto corrupt_header = encoded_manifest;
        corrupt_header[24U] ^= std::byte{0x01};
        check(decode_world_manifest(std::span<const std::byte>{corrupt_header}.first(manifest_bytes),
                  preserved_manifest, decoded_regions, preserved_count)
                  == WorldManifestError::BadHeaderChecksum
              && preserved_manifest.snapshot_revision == 777U,
              "world manifest header checksum protects world identity and revision fields");

        auto corrupt_directory = encoded_manifest;
        corrupt_directory[kWorldManifestHeaderBytes + 8U] ^= std::byte{0x01};
        check(decode_world_manifest(std::span<const std::byte>{corrupt_directory}.first(manifest_bytes),
                  preserved_manifest, decoded_regions, preserved_count)
                  == WorldManifestError::BadDirectoryChecksum
              && preserved_manifest.snapshot_revision == 777U,
              "world manifest directory checksum detects payload descriptor corruption");

        std::array<std::byte, 64U> too_small_manifest{};
        too_small_manifest.fill(std::byte{0x5A});
        const auto too_small_result = encode_world_manifest(
            world_manifest, world_regions, too_small_manifest);
        check(too_small_result == WorldManifestError::OutputTooSmall
              && std::all_of(too_small_manifest.begin(), too_small_manifest.end(),
                  [](std::byte value) { return value == std::byte{0x5A}; }),
              "world manifest encoder rejects short output without changing caller memory");

        WorldManifest invalid_uuid = world_manifest;
        invalid_uuid.world_uuid.fill(std::byte{0});
        check(encode_world_manifest(invalid_uuid, world_regions, encoded_manifest)
                  == WorldManifestError::InvalidUuid,
              "world manifest rejects the nil world UUID");

        WorldManifest unsupported_payload = world_manifest;
        unsupported_payload.payloads[0].stored_bytes += 1U;
        check(encode_world_manifest(unsupported_payload, world_regions, encoded_manifest)
                  == WorldManifestError::UnsupportedPayloadEncoding,
              "world manifest rejects mismatched stored/raw lengths until a compression codec is versioned");

        auto duplicate_regions = world_regions;
        duplicate_regions[1] = duplicate_regions[0];
        check(encode_world_manifest(world_manifest, duplicate_regions, encoded_manifest)
                  == WorldManifestError::RegionOrderViolation,
              "world manifest rejects duplicate or non-canonical region directory entries");

        auto future_region = world_regions;
        future_region[0].saved_revision = world_manifest.snapshot_revision + 1U;
        check(encode_world_manifest(world_manifest, future_region, encoded_manifest)
                  == WorldManifestError::RevisionOutOfRange,
              "world manifest rejects region revisions newer than the snapshot commit revision");

        check(decode_world_manifest(std::span<const std::byte>{encoded_manifest}.first(manifest_bytes - 1U),
                  decoded_manifest, decoded_regions, decoded_region_count)
                  == WorldManifestError::InputSizeMismatch
              && decode_world_manifest(std::span<const std::byte>{encoded_manifest}.first(manifest_bytes + 1U),
                  decoded_manifest, decoded_regions, decoded_region_count)
                  == WorldManifestError::InputSizeMismatch,
              "world manifest decoder requires the exact canonical manifest length");

        check(world_manifest_encoded_size(kMaximumWorldRegionDescriptors + 1U) == 0U,
              "world manifest encoded-size helper bounds pathological region counts");

        auto invalid_order = world_regions;
        std::swap(invalid_order[0], invalid_order[2]);
        check(encode_world_manifest(world_manifest, invalid_order, encoded_manifest)
                  == WorldManifestError::RegionOrderViolation,
              "world manifest requires deterministic dimension/Z/X region ordering");

        WorldManifest empty_world{};
        empty_world.world_uuid[0] = std::byte{0x01};
        std::array<std::byte, kWorldManifestHeaderBytes + kWorldManifestFixedDirectoryBytes> empty_world_bytes{};
        const auto empty_encode = encode_world_manifest(empty_world,
            std::span<const WorldRegionDescriptor>{}, empty_world_bytes);
        WorldManifest empty_decoded{};
        std::uint32_t empty_count = 99U;
        const auto empty_decode = decode_world_manifest(empty_world_bytes, empty_decoded,
            std::span<WorldRegionDescriptor>{}, empty_count);
        check(empty_encode == WorldManifestError::None && empty_decode == WorldManifestError::None
              && empty_count == 0U
              && empty_decoded.payloads[0].kind == WorldPayloadKind::Player
              && empty_decoded.payloads[1].kind == WorldPayloadKind::Entities
              && empty_decoded.payloads[2].kind == WorldPayloadKind::BlockEntities,
              "new world manifests default to the fixed Player/Entities/BlockEntities descriptor order");

        auto undersized_image = world_regions;
        undersized_image[0].image_bytes = kRegionMetadataBytes - 1U;
        check(encode_world_manifest(world_manifest, undersized_image, encoded_manifest)
                  == WorldManifestError::InvalidRegionDescriptor,
              "world manifest rejects region-image references shorter than the fixed region metadata prefix");
    }

    {
        using namespace mineshaft::persistence;
        const auto unique_name = std::string{"mineshaft-region-store-"}
            + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        const std::filesystem::path test_root = std::filesystem::temp_directory_path() / unique_name;
        const std::filesystem::path region_path = test_root / "r.-2.4.mrgn";
        std::error_code filesystem_error;
        (void)std::filesystem::remove_all(test_root, filesystem_error);

        const std::array<std::byte, 5> first_payload{
            std::byte{0x01}, std::byte{0x03}, std::byte{0x05}, std::byte{0x07}, std::byte{0x09}};
        const std::array<std::byte, 4> second_payload{
            std::byte{0x02}, std::byte{0x04}, std::byte{0x06}, std::byte{0x08}};
        const std::array<std::byte, 3> third_payload{
            std::byte{0x0A}, std::byte{0x0B}, std::byte{0x0C}};
        const RegionIdentity first_identity{-2, 4, 0U, 1U};
        const RegionChunkInput first_chunk{17U, 3U, first_payload};
        const RegionFileResult first_write = RegionFileStore::write_atomic(
            region_path, first_identity, std::span<const RegionChunkInput>{&first_chunk, 1U});
        LoadedRegion loaded_region{};
        const RegionFileResult first_read = RegionFileStore::read_with_recovery(region_path, loaded_region);
        check(first_write && first_read && loaded_region.metadata.identity.saved_revision == 1U
              && loaded_region.chunks.size() == 1U && loaded_region.chunks[0].slot == 17U
              && loaded_region.chunks[0].generation == 3U
              && loaded_region.chunks[0].payload == std::vector<std::byte>(first_payload.begin(), first_payload.end()),
              "durable region store writes and reads a validated region image with chunk records");

        const RegionChunkInput second_chunk{19U, 4U, second_payload};
        const RegionIdentity second_identity{-2, 4, 0U, 2U};
        const RegionFileResult second_write = RegionFileStore::write_atomic(
            region_path, second_identity, std::span<const RegionChunkInput>{&second_chunk, 1U});
        const RegionFileResult idempotent_retry = RegionFileStore::write_atomic(
            region_path, second_identity, std::span<const RegionChunkInput>{&second_chunk, 1U});
        LoadedRegion after_idempotent_retry{};
        const RegionFileResult idempotent_read = RegionFileStore::read_with_recovery(region_path, after_idempotent_retry);
        check(second_write && idempotent_retry && idempotent_read
              && after_idempotent_retry.metadata.identity.saved_revision == 2U
              && after_idempotent_retry.chunks.size() == 1U
              && after_idempotent_retry.chunks[0].payload == std::vector<std::byte>(second_payload.begin(), second_payload.end()),
              "region store accepts an exact same-revision retry without changing committed data");

        const RegionFileResult stale_retry = RegionFileStore::write_atomic(
            region_path, first_identity, std::span<const RegionChunkInput>{&first_chunk, 1U});
        LoadedRegion after_stale_retry{};
        const RegionFileResult stale_read = RegionFileStore::read_with_recovery(region_path, after_stale_retry);
        check(stale_retry.error == RegionFileError::StaleRevision && stale_read
              && after_stale_retry.metadata.identity.saved_revision == 2U,
              "region store rejects a stale worker revision instead of rolling back the primary");

        const RegionChunkInput conflicting_same_revision{19U, 4U, third_payload};
        const RegionFileResult conflicting_retry = RegionFileStore::write_atomic(
            region_path, second_identity,
            std::span<const RegionChunkInput>{&conflicting_same_revision, 1U});
        LoadedRegion after_conflict{};
        const RegionFileResult conflict_read = RegionFileStore::read_with_recovery(region_path, after_conflict);
        check(conflicting_retry.error == RegionFileError::RevisionConflict && conflict_read
              && after_conflict.metadata.identity.saved_revision == 2U
              && after_conflict.chunks[0].payload == std::vector<std::byte>(second_payload.begin(), second_payload.end()),
              "region store rejects different data claiming an already committed revision");

        struct FaultTarget final { RegionFileFaultPoint point; };
        const auto fault_hook = [](RegionFileFaultPoint point, void* context) noexcept -> bool {
            return point == static_cast<FaultTarget*>(context)->point;
        };
        FaultTarget fault_target{RegionFileFaultPoint::AfterTemporaryFileSynced};
        RegionFileOptions fault_options{};
        fault_options.fault_hook = fault_hook;
        fault_options.fault_context = &fault_target;
        const RegionChunkInput third_chunk{21U, 5U, third_payload};
        const RegionFileResult failed_write = RegionFileStore::write_atomic(
            region_path, RegionIdentity{-2, 4, 0U, 3U},
            std::span<const RegionChunkInput>{&third_chunk, 1U}, fault_options);
        LoadedRegion after_failed_write{};
        const RegionFileResult after_failed_read = RegionFileStore::read_with_recovery(region_path, after_failed_write);
        check(second_write && failed_write.error == RegionFileError::InjectedFailure
              && after_failed_read && !after_failed_write.recovered_from_backup
              && after_failed_write.metadata.identity.saved_revision == 2U,
              "interrupted pre-commit save leaves the previous primary region fully readable");

        {
            std::fstream corrupt(region_path, std::ios::binary | std::ios::in | std::ios::out);
            char bad = static_cast<char>(0x00);
            corrupt.seekp(0, std::ios::beg);
            corrupt.write(&bad, 1);
            corrupt.flush();
        }
        LoadedRegion recovered_region{};
        const RegionFileResult recovered_read = RegionFileStore::read_with_recovery(region_path, recovered_region);
        check(recovered_read && recovered_region.recovered_from_backup
              && recovered_region.metadata.identity.saved_revision == 1U
              && recovered_region.chunks.size() == 1U
              && recovered_region.chunks[0].payload == std::vector<std::byte>(first_payload.begin(), first_payload.end()),
              "corrupt primary region recovers from the last validated atomic backup");

        RegionFileOptions repair_options{};
        repair_options.repair_primary_from_backup = true;
        LoadedRegion repaired_region{};
        const RegionFileResult repaired_read = RegionFileStore::read_with_recovery(
            region_path, repaired_region, repair_options);
        LoadedRegion reread_repaired{};
        const RegionFileResult reread_result = RegionFileStore::read_with_recovery(region_path, reread_repaired);
        check(repaired_read && repaired_region.recovered_from_backup && repaired_region.primary_repaired
              && reread_result && !reread_repaired.recovered_from_backup
              && reread_repaired.metadata.identity.saved_revision == 1U,
              "backup recovery can atomically repair the primary region file");

        {
            std::fstream corrupt_again(region_path, std::ios::binary | std::ios::in | std::ios::out);
            const char bad = static_cast<char>(0x00);
            corrupt_again.seekp(0, std::ios::beg);
            corrupt_again.write(&bad, 1);
            corrupt_again.flush();
        }
        const RegionFileResult idempotent_backup_restore = RegionFileStore::write_atomic(
            region_path, first_identity, std::span<const RegionChunkInput>{&first_chunk, 1U});
        LoadedRegion after_idempotent_restore{};
        const RegionFileResult idempotent_restore_read = RegionFileStore::read_with_recovery(
            region_path, after_idempotent_restore);
        check(idempotent_backup_restore && idempotent_restore_read
              && !after_idempotent_restore.recovered_from_backup
              && after_idempotent_restore.metadata.identity.saved_revision == 1U,
              "same-revision retry restores a corrupt primary from its newest valid backup");

        fault_target.point = RegionFileFaultPoint::AfterBackupSynced;
        const RegionFileResult after_backup_fault = RegionFileStore::write_atomic(
            region_path, RegionIdentity{-2, 4, 0U, 4U},
            std::span<const RegionChunkInput>{&second_chunk, 1U}, fault_options);
        LoadedRegion still_primary{};
        const RegionFileResult still_primary_read = RegionFileStore::read_with_recovery(region_path, still_primary);
        check(after_backup_fault.error == RegionFileError::InjectedFailure && still_primary_read
              && still_primary.metadata.identity.saved_revision == 1U
              && !still_primary.recovered_from_backup,
              "failure after backup sync cannot publish a partially committed primary");

        fault_target.point = RegionFileFaultPoint::BeforePrimaryReplace;
        const RegionFileResult before_replace_fault = RegionFileStore::write_atomic(
            region_path, RegionIdentity{-2, 4, 0U, 5U},
            std::span<const RegionChunkInput>{&third_chunk, 1U}, fault_options);
        LoadedRegion unchanged_primary{};
        const RegionFileResult unchanged_primary_read = RegionFileStore::read_with_recovery(region_path, unchanged_primary);
        check(before_replace_fault.error == RegionFileError::InjectedFailure && unchanged_primary_read
              && unchanged_primary.metadata.identity.saved_revision == 1U,
              "failure immediately before atomic replace leaves the previous region intact");

#ifndef _WIN32
        const std::string lock_name = region_path.string() + ".lock";
        const int external_lock = ::open(lock_name.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        bool busy_was_reported = false;
        if (external_lock >= 0 && ::flock(external_lock, LOCK_EX | LOCK_NB) == 0) {
            busy_was_reported = RegionFileStore::write_atomic(region_path, first_identity,
                std::span<const RegionChunkInput>{&first_chunk, 1U}).error == RegionFileError::Busy;
            (void)::flock(external_lock, LOCK_UN);
        }
        if (external_lock >= 0) (void)::close(external_lock);
        check(busy_was_reported, "region store rejects a concurrent writer instead of interleaving saves");
#endif

        const std::array<RegionChunkInput, 2> duplicate_chunks{first_chunk, first_chunk};
        const auto duplicate_result = RegionFileStore::write_atomic(
            region_path, first_identity, duplicate_chunks);
        RegionFileOptions tiny_options{};
        tiny_options.maximum_file_bytes = kRegionMetadataBytes;
        const auto too_large_result = RegionFileStore::write_atomic(
            region_path, first_identity, std::span<const RegionChunkInput>{&first_chunk, 1U}, tiny_options);
        LoadedRegion mismatch_output{};
        mismatch_output.metadata.identity.saved_revision = 77U;
        const auto mismatch_result = RegionFileStore::read_with_recovery(
            region_path, mismatch_output, {}, RegionIdentity{999, 4, 0U, 0U});
        check(duplicate_result.error == RegionFileError::DuplicateSlot
              && too_large_result.error == RegionFileError::FileTooLarge
              && mismatch_result.error == RegionFileError::NoValidCopy
              && mismatch_output.metadata.identity.saved_revision == 77U,
              "region store rejects duplicate slots, configured size overruns and wrong region identities");
        (void)std::filesystem::remove_all(test_root, filesystem_error);
    }

    {
        using namespace mineshaft::generation;
        using namespace std::chrono_literals;
        bool rejected_zero_workers = false;
        bool rejected_zero_capacity = false;
        try { GenerationJobScheduler invalid{0U, 1U}; }
        catch (const std::invalid_argument&) { rejected_zero_workers = true; }
        try { GenerationJobScheduler invalid{1U, 0U}; }
        catch (const std::invalid_argument&) { rejected_zero_capacity = true; }
        check(rejected_zero_workers && rejected_zero_capacity,
              "generation scheduler rejects zero worker count and zero queue capacity");

        GenerationJobScheduler scheduler{1U, 8U};
        auto invalid_job = GenerationJobSpec{{0, 0}, {1U, GenerationStage::Empty},
            GenerationStage::Noise, 0, [](const auto&) {}};
        check(scheduler.submit(std::move(invalid_job)).error == GenerationSubmitError::InvalidJob,
              "generation scheduler rejects skipped stage transitions");

        std::promise<void> blocker_started;
        std::promise<void> release_blocker;
        const auto release_future = release_blocker.get_future().share();
        auto blocker = GenerationJobSpec{{99, 99}, {1U, GenerationStage::Empty},
            GenerationStage::StructureStarts, 0,
            [&](const auto&) { blocker_started.set_value(); release_future.wait(); }};
        const auto blocker_result = scheduler.submit(std::move(blocker));
        const bool blocker_running = blocker_result
            && blocker_started.get_future().wait_for(2s) == std::future_status::ready;
        std::mutex order_mutex;
        std::vector<int> dispatch_order;
        const auto enqueue_order_item = [&](int value, std::int32_t priority) {
            return scheduler.submit(GenerationJobSpec{{value, 0},
                {1U, GenerationStage::Empty}, GenerationStage::StructureStarts,
                priority, [&, value](const auto&) {
                    std::lock_guard lock{order_mutex};
                    dispatch_order.push_back(value);
                }});
        };
        const auto later = enqueue_order_item(2, 20);
        const auto urgent = enqueue_order_item(1, -10);
        const auto tied = enqueue_order_item(3, 20);
        release_blocker.set_value();
        const bool jobs_completed = later && urgent && tied
            && scheduler.wait_for(later.id, 2s)
            && scheduler.wait_for(urgent.id, 2s)
            && scheduler.wait_for(tied.id, 2s);
        check(blocker_running && jobs_completed && dispatch_order == std::vector<int>{1, 2, 3},
              "generation scheduler orders lower priorities first and preserves FIFO ties");

        GenerationJobScheduler bounded{1U, 2U};
        std::promise<void> bounded_started;
        std::promise<void> bounded_release;
        const auto bounded_release_future = bounded_release.get_future().share();
        const auto running = bounded.submit(GenerationJobSpec{{0, 0},
            {1U, GenerationStage::Empty}, GenerationStage::StructureStarts, 0,
            [&](const auto&) { bounded_started.set_value(); bounded_release_future.wait(); }});
        const bool bounded_is_running = running
            && bounded_started.get_future().wait_for(2s) == std::future_status::ready;
        const auto queued_a = bounded.submit(GenerationJobSpec{{1, 0},
            {1U, GenerationStage::Empty}, GenerationStage::StructureStarts, 1,
            [](const auto&) {}});
        const auto queued_b = bounded.submit(GenerationJobSpec{{2, 0},
            {1U, GenerationStage::Empty}, GenerationStage::StructureStarts, 2,
            [](const auto&) {}});
        const auto overflow = bounded.submit(GenerationJobSpec{{3, 0},
            {1U, GenerationStage::Empty}, GenerationStage::StructureStarts, 3,
            [](const auto&) {}});
        const bool cancelled_slot = queued_a && bounded.cancel(queued_a.id);
        const auto replacement = bounded.submit(GenerationJobSpec{{4, 0},
            {1U, GenerationStage::Empty}, GenerationStage::StructureStarts, 4,
            [](const auto&) {}});
        const bool queue_accounting = bounded.queued_count() == 2U;
        bounded_release.set_value();
        bounded.wait_idle();
        check(bounded_is_running && queued_a && queued_b
              && overflow.error == GenerationSubmitError::QueueFull
              && cancelled_slot && replacement && queue_accounting
              && bounded.snapshot(queued_a.id)->status == GenerationJobStatus::Cancelled,
              "generation scheduler enforces bounded pending storage and reclaims cancelled slots");

        GenerationJobScheduler cancellation{1U, 8U};
        std::promise<void> cancel_blocker_started;
        std::promise<void> cancel_blocker_release;
        const auto cancel_release_future = cancel_blocker_release.get_future().share();
        const auto cancel_blocker = cancellation.submit(GenerationJobSpec{{99, 99},
            {1U, GenerationStage::Empty}, GenerationStage::StructureStarts, 0,
            [&](const auto&) { cancel_blocker_started.set_value(); cancel_release_future.wait(); }});
        const bool cancel_worker_ready = cancel_blocker
            && cancel_blocker_started.get_future().wait_for(2s) == std::future_status::ready;
        std::atomic<int> stale_runs{};
        std::atomic<int> fresh_runs{};
        const auto stale_a = cancellation.submit(GenerationJobSpec{{5, 6},
            {7U, GenerationStage::Empty}, GenerationStage::StructureStarts, 1,
            [&](const auto&) { ++stale_runs; }});
        const auto stale_b = cancellation.submit(GenerationJobSpec{{5, 6},
            {7U, GenerationStage::Empty}, GenerationStage::StructureStarts, 2,
            [&](const auto&) { ++stale_runs; }});
        const auto fresh = cancellation.submit(GenerationJobSpec{{5, 6},
            {8U, GenerationStage::Empty}, GenerationStage::StructureStarts, 3,
            [&](const auto&) { ++fresh_runs; }});
        auto other_dimension_spec = GenerationJobSpec{{5, 6},
            {7U, GenerationStage::Empty}, GenerationStage::StructureStarts, 4,
            [&](const auto&) { ++fresh_runs; }};
        other_dimension_spec.dimension = DimensionId{1U};
        const auto other_dimension = cancellation.submit(std::move(other_dimension_spec));
        const bool cancelled_by_id = cancellation.cancel(stale_a.id);
        const auto cancelled_by_revision = cancellation.cancel_chunk_revision(DimensionId{0U}, {5, 6}, 7U);
        cancel_blocker_release.set_value();
        const bool fresh_completed = fresh && cancellation.wait_for(fresh.id, 2s);
        const bool other_dimension_completed = other_dimension
            && cancellation.wait_for(other_dimension.id, 2s);
        check(cancel_worker_ready && stale_a && stale_b && fresh && other_dimension && cancelled_by_id
              && cancelled_by_revision == 1U && fresh_completed && other_dimension_completed
              && cancellation.snapshot(stale_a.id)->status == GenerationJobStatus::Cancelled
              && cancellation.snapshot(stale_b.id)->status == GenerationJobStatus::Cancelled
              && stale_runs.load() == 0 && fresh_runs.load() == 2,
              "generation scheduler cancels only matching dimension, chunk and stale revision");

        GenerationJobScheduler cooperative{1U, 2U};
        std::promise<void> cooperative_started;
        std::atomic<bool> observed_stop{};
        const auto cooperative_job = cooperative.submit(GenerationJobSpec{{8, 9},
            {1U, GenerationStage::Empty}, GenerationStage::StructureStarts, 0,
            [&](const GenerationJobContext& context) {
                cooperative_started.set_value();
                while (!context.stop_requested()) std::this_thread::yield();
                observed_stop.store(true);
            }});
        const bool cooperative_ready = cooperative_job
            && cooperative_started.get_future().wait_for(2s) == std::future_status::ready;
        const bool cancel_requested = cooperative_job && cooperative.cancel(cooperative_job.id);
        const bool cooperative_done = cooperative_job && cooperative.wait_for(cooperative_job.id, 2s);
        check(cooperative_ready && cancel_requested && cooperative_done && observed_stop.load()
              && cooperative.snapshot(cooperative_job.id)->status == GenerationJobStatus::Cancelled,
              "running generation tasks receive cooperative cancellation tokens");

        GenerationJobScheduler reentrant{1U, 2U};
        std::promise<void> reentrant_started;
        std::atomic<bool> callback_inspected_state{};
        GenerationJobId reentrant_id{};
        const auto reentrant_job = reentrant.submit(GenerationJobSpec{{12, -4},
            {1U, GenerationStage::Empty}, GenerationStage::StructureStarts, 0,
            [&](const GenerationJobContext& context) {
                std::stop_callback on_cancel{context.cancellation, [&] {
                    const auto current = reentrant.snapshot(context.id);
                    callback_inspected_state.store(current.has_value()
                        && current->status == GenerationJobStatus::Running);
                }};
                reentrant_started.set_value();
                while (!context.stop_requested()) std::this_thread::yield();
            }});
        reentrant_id = reentrant_job.id;
        const bool reentrant_ready = reentrant_job
            && reentrant_started.get_future().wait_for(2s) == std::future_status::ready;
        const bool reentrant_cancelled = reentrant_job && reentrant.cancel(reentrant_id)
            && reentrant.wait_for(reentrant_id, 2s);
        check(reentrant_ready && reentrant_cancelled && callback_inspected_state.load(),
              "stop callbacks may safely inspect job state without scheduler-mutex deadlock");

        GenerationJobScheduler failures_scheduler{1U, 2U};
        const auto failed_job = failures_scheduler.submit(GenerationJobSpec{{-3, 4},
            {1U, GenerationStage::Empty}, GenerationStage::StructureStarts, 0,
            [](const auto&) { throw std::runtime_error("terrain stage failed"); }});
        const auto failed_result = failed_job ? failures_scheduler.wait(failed_job.id) : std::nullopt;
        check(failed_result.has_value() && failed_result->status == GenerationJobStatus::Failed
              && failed_result->error_message == "terrain stage failed",
              "generation scheduler captures worker exceptions as inspectable failed states");

        GenerationJobScheduler shutdown_scheduler{1U, 4U};
        std::promise<void> shutdown_started;
        const auto running_shutdown_job = shutdown_scheduler.submit(GenerationJobSpec{{0, 0},
            {1U, GenerationStage::Empty}, GenerationStage::StructureStarts, 0,
            [&](const GenerationJobContext& context) {
                shutdown_started.set_value();
                while (!context.stop_requested()) std::this_thread::yield();
            }});
        const bool shutdown_ready = running_shutdown_job
            && shutdown_started.get_future().wait_for(2s) == std::future_status::ready;
        const auto queued_shutdown_job = shutdown_scheduler.submit(GenerationJobSpec{{1, 1},
            {1U, GenerationStage::Empty}, GenerationStage::StructureStarts, 1,
            [](const auto&) {}});
        shutdown_scheduler.shutdown();
        check(shutdown_ready && queued_shutdown_job
              && shutdown_scheduler.snapshot(running_shutdown_job.id)->status == GenerationJobStatus::Cancelled
              && shutdown_scheduler.snapshot(queued_shutdown_job.id)->status == GenerationJobStatus::Cancelled
              && shutdown_scheduler.submit(GenerationJobSpec{{2, 2},
                    {1U, GenerationStage::Empty}, GenerationStage::StructureStarts, 0,
                    [](const auto&) {}}).error == GenerationSubmitError::ShuttingDown,
              "generation scheduler shutdown cancels work and rejects subsequent submissions");

        const auto record_job = scheduler.submit(GenerationJobSpec{{-3, 4},
            {1U, GenerationStage::Empty}, GenerationStage::StructureStarts, 0,
            [](const auto&) {}});
        const auto record_result = record_job ? scheduler.wait(record_job.id) : std::nullopt;
        const bool record_forgotten = record_job && scheduler.forget(record_job.id)
            && !scheduler.snapshot(record_job.id).has_value();
        check(record_result.has_value() && record_result->status == GenerationJobStatus::Completed
              && record_forgotten,
              "generation scheduler retains completed job state until explicit forgetting");
    }


    std::cout << "\nNative checks: " << (checks - failures) << "/" << checks << " passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
