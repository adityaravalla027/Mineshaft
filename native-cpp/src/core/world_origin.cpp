#include "mineshaft/core/world_origin.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mineshaft::core {
namespace {
[[nodiscard]] bool finite(Vec3d value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

[[nodiscard]] bool snap_axis(double coordinate, std::int64_t& out) noexcept {
    if (!std::isfinite(coordinate) || std::abs(coordinate) > kMaxExactWorldBlockCoordinate - 512.0) {
        return false;
    }
    const double snapped = std::round(coordinate / static_cast<double>(kRenderOriginGridBlocks))
        * static_cast<double>(kRenderOriginGridBlocks);
    if (!std::isfinite(snapped)
        || snapped < static_cast<double>(std::numeric_limits<std::int64_t>::min())
        || snapped > static_cast<double>(std::numeric_limits<std::int64_t>::max())) {
        return false;
    }
    out = static_cast<std::int64_t>(snapped);
    return true;
}
} // namespace

OriginUpdate WorldOriginRebaser::update(Vec3d camera_world) noexcept {
    if (!finite(camera_world)
        || std::abs(camera_world.x) > kMaxExactWorldBlockCoordinate - 512.0
        || std::abs(camera_world.y) > kMaxExactWorldBlockCoordinate - 512.0
        || std::abs(camera_world.z) > kMaxExactWorldBlockCoordinate - 512.0) {
        return {};
    }

    const Vec3d old_origin = origin_world();
    const double dx = camera_world.x - old_origin.x;
    const double dy = camera_world.y - old_origin.y;
    const double dz = camera_world.z - old_origin.z;
    const double max_axis_distance = std::max({std::abs(dx), std::abs(dy), std::abs(dz)});
    if (max_axis_distance <= kRenderOriginRebaseThresholdBlocks) {
        return {true, false, {}};
    }

    std::array<std::int64_t, 3> next{};
    if (!snap_axis(camera_world.x, next[0])
        || !snap_axis(camera_world.y, next[1])
        || !snap_axis(camera_world.z, next[2])) {
        return {};
    }
    if (next == origin_blocks_) {
        return {true, false, {}};
    }

    const Vec3d next_origin{
        static_cast<double>(next[0]),
        static_cast<double>(next[1]),
        static_cast<double>(next[2]),
    };
    const Vec3d delta{
        next_origin.x - old_origin.x,
        next_origin.y - old_origin.y,
        next_origin.z - old_origin.z,
    };
    origin_blocks_ = next;
    return {true, true, delta};
}

bool WorldOriginRebaser::to_render_relative(Vec3d world_position, Vec3f& out_relative) const noexcept {
    if (!finite(world_position)) {
        return false;
    }
    const Vec3d origin = origin_world();
    const double x = world_position.x - origin.x;
    const double y = world_position.y - origin.y;
    const double z = world_position.z - origin.z;
    constexpr double max_float = static_cast<double>(std::numeric_limits<float>::max());
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)
        || std::abs(x) > max_float || std::abs(y) > max_float || std::abs(z) > max_float) {
        return false;
    }
    out_relative = {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
    return true;
}

Vec3d WorldOriginRebaser::origin_world() const noexcept {
    return {
        static_cast<double>(origin_blocks_[0]),
        static_cast<double>(origin_blocks_[1]),
        static_cast<double>(origin_blocks_[2]),
    };
}

} // namespace mineshaft::core
