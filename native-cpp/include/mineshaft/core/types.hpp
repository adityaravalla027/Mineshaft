#pragma once

#include <cstdint>
#include <type_traits>

namespace mineshaft {

using BlockStateId = std::uint16_t;
using ItemId = std::uint32_t;
using EntityId = std::uint32_t;
using Tick = std::uint64_t;
using DimensionId = std::uint16_t;
using ChunkCoord = std::int32_t;

struct BlockState final {
    BlockStateId canonical_id{};
};
static_assert(sizeof(BlockState) == 2);
static_assert(alignof(BlockState) == 2);
static_assert(std::is_trivially_copyable_v<BlockState>);
static_assert(std::is_standard_layout_v<BlockState>);

struct Vec3d final {
    double x{};
    double y{};
    double z{};
};
static_assert(sizeof(Vec3d) == 24);

struct Vec3f final {
    float x{};
    float y{};
    float z{};
};
static_assert(sizeof(Vec3f) == 12);

struct Aabb final {
    Vec3d min{};
    Vec3d max{};
};
static_assert(sizeof(Aabb) == 48);

} // namespace mineshaft
