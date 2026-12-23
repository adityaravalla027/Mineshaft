#pragma once

#include "mineshaft/core/types.hpp"

#include <array>
#include <cstdint>

namespace mineshaft::core {

inline constexpr std::int64_t kRenderOriginGridBlocks = 256;
inline constexpr double kRenderOriginRebaseThresholdBlocks = 192.0;
inline constexpr double kMaxExactWorldBlockCoordinate = 9'007'199'254'740'991.0; // 2^53 - 1

struct OriginUpdate final {
    bool valid{};
    bool changed{};
    Vec3d origin_delta{}; // New origin minus old origin; subtract from cached render-relative transforms.
};

// World coordinates remain double precision / integer-addressable. This class
// only changes the render origin; it must never mutate authoritative world data.
class WorldOriginRebaser final {
public:
    [[nodiscard]] OriginUpdate update(Vec3d camera_world) noexcept;

    [[nodiscard]] bool to_render_relative(Vec3d world_position, Vec3f& out_relative) const noexcept;
    [[nodiscard]] Vec3d origin_world() const noexcept;
    [[nodiscard]] const std::array<std::int64_t, 3>& origin_blocks() const noexcept { return origin_blocks_; }

private:
    std::array<std::int64_t, 3> origin_blocks_{};
};

} // namespace mineshaft::core
