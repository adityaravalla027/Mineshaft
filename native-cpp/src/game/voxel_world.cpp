#include "mineshaft/game/voxel_world.hpp"

#include "mineshaft/world/coordinates.hpp"
#include "mineshaft/world/neighborhood_snapshot.hpp"

#include <algorithm>
#include <array>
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
    materials_[0] = BlockMaterial{{0U, 0U, 0U}, RenderPass::Opaque, 0U};
    for (std::uint16_t id = 1U; id < materials_.size(); ++id) {
        const auto flags = static_cast<std::uint8_t>(MaterialRenderable | MaterialOccludes);
        materials_[id] = BlockMaterial{{id, id, id}, RenderPass::Opaque, flags};
    }
    // Water is visible but does not occlude solid blocks. It is still drawn in
    // the opaque pass until the GLES alpha-blended water pass is implemented.
    materials_[static_cast<std::size_t>(generation::TerrainBlockId::Water)].flags = MaterialRenderable;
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
    if (!generated_ || state >= materials_.size() || !world::valid_world_y(y)) return false;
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
        if (edit.state >= materials_.size() || !world::valid_world_y(edit.y)) return false;
        world::BlockAddress address{};
        if (!world::locate_block({edit.x, edit.y, edit.z}, address) ||
            find_column(address.chunk.x, address.chunk.z) == nullptr) return false;
    }
    for (const auto& edit : edits) {
        if (!set_block(edit.x, edit.y, edit.z, edit.state)) return false;
    }
    return true;
}

BlockStateId VoxelWorld::lookup_callback(const void* context, std::int64_t x,
                                         std::int64_t y, std::int64_t z) noexcept {
    return static_cast<const VoxelWorld*>(context)->get_block(x, y, z);
}

bool VoxelWorld::targetable_callback(BlockStateId state) noexcept { return state != 0U; }

bool VoxelWorld::raycast(const RaycastQuery& query, BlockHit& hit) const noexcept {
    RaycastQuery bound = query;
    bound.context = this;
    bound.get_block = lookup_callback;
    bound.is_targetable = targetable_callback;
    return raycast_voxels(bound, hit);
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
