#pragma once

#include "mineshaft/world/chunk_column.hpp"
#include "mineshaft/world/greedy_mesher.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace mineshaft::world {

inline constexpr std::size_t kNeighborhoodColumnCount = 9U;
inline constexpr std::size_t kNeighborhoodSectionCount =
    kNeighborhoodColumnCount * kChunkColumnSectionCount;

// Columns are row-major in Z then X order: index=(dz+1)*3+(dx+1).
// The center column is mandatory; absent neighbours are treated as air and
// are recorded in the stamp so their later arrival invalidates this snapshot.
struct ChunkNeighborhoodView final {
    std::array<const ChunkColumn*, kNeighborhoodColumnCount> columns{};

    [[nodiscard]] constexpr const ChunkColumn* at(std::int32_t dx,
                                                   std::int32_t dz) const noexcept {
        if (dx < -1 || dx > 1 || dz < -1 || dz > 1) return nullptr;
        const auto index = static_cast<std::size_t>(dz + 1) * 3U
            + static_cast<std::size_t>(dx + 1);
        return columns[index];
    }
};

using ChunkSnapshotColumnArray =
    std::array<const ChunkColumn*, kNeighborhoodColumnCount>;
using ChunkSnapshotRevisionArray =
    std::array<std::uint32_t, kNeighborhoodSectionCount>;

struct ChunkSnapshotStamp final {
    ChunkPos center{};
    std::uint8_t section_y{};
    ChunkSnapshotColumnArray columns{};
    ChunkSnapshotRevisionArray section_revisions{};
};

// Pointer alignment differs across Android ABIs: the stamp is 960 bytes on
// 64-bit targets and 920 bytes on ARMv7. Keep the member offsets explicit
// without assuming that the section byte is followed by seven padding bytes.
inline constexpr std::size_t kChunkSnapshotStampColumnsOffset =
    ((sizeof(ChunkPos) + sizeof(std::uint8_t)
      + alignof(ChunkSnapshotColumnArray) - 1U)
     / alignof(ChunkSnapshotColumnArray)) * alignof(ChunkSnapshotColumnArray);
static_assert(offsetof(ChunkSnapshotStamp, center) == 0U);
static_assert(offsetof(ChunkSnapshotStamp, section_y) == sizeof(ChunkPos));
static_assert(offsetof(ChunkSnapshotStamp, columns) == kChunkSnapshotStampColumnsOffset);
static_assert(sizeof(ChunkSnapshotColumnArray)
              == kNeighborhoodColumnCount * sizeof(const ChunkColumn*));
static_assert(offsetof(ChunkSnapshotStamp, section_revisions)
              == kChunkSnapshotStampColumnsOffset + sizeof(ChunkSnapshotColumnArray));
static_assert(sizeof(ChunkSnapshotStamp)
              == kChunkSnapshotStampColumnsOffset + sizeof(ChunkSnapshotColumnArray)
                 + sizeof(ChunkSnapshotRevisionArray));

enum class SnapshotBuildError : std::uint8_t {
    None = 0U,
    MissingCenter = 1U,
    InvalidSection = 2U,
    NeighborCoordinateMismatch = 3U,
    SourceChangedDuringBuild = 4U,
};

struct SnapshotBuildResult final {
    SnapshotBuildError error{SnapshotBuildError::None};
    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return error == SnapshotBuildError::None;
    }
};

// Builds the mesh snapshot for one section. The caller MUST hold a stable
// world read lock for every non-null column from entry through return. This
// avoids data races with SubChunk writes; all non-null column objects must
// also remain alive and at stable addresses until the stamp is checked. The
// captured revisions then let the caller reject a snapshot if any source
// changes before mesh publication.
// Output arguments remain unchanged on every failure.
[[nodiscard]] SnapshotBuildResult build_chunk_snapshot(
    const ChunkNeighborhoodView& neighborhood,
    std::uint8_t section_y,
    ChunkSnapshot18& output,
    ChunkSnapshotStamp& stamp) noexcept;

// Call immediately before publishing a mesh. Returns false if a neighbour
// loaded/unloaded, was replaced, changed coordinate, or any section revision
// differs from the snapshot's capture.
[[nodiscard]] bool is_chunk_snapshot_current(
    const ChunkNeighborhoodView& neighborhood,
    const ChunkSnapshotStamp& stamp) noexcept;

} // namespace mineshaft::world
