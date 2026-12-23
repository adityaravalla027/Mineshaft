#include "mineshaft/world/neighborhood_snapshot.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace mineshaft::world {
namespace {

[[nodiscard]] bool offset_coordinate(std::int64_t base, std::int32_t offset,
                                     std::int64_t& result) noexcept {
    if (offset == -1) {
        if (base == std::numeric_limits<std::int64_t>::min()) return false;
        result = base - 1;
        return true;
    }
    if (offset == 1) {
        if (base == std::numeric_limits<std::int64_t>::max()) return false;
        result = base + 1;
        return true;
    }
    result = base;
    return offset == 0;
}

[[nodiscard]] bool validate_neighbour_coordinates(
    const ChunkNeighborhoodView& neighborhood, ChunkPos center) noexcept {
    for (std::int32_t dz = -1; dz <= 1; ++dz) {
        for (std::int32_t dx = -1; dx <= 1; ++dx) {
            const auto* column = neighborhood.at(dx, dz);
            if (column == nullptr) continue;
            ChunkPos expected{};
            if (!offset_coordinate(center.x, dx, expected.x)
                || !offset_coordinate(center.z, dz, expected.z)
                || column->position() != expected) {
                return false;
            }
        }
    }
    return true;
}

void capture_revisions(const ChunkNeighborhoodView& neighborhood,
                       std::array<std::uint32_t, kNeighborhoodSectionCount>& revisions) noexcept {
    for (std::size_t column_index = 0U; column_index < kNeighborhoodColumnCount; ++column_index) {
        const auto* column = neighborhood.columns[column_index];
        for (std::size_t section_index = 0U; section_index < kChunkColumnSectionCount; ++section_index) {
            const auto stamp_index = column_index * kChunkColumnSectionCount + section_index;
            const auto* section = column == nullptr
                ? nullptr : column->section(static_cast<std::uint8_t>(section_index));
            revisions[stamp_index] = section == nullptr ? 0U : section->revision();
        }
    }
}

[[nodiscard]] BlockStateId sample_neighbourhood(
    const ChunkNeighborhoodView& neighborhood,
    std::int32_t local_x,
    std::int32_t relative_y,
    std::int32_t local_z) noexcept {
    if (relative_y < 0 || relative_y >= kWorldMaxY - kWorldMinY + 1) return 0U;

    const std::int32_t dx = local_x < 0 ? -1 : local_x >= 16 ? 1 : 0;
    const std::int32_t dz = local_z < 0 ? -1 : local_z >= 16 ? 1 : 0;
    const auto* column = neighborhood.at(dx, dz);
    if (column == nullptr) return 0U;

    const std::uint32_t world_local_y = static_cast<std::uint32_t>(relative_y);
    const auto section_y = static_cast<std::uint8_t>(world_local_y / 16U);
    const auto local_y = world_local_y % 16U;
    const auto local_block_x = static_cast<std::uint32_t>(local_x < 0 ? 15 : local_x >= 16 ? 0 : local_x);
    const auto local_block_z = static_cast<std::uint32_t>(local_z < 0 ? 15 : local_z >= 16 ? 0 : local_z);
    const auto* section = column->section(section_y);
    if (section == nullptr) return 0U;
    return section->get(SubChunk::index_of(local_block_x, local_y, local_block_z));
}

} // namespace

SnapshotBuildResult build_chunk_snapshot(
    const ChunkNeighborhoodView& neighborhood,
    std::uint8_t section_y,
    ChunkSnapshot18& output,
    ChunkSnapshotStamp& stamp) noexcept {
    if (neighborhood.columns[4U] == nullptr) return {SnapshotBuildError::MissingCenter};
    if (section_y >= kChunkColumnSectionCount) return {SnapshotBuildError::InvalidSection};

    const ChunkPos center = neighborhood.columns[4U]->position();
    if (!validate_neighbour_coordinates(neighborhood, center)) {
        return {SnapshotBuildError::NeighborCoordinateMismatch};
    }

    ChunkSnapshotStamp next_stamp{};
    next_stamp.center = center;
    next_stamp.section_y = section_y;
    next_stamp.columns = neighborhood.columns;
    capture_revisions(neighborhood, next_stamp.section_revisions);

    ChunkSnapshot18 next_snapshot{};
    const std::int32_t section_base_y = static_cast<std::int32_t>(section_y) * 16;
    for (std::uint32_t snapshot_y = 0U; snapshot_y < kSnapshotEdge; ++snapshot_y) {
        const std::int32_t relative_y = section_base_y + static_cast<std::int32_t>(snapshot_y) - 1;
        for (std::uint32_t snapshot_z = 0U; snapshot_z < kSnapshotEdge; ++snapshot_z) {
            const std::int32_t local_z = static_cast<std::int32_t>(snapshot_z) - 1;
            for (std::uint32_t snapshot_x = 0U; snapshot_x < kSnapshotEdge; ++snapshot_x) {
                const std::int32_t local_x = static_cast<std::int32_t>(snapshot_x) - 1;
                next_snapshot.at(snapshot_x, snapshot_y, snapshot_z).state_id =
                    sample_neighbourhood(neighborhood, local_x, relative_y, local_z);
            }
        }
    }

    std::array<std::uint32_t, kNeighborhoodSectionCount> after_revisions{};
    capture_revisions(neighborhood, after_revisions);
    if (after_revisions != next_stamp.section_revisions) {
        return {SnapshotBuildError::SourceChangedDuringBuild};
    }

    output = next_snapshot;
    stamp = next_stamp;
    return {};
}

bool is_chunk_snapshot_current(
    const ChunkNeighborhoodView& neighborhood,
    const ChunkSnapshotStamp& stamp) noexcept {
    if (neighborhood.columns != stamp.columns
        || neighborhood.columns[4U] == nullptr
        || neighborhood.columns[4U]->position() != stamp.center
        || stamp.section_y >= kChunkColumnSectionCount
        || !validate_neighbour_coordinates(neighborhood, stamp.center)) {
        return false;
    }
    std::array<std::uint32_t, kNeighborhoodSectionCount> current_revisions{};
    capture_revisions(neighborhood, current_revisions);
    return current_revisions == stamp.section_revisions;
}

} // namespace mineshaft::world
