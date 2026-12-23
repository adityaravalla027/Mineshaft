#include "mineshaft/game/voxel_world.hpp"
#include "mineshaft/game/crafting.hpp"

#include "mineshaft/generation/seed.hpp"
#include "mineshaft/world/coordinates.hpp"
#include "mineshaft/world/neighborhood_snapshot.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace mineshaft::game {
namespace {

struct Color final { float r; float g; float b; };

[[nodiscard]] Color block_color(std::uint16_t layer) noexcept {
    switch (layer) {
    case 1U: return {0.43F, 0.44F, 0.45F}; // stone
    case 2U: return {0.43F, 0.27F, 0.16F}; // dirt
    case 3U: return {0.30F, 0.62F, 0.24F}; // grass
    case 4U: return {0.78F, 0.68F, 0.43F}; // sand
    case 5U: return {0.88F, 0.92F, 0.96F}; // snow
    case 6U: return {0.66F, 0.57F, 0.39F}; // sandstone
    case 7U: return {0.16F, 0.42F, 0.74F}; // water
    case 11U: return {0.48F, 0.31F, 0.17F}; // oak log end grain
    case 12U: return {0.36F, 0.22F, 0.11F}; // oak log bark
    case 13U: return {0.17F, 0.43F, 0.13F}; // oak leaves
    case 14U: return {0.63F, 0.39F, 0.18F}; // crafting table top
    case 15U: return {0.47F, 0.27F, 0.12F}; // crafting table sides
    case 16U: return {0.32F, 0.19F, 0.09F}; // crafting table bottom
    default: return {0.8F, 0.2F, 0.8F};
    }
}

[[nodiscard]] float face_shade(Face face) noexcept {
    switch (face) {
    case Face::PositiveY: return 1.0F;
    case Face::NegativeY: return 0.48F;
    case Face::PositiveX: return 0.78F;
    case Face::NegativeX: return 0.72F;
    case Face::PositiveZ: return 0.86F;
    case Face::NegativeZ: return 0.68F;
    }
    return 0.75F;
}

[[nodiscard]] TerrainVertex unpack_vertex(const PackedVertex& packed,
                                          std::int64_t origin_x,
                                          std::int32_t origin_y,
                                          std::int64_t origin_z) noexcept {
    const Color base = block_color(packed.texture_layer());
    const float ao = 1.0F - static_cast<float>(packed.ao()) * 0.12F;
    const float shade = face_shade(packed.face()) * ao;
    return {
        static_cast<float>(origin_x + packed.x()),
        static_cast<float>(origin_y + packed.y()),
        static_cast<float>(origin_z + packed.z()),
        base.r * shade, base.g * shade, base.b * shade,
    };
}

} // namespace

VoxelWorld::VoxelWorld(std::uint64_t seed, world::ChunkPos center) noexcept
    : seed_(seed), center_(center), terrain_(seed) {
    edits_.reserve(64U);
    initialize_materials();
}

void VoxelWorld::initialize_materials() noexcept {
    for (const auto& definition : block_definitions()) {
        const auto index = static_cast<std::size_t>(definition.state_id());
        if (index < materials_.size()) materials_[index] = block_material(definition);
    }
}

bool VoxelWorld::generate() {
    if (generated_) return true;
    // The generated halo adds two chunks in each direction. Validate the
    // chunk origin range before any signed addition or block-origin multiply.
    constexpr std::int64_t min_chunk = std::numeric_limits<std::int64_t>::min() / 16;
    constexpr std::int64_t max_chunk = std::numeric_limits<std::int64_t>::max() / 16;
    if (center_.x < min_chunk + kGeneratedRadius ||
        center_.x > max_chunk - kGeneratedRadius ||
        center_.z < min_chunk + kGeneratedRadius ||
        center_.z > max_chunk - kGeneratedRadius) return false;
    for (std::int32_t dz = -kGeneratedRadius; dz <= kGeneratedRadius; ++dz) {
        for (std::int32_t dx = -kGeneratedRadius; dx <= kGeneratedRadius; ++dx) {
            const world::ChunkPos position{center_.x + dx, center_.z + dz};
            const auto index = static_cast<std::size_t>(dz + kGeneratedRadius) * 5U
                + static_cast<std::size_t>(dx + kGeneratedRadius);
            auto column = std::make_unique<world::ChunkColumn>(position, pool_);

            auto ticket = column->generation_ticket();
            constexpr std::array<world::GenerationStage, 3> bootstrap_stages{
                world::GenerationStage::StructureStarts,
                world::GenerationStage::StructureRefs,
                world::GenerationStage::Biomes,
            };
            bool stages_ok = true;
            for (const auto stage : bootstrap_stages) {
                if (!column->try_advance(ticket, stage)) { stages_ok = false; break; }
                ticket.completed_stage = stage;
            }
            if (!stages_ok || !terrain_.generate_noise(*column) ||
                !terrain_.apply_surface_rules(*column)) {
                return false;
            }
            columns_[index] = std::move(column);
        }
    }
    if (!generate_oak_tree_features()) return false;
    generated_ = true;
    return true;
}

world::ChunkColumn* VoxelWorld::find_column(std::int64_t chunk_x,
                                            std::int64_t chunk_z) noexcept {
    for (auto& column : columns_) {
        if (column && column->position() == world::ChunkPos{chunk_x, chunk_z}) return column.get();
    }
    return nullptr;
}

const world::ChunkColumn* VoxelWorld::find_column(std::int64_t chunk_x,
                                                  std::int64_t chunk_z) const noexcept {
    for (const auto& column : columns_) {
        if (column && column->position() == world::ChunkPos{chunk_x, chunk_z}) return column.get();
    }
    return nullptr;
}

bool VoxelWorld::locate_column(std::int64_t x, std::int64_t z,
                               world::BlockAddress& address) const noexcept {
    if (!world::locate_block({x, world::kWorldMinY, z}, address)) return false;
    return find_column(address.chunk.x, address.chunk.z) != nullptr;
}

BlockStateId VoxelWorld::get_block(std::int64_t x, std::int64_t y,
                                   std::int64_t z) const noexcept {
    world::BlockAddress address{};
    if (!world::locate_block({x, y, z}, address)) return 0U;
    const auto* column = find_column(address.chunk.x, address.chunk.z);
    if (column == nullptr) return 0U;
    const auto* section = column->section(address.section_y);
    return section == nullptr ? 0U : section->get(SubChunk::index_of(
        address.local_x, address.local_y, address.local_z));
}

bool VoxelWorld::set_block(std::int64_t x, std::int64_t y, std::int64_t z,
                           BlockStateId state) {
    if (!generated_ || block_definition(state) == nullptr || !world::valid_world_y(y)) return false;
    world::BlockAddress address{};
    if (!world::locate_block({x, y, z}, address)) return false;
    auto* column = find_column(address.chunk.x, address.chunk.z);
    if (column == nullptr) return false;
    auto* section = column->section(address.section_y);
    if (section == nullptr) return false;
    const auto index = SubChunk::index_of(address.local_x, address.local_y, address.local_z);
    const BlockStateId previous = section->get(index);
    if (previous == state) return true;

    const auto found = std::find_if(edits_.begin(), edits_.end(), [&](const WorldBlockEdit& item) {
        return item.x == x && item.y == y && item.z == z;
    });
    if (found == edits_.end() && edits_.size() >= kMaximumPersistedEdits) return false;

    const bool changed = section->set(index, state);
    if (!changed && section->get(index) != state) return false;
    if (found != edits_.end()) {
        found->state = state;
    } else {
        edits_.push_back(WorldBlockEdit{x, static_cast<std::int32_t>(y), z, state});
    }
    return true;
}

bool VoxelWorld::restore_edits(std::span<const WorldBlockEdit> edits) {
    if (!generated_ || edits.size() > kMaximumPersistedEdits) return false;
    for (const auto& edit : edits) {
        if (block_definition(edit.state) == nullptr || !world::valid_world_y(edit.y)) return false;
        world::BlockAddress address{};
        if (!world::locate_block({edit.x, edit.y, edit.z}, address) ||
            find_column(address.chunk.x, address.chunk.z) == nullptr) return false;
    }
    for (const auto& edit : edits) {
        if (!set_block(edit.x, edit.y, edit.z, edit.state)) return false;
    }
    return true;
}

bool VoxelWorld::is_crafting_table_at(std::int64_t x, std::int64_t y,
                                        std::int64_t z) const noexcept {
    return generated_ && get_block(x, y, z) == static_cast<BlockStateId>(BlockId::CraftingTable);
}

bool VoxelWorld::has_crafting_table_within_reach(Vec3d player_eye,
                                                 double reach) const noexcept {
    if (!generated_ || !std::isfinite(player_eye.x) || !std::isfinite(player_eye.y) ||
        !std::isfinite(player_eye.z) || !std::isfinite(reach) || reach <= 0.0 ||
        reach > 8.0 || player_eye.x < -1.0e7 || player_eye.x > 1.0e7 ||
        player_eye.z < -1.0e7 || player_eye.z > 1.0e7 || player_eye.y < static_cast<double>(world::kWorldMinY) ||
        player_eye.y > static_cast<double>(world::kWorldMaxY + 1)) return false;

    const auto x0 = static_cast<std::int64_t>(std::floor(player_eye.x - reach - 0.5));
    const auto x1 = static_cast<std::int64_t>(std::ceil(player_eye.x + reach - 0.5));
    const auto y0 = static_cast<std::int64_t>(std::floor(player_eye.y - reach - 0.5));
    const auto y1 = static_cast<std::int64_t>(std::ceil(player_eye.y + reach - 0.5));
    const auto z0 = static_cast<std::int64_t>(std::floor(player_eye.z - reach - 0.5));
    const auto z1 = static_cast<std::int64_t>(std::ceil(player_eye.z + reach - 0.5));
    const double reach_squared = reach * reach;
    for (std::int64_t y = std::max<std::int64_t>(y0, world::kWorldMinY);
         y <= std::min<std::int64_t>(y1, world::kWorldMaxY); ++y) {
        for (std::int64_t z = z0; z <= z1; ++z) {
            for (std::int64_t x = x0; x <= x1; ++x) {
                if (!is_crafting_table_at(x, y, z)) continue;
                const double dx = static_cast<double>(x) + 0.5 - player_eye.x;
                const double dy = static_cast<double>(y) + 0.5 - player_eye.y;
                const double dz = static_cast<double>(z) + 0.5 - player_eye.z;
                if ((dx * dx) + (dy * dy) + (dz * dz) <= reach_squared) return true;
            }
        }
    }
    return false;
}

bool VoxelWorld::open_crafting_table(const BlockHit& target, Vec3d player_eye,
                                      CraftingGrid& grid, double reach) const noexcept {
    if (!is_crafting_table_at(target.x, target.y, target.z) ||
        !std::isfinite(player_eye.x) || !std::isfinite(player_eye.y) ||
        !std::isfinite(player_eye.z) || !std::isfinite(reach) || reach <= 0.0 ||
        reach > 8.0) return false;
    const Vec3d center{static_cast<double>(target.x) + 0.5,
                       static_cast<double>(target.y) + 0.5,
                       static_cast<double>(target.z) + 0.5};
    const double dx = center.x - player_eye.x;
    const double dy = center.y - player_eye.y;
    const double dz = center.z - player_eye.z;
    const double distance_squared = (dx * dx) + (dy * dy) + (dz * dz);
    if (!std::isfinite(distance_squared) || distance_squared <= 1.0e-12 ||
        distance_squared > reach * reach) return false;

    const double distance = std::sqrt(distance_squared);
    const RaycastQuery query{
        .origin = player_eye,
        .direction = {dx / distance, dy / distance, dz / distance},
        .max_distance = std::min(reach, distance + 0.75),
        .context = nullptr,
        .get_block = nullptr,
        .is_targetable = nullptr,
    };
    BlockHit visible{};
    if (!raycast(query, visible) || visible.x != target.x ||
        visible.y != target.y || visible.z != target.z) return false;
    grid = CraftingGrid{CraftingGridSize::CraftingTable};
    return true;
}

bool VoxelWorld::break_block(Inventory& inventory, std::int64_t x, std::int32_t y,
                             std::int64_t z, BlockStateId expected_state,
                             bool harvestable, BlockDrop* collected) {
    if (collected != nullptr) *collected = BlockDrop{};
    if (!generated_ || !world::valid_world_y(y) || expected_state == 0U ||
        get_block(x, y, z) != expected_state) return false;
    const auto* definition = block_definition(expected_state);
    if (definition == nullptr || !definition->mineable()) return false;

    BlockDrop drop{};
    const bool has_drop = block_drop_for_state(expected_state, harvestable, drop);
    if (has_drop && !inventory.add(drop.item, drop.count)) return false;
    if (!set_block(x, y, z, static_cast<BlockStateId>(BlockId::Air))) {
        if (has_drop) (void)inventory.remove(drop.item, drop.count);
        return false;
    }
    if (collected != nullptr && has_drop) *collected = drop;
    return true;
}

bool VoxelWorld::place_selected_block(Inventory& inventory, std::int64_t x,
                                      std::int32_t y, std::int64_t z) {
    if (!generated_ || !world::valid_world_y(y)) return false;
    const auto current = get_block(x, y, z);
    const auto* current_definition = block_definition(current);
    if (current_definition == nullptr ||
        (current != static_cast<BlockStateId>(BlockId::Air) &&
         !current_definition->has_flag(BlockFlagReplaceable))) return false;

    BlockStateId placement_state{};
    const ItemId item = inventory.selected_stack().item;
    if (!block_state_from_item(item, placement_state) ||
        inventory.selected_stack().count == 0U) return false;
    if (!inventory.consume_selected(1U)) return false;
    if (!set_block(x, y, z, placement_state)) {
        (void)inventory.add(item, 1U);
        return false;
    }
    return true;
}

bool VoxelWorld::write_generated_block(std::int64_t x, std::int32_t y,
                                      std::int64_t z, BlockStateId state) noexcept {
    if (block_definition(state) == nullptr || !world::valid_world_y(y)) return false;
    world::BlockAddress address{};
    if (!world::locate_block({x, y, z}, address)) return false;
    auto* column = find_column(address.chunk.x, address.chunk.z);
    if (column == nullptr) return false;
    auto* section = column->section(address.section_y);
    if (section == nullptr) return false;
    return section->set(SubChunk::index_of(address.local_x, address.local_y,
                                           address.local_z), state);
}

bool VoxelWorld::generate_oak_tree_features() {
    struct Anchor final { std::int64_t x{}; std::int64_t z{}; };
    std::array<Anchor, 18U> anchors{};
    std::size_t anchor_count = 0U;

    // Generate only in the inner 3x3 columns. A two-block canopy can therefore
    // cross a chunk seam without escaping the 5x5 loaded generation window.
    for (std::int32_t dz = -kRenderedRadius; dz <= kRenderedRadius; ++dz) {
        for (std::int32_t dx = -kRenderedRadius; dx <= kRenderedRadius; ++dx) {
            const std::int64_t chunk_x = center_.x + dx;
            const std::int64_t chunk_z = center_.z + dz;
            const std::int64_t origin_x = chunk_x * 16;
            const std::int64_t origin_z = chunk_z * 16;
            const std::uint64_t chunk_key = generation::splitmix64(
                seed_ ^ generation::splitmix64(static_cast<std::uint64_t>(chunk_x)) ^
                std::rotl(generation::splitmix64(static_cast<std::uint64_t>(chunk_z)), 21));

            for (std::uint64_t attempt = 0U; attempt < 2U; ++attempt) {
                const std::uint64_t random = generation::splitmix64(
                    chunk_key ^ 0x4F414B5F54524545ULL ^ (attempt * 0x9E3779B97F4A7C15ULL));
                // A conservative density: at most two candidates per chunk,
                // with deterministic thinning and minimum tree spacing.
                if ((random % 100U) >= 28U) continue;
                const auto local_x = static_cast<std::int64_t>((random >> 8U) & 0x0FU);
                const auto local_z = static_cast<std::int64_t>((random >> 16U) & 0x0FU);
                const std::int64_t tree_x = origin_x + local_x;
                const std::int64_t tree_z = origin_z + local_z;
                const auto sample = terrain_.sample(tree_x, tree_z);
                if (sample.biome != generation::BiomeId::Forest &&
                    sample.biome != generation::BiomeId::Plains) continue;
                const std::int32_t ground_y = sample.surface_y;
                if (get_block(tree_x, ground_y, tree_z) != static_cast<BlockStateId>(BlockId::Grass) ||
                    ground_y > world::kWorldMaxY - 6) continue;

                bool too_close = false;
                for (std::size_t i = 0U; i < anchor_count; ++i) {
                    const auto dx_anchor = tree_x - anchors[i].x;
                    const auto dz_anchor = tree_z - anchors[i].z;
                    if ((dx_anchor * dx_anchor) + (dz_anchor * dz_anchor) < 64) {
                        too_close = true;
                        break;
                    }
                }
                if (too_close) continue;

                bool trunk_clear = true;
                for (std::int32_t dy = 1; dy <= 4; ++dy) {
                    if (get_block(tree_x, ground_y + dy, tree_z) !=
                        static_cast<BlockStateId>(BlockId::Air)) {
                        trunk_clear = false;
                        break;
                    }
                }
                if (!trunk_clear || anchor_count >= anchors.size()) continue;

                anchors[anchor_count++] = Anchor{tree_x, tree_z};
                for (std::int32_t dy = 1; dy <= 4; ++dy) {
                    if (!write_generated_block(tree_x, ground_y + dy, tree_z,
                                               static_cast<BlockStateId>(BlockId::OakLog))) return false;
                }

                for (std::int32_t layer = 3; layer <= 6; ++layer) {
                    const std::int32_t radius = layer <= 4 ? 2 : (layer == 5 ? 1 : 0);
                    for (std::int32_t oz = -radius; oz <= radius; ++oz) {
                        for (std::int32_t ox = -radius; ox <= radius; ++ox) {
                            if (radius == 2 && std::abs(ox) == 2 && std::abs(oz) == 2) continue;
                            if (ox == 0 && oz == 0 && layer <= 4) continue;
                            const auto leaf_x = tree_x + ox;
                            const auto leaf_z = tree_z + oz;
                            const auto leaf_y = ground_y + layer;
                            if (get_block(leaf_x, leaf_y, leaf_z) !=
                                static_cast<BlockStateId>(BlockId::Air)) continue;
                            if (!write_generated_block(leaf_x, leaf_y, leaf_z,
                                                       static_cast<BlockStateId>(BlockId::OakLeaves))) return false;
                        }
                    }
                }
            }
        }
    }
    return true;
}

BlockStateId VoxelWorld::lookup_callback(const void* context, std::int64_t x,
                                         std::int64_t y, std::int64_t z) noexcept {
    return static_cast<const VoxelWorld*>(context)->get_block(x, y, z);
}

bool VoxelWorld::targetable_callback(BlockStateId state) noexcept {
    const auto* definition = block_definition(state);
    return definition != nullptr && definition->has_flag(BlockFlagTargetable);
}

bool VoxelWorld::raycast(const RaycastQuery& query, BlockHit& hit) const noexcept {
    RaycastQuery bound = query;
    bound.context = this;
    bound.get_block = lookup_callback;
    bound.is_targetable = targetable_callback;
    return raycast_voxels(bound, hit);
}

bool VoxelWorld::intersects_solid_aabb(double min_x, double min_y, double min_z,
                                       double max_x, double max_y, double max_z) const noexcept {
    if (!generated_ || !std::isfinite(min_x) || !std::isfinite(min_y) ||
        !std::isfinite(min_z) || !std::isfinite(max_x) || !std::isfinite(max_y) ||
        !std::isfinite(max_z) || min_x >= max_x || min_y >= max_y || min_z >= max_z ||
        max_x - min_x > 16.0 || max_y - min_y > 16.0 || max_z - min_z > 16.0 ||
        min_x < -1.0e7 || max_x > 1.0e7 ||
        min_z < -1.0e7 || max_z > 1.0e7 ||
        min_y < static_cast<double>(world::kWorldMinY) ||
        max_y > static_cast<double>(world::kWorldMaxY + 1)) return true;

    // The current client window is bounded. Treat its outer X/Z edges as hard
    // world walls so collision never silently turns unloaded columns into air.
    const auto min_block_x = (center_.x - kGeneratedRadius) * 16;
    const auto min_block_z = (center_.z - kGeneratedRadius) * 16;
    const auto max_block_x = (center_.x + kGeneratedRadius + 1) * 16;
    const auto max_block_z = (center_.z + kGeneratedRadius + 1) * 16;
    if (min_x < static_cast<double>(min_block_x) ||
        max_x > static_cast<double>(max_block_x) ||
        min_z < static_cast<double>(min_block_z) ||
        max_z > static_cast<double>(max_block_z)) return true;

    const auto x0 = static_cast<std::int64_t>(std::floor(min_x));
    const auto y0 = static_cast<std::int64_t>(std::floor(min_y));
    const auto z0 = static_cast<std::int64_t>(std::floor(min_z));
    const auto x1 = static_cast<std::int64_t>(std::ceil(max_x)) - 1;
    const auto y1 = static_cast<std::int64_t>(std::ceil(max_y)) - 1;
    const auto z1 = static_cast<std::int64_t>(std::ceil(max_z)) - 1;
    for (std::int64_t y = y0; y <= y1; ++y) {
        for (std::int64_t z = z0; z <= z1; ++z) {
            for (std::int64_t x = x0; x <= x1; ++x) {
                const BlockStateId state = get_block(x, y, z);
                const auto* definition = block_definition(state);
                if (definition != nullptr && definition->has_flag(BlockFlagSolid)) return true;
            }
        }
    }
    return false;
}


bool VoxelWorld::sweep_solid_aabb(double min_x, double min_y, double min_z,
                                  double max_x, double max_y, double max_z,
                                  double dx, double dy, double dz,
                                  VoxelSweepResult& result) const noexcept {
    result = {};
    constexpr double kMaxSweep = 16.0;
    constexpr double kHorizontalLimit = 1.0e7;
    const auto finite = [](double value) noexcept { return std::isfinite(value); };
    if (!generated_ || !finite(min_x) || !finite(min_y) || !finite(min_z) ||
        !finite(max_x) || !finite(max_y) || !finite(max_z) ||
        !finite(dx) || !finite(dy) || !finite(dz) ||
        min_x >= max_x || min_y >= max_y || min_z >= max_z ||
        max_x - min_x > kMaxSweep || max_y - min_y > kMaxSweep ||
        max_z - min_z > kMaxSweep || std::abs(dx) > kMaxSweep ||
        std::abs(dy) > kMaxSweep || std::abs(dz) > kMaxSweep ||
        min_x < -kHorizontalLimit || max_x > kHorizontalLimit ||
        min_z < -kHorizontalLimit || max_z > kHorizontalLimit ||
        min_x + std::min(0.0, dx) < -kHorizontalLimit ||
        max_x + std::max(0.0, dx) > kHorizontalLimit ||
        min_z + std::min(0.0, dz) < -kHorizontalLimit ||
        max_z + std::max(0.0, dz) > kHorizontalLimit ||
        min_y < static_cast<double>(world::kWorldMinY) ||
        max_y > static_cast<double>(world::kWorldMaxY + 1) ||
        min_y + std::min(0.0, dy) < static_cast<double>(world::kWorldMinY) ||
        max_y + std::max(0.0, dy) > static_cast<double>(world::kWorldMaxY + 1)) {
        return false;
    }

    if (intersects_solid_aabb(min_x, min_y, min_z, max_x, max_y, max_z)) {
        result.started_overlapping = true;
        result.collided_x = result.collided_y = result.collided_z = true;
        return true;
    }

    const auto min_block_x = (center_.x - kGeneratedRadius) * 16;
    const auto min_block_z = (center_.z - kGeneratedRadius) * 16;
    const auto max_block_x = (center_.x + kGeneratedRadius + 1) * 16;
    const auto max_block_z = (center_.z + kGeneratedRadius + 1) * 16;
    const auto solid = [this, min_block_x, min_block_z, max_block_x, max_block_z](
                           std::int64_t x, std::int64_t y, std::int64_t z) noexcept {
        if (x < min_block_x || x >= max_block_x || z < min_block_z || z >= max_block_z) {
            return true;
        }
        const BlockStateId state = get_block(x, y, z);
        const auto* definition = block_definition(state);
        return definition != nullptr && definition->has_flag(BlockFlagSolid);
    };
    const auto overlaps = [](std::int64_t cell, double minimum, double maximum) noexcept {
        return static_cast<double>(cell) < maximum &&
               static_cast<double>(cell + 1) > minimum;
    };

    const auto sweep_x = [&](double a_min_x, double a_max_x,
                             double a_min_y, double a_max_y,
                             double a_min_z, double a_max_z,
                             double movement, double& allowed, bool& hit) noexcept {
        allowed = movement;
        hit = false;
        if (movement == 0.0) return;
        const std::int64_t first = movement > 0.0
            ? static_cast<std::int64_t>(std::floor(a_max_x))
            : static_cast<std::int64_t>(std::floor(a_min_x + movement)) - 1;
        const std::int64_t last = movement > 0.0
            ? static_cast<std::int64_t>(std::floor(a_max_x + movement))
            : static_cast<std::int64_t>(std::floor(a_min_x)) - 1;
        const auto y0 = static_cast<std::int64_t>(std::floor(a_min_y));
        const auto y1 = static_cast<std::int64_t>(std::ceil(a_max_y)) - 1;
        const auto z0 = static_cast<std::int64_t>(std::floor(a_min_z));
        const auto z1 = static_cast<std::int64_t>(std::ceil(a_max_z)) - 1;
        for (std::int64_t x = first; x <= last; ++x) {
            for (std::int64_t y = y0; y <= y1; ++y) {
                for (std::int64_t z = z0; z <= z1; ++z) {
                    if (!overlaps(y, a_min_y, a_max_y) ||
                        !overlaps(z, a_min_z, a_max_z) || !solid(x, y, z)) continue;
                    const double contact = movement > 0.0
                        ? static_cast<double>(x) - a_max_x
                        : static_cast<double>(x + 1) - a_min_x;
                    if (movement > 0.0 && contact >= 0.0 && contact <= allowed) {
                        allowed = contact;
                        hit = true;
                    }
                    if (movement < 0.0 && contact <= 0.0 && contact >= allowed) {
                        allowed = contact;
                        hit = true;
                    }
                }
            }
        }
    };

    const auto sweep_z = [&](double a_min_x, double a_max_x,
                             double a_min_y, double a_max_y,
                             double a_min_z, double a_max_z,
                             double movement, double& allowed, bool& hit) noexcept {
        allowed = movement;
        hit = false;
        if (movement == 0.0) return;
        const std::int64_t first = movement > 0.0
            ? static_cast<std::int64_t>(std::floor(a_max_z))
            : static_cast<std::int64_t>(std::floor(a_min_z + movement)) - 1;
        const std::int64_t last = movement > 0.0
            ? static_cast<std::int64_t>(std::floor(a_max_z + movement))
            : static_cast<std::int64_t>(std::floor(a_min_z)) - 1;
        const auto x0 = static_cast<std::int64_t>(std::floor(a_min_x));
        const auto x1 = static_cast<std::int64_t>(std::ceil(a_max_x)) - 1;
        const auto y0 = static_cast<std::int64_t>(std::floor(a_min_y));
        const auto y1 = static_cast<std::int64_t>(std::ceil(a_max_y)) - 1;
        for (std::int64_t z = first; z <= last; ++z) {
            for (std::int64_t y = y0; y <= y1; ++y) {
                for (std::int64_t x = x0; x <= x1; ++x) {
                    if (!overlaps(x, a_min_x, a_max_x) ||
                        !overlaps(y, a_min_y, a_max_y) || !solid(x, y, z)) continue;
                    const double contact = movement > 0.0
                        ? static_cast<double>(z) - a_max_z
                        : static_cast<double>(z + 1) - a_min_z;
                    if (movement > 0.0 && contact >= 0.0 && contact <= allowed) {
                        allowed = contact;
                        hit = true;
                    }
                    if (movement < 0.0 && contact <= 0.0 && contact >= allowed) {
                        allowed = contact;
                        hit = true;
                    }
                }
            }
        }
    };

    const auto sweep_y = [&](double a_min_x, double a_max_x,
                             double a_min_y, double a_max_y,
                             double a_min_z, double a_max_z,
                             double movement, double& allowed, bool& hit) noexcept {
        allowed = movement;
        hit = false;
        if (movement == 0.0) return;
        const std::int64_t first = movement > 0.0
            ? static_cast<std::int64_t>(std::floor(a_max_y))
            : static_cast<std::int64_t>(std::floor(a_min_y + movement)) - 1;
        const std::int64_t last = movement > 0.0
            ? static_cast<std::int64_t>(std::floor(a_max_y + movement))
            : static_cast<std::int64_t>(std::floor(a_min_y)) - 1;
        const auto x0 = static_cast<std::int64_t>(std::floor(a_min_x));
        const auto x1 = static_cast<std::int64_t>(std::ceil(a_max_x)) - 1;
        const auto z0 = static_cast<std::int64_t>(std::floor(a_min_z));
        const auto z1 = static_cast<std::int64_t>(std::ceil(a_max_z)) - 1;
        for (std::int64_t y = first; y <= last; ++y) {
            for (std::int64_t z = z0; z <= z1; ++z) {
                for (std::int64_t x = x0; x <= x1; ++x) {
                    if (!overlaps(x, a_min_x, a_max_x) ||
                        !overlaps(z, a_min_z, a_max_z) || !solid(x, y, z)) continue;
                    const double contact = movement > 0.0
                        ? static_cast<double>(y) - a_max_y
                        : static_cast<double>(y + 1) - a_min_y;
                    if (movement > 0.0 && contact >= 0.0 && contact <= allowed) {
                        allowed = contact;
                        hit = true;
                    }
                    if (movement < 0.0 && contact <= 0.0 && contact >= allowed) {
                        allowed = contact;
                        hit = true;
                    }
                }
            }
        }
    };

    double allowed_x{};
    bool hit_x{};
    sweep_x(min_x, max_x, min_y, max_y, min_z, max_z, dx, allowed_x, hit_x);
    min_x += allowed_x;
    max_x += allowed_x;
    double allowed_z{};
    bool hit_z{};
    sweep_z(min_x, max_x, min_y, max_y, min_z, max_z, dz, allowed_z, hit_z);
    min_z += allowed_z;
    max_z += allowed_z;
    double allowed_y{};
    bool hit_y{};
    sweep_y(min_x, max_x, min_y, max_y, min_z, max_z, dy, allowed_y, hit_y);

    result.dx = allowed_x;
    result.dy = allowed_y;
    result.dz = allowed_z;
    result.collided_x = hit_x;
    result.collided_y = hit_y;
    result.collided_z = hit_z;
    return true;
}

std::vector<TerrainVertex> VoxelWorld::build_mesh() const {
    std::vector<TerrainVertex> output;
    if (!generated_) return output;
    output.reserve(180000U);

    for (std::int32_t dz = -kRenderedRadius; dz <= kRenderedRadius; ++dz) {
        for (std::int32_t dx = -kRenderedRadius; dx <= kRenderedRadius; ++dx) {
            const auto* center_column = find_column(center_.x + dx, center_.z + dz);
            if (center_column == nullptr) continue;

            world::ChunkNeighborhoodView neighborhood{};
            for (std::int32_t nz = -1; nz <= 1; ++nz) {
                for (std::int32_t nx = -1; nx <= 1; ++nx) {
                    neighborhood.columns[static_cast<std::size_t>(nz + 1) * 3U
                        + static_cast<std::size_t>(nx + 1)] =
                        find_column(center_.x + dx + nx, center_.z + dz + nz);
                }
            }

            std::int64_t origin_x{};
            std::int64_t origin_z{};
            constexpr std::int64_t min_chunk = std::numeric_limits<std::int64_t>::min() / 16;
            constexpr std::int64_t max_chunk = std::numeric_limits<std::int64_t>::max() / 16;
            const auto chunk_position = center_column->position();
            if (chunk_position.x < min_chunk || chunk_position.x > max_chunk ||
                chunk_position.z < min_chunk || chunk_position.z > max_chunk) continue;
            origin_x = chunk_position.x * 16;
            origin_z = chunk_position.z * 16;

            for (std::uint8_t section_y = 0U; section_y < world::kSectionsPerColumn; ++section_y) {
                ChunkSnapshot18 snapshot{};
                world::ChunkSnapshotStamp stamp{};
                if (!world::build_chunk_snapshot(neighborhood, section_y, snapshot, stamp)) continue;
                const auto mesh = BinaryGreedyMesher::build(snapshot, materials_);
                const std::int32_t origin_y = world::kWorldMinY + static_cast<std::int32_t>(section_y) * 16;
                for (std::size_t pass = 0U; pass < 3U; ++pass) {
                    const auto& data = mesh.pass(static_cast<RenderPass>(pass));
                    for (const auto vertex_index : data.indices) {
                        if (vertex_index >= data.vertices.size()) continue;
                        output.push_back(unpack_vertex(data.vertices[vertex_index], origin_x,
                                                       origin_y, origin_z));
                    }
                }
            }
        }
    }
    return output;
}

} // namespace mineshaft::game
