#pragma once

#include "mineshaft/core/types.hpp"

#include <cstdint>

namespace mineshaft {

enum class HitFace : std::uint8_t { PositiveX, NegativeX, PositiveY, NegativeY, PositiveZ, NegativeZ, Inside };
using BlockLookup = BlockStateId (*)(const void* context, std::int64_t x, std::int64_t y, std::int64_t z) noexcept;
using TargetPolicy = bool (*)(BlockStateId state) noexcept;

struct RaycastQuery final {
    Vec3d origin{};
    Vec3d direction{}; // normalized internally; caller may pass any non-zero finite vector
    double max_distance{};
    const void* context{};
    BlockLookup get_block{};
    TargetPolicy is_targetable{};
};

struct BlockHit final {
    std::int64_t x{};
    std::int64_t y{};
    std::int64_t z{};
    BlockStateId state{};
    HitFace entered_face{HitFace::Inside};
    Vec3d point{};
    double distance{};
};

[[nodiscard]] bool raycast_voxels(const RaycastQuery& query, BlockHit& out_hit) noexcept;

} // namespace mineshaft
