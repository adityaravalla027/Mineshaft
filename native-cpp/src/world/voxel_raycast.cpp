#include "mineshaft/world/voxel_raycast.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace mineshaft {
namespace {
constexpr double kTieEpsilon = 1.0e-12;
constexpr double kMaximumRayDistance = 1000000.0;

[[nodiscard]] HitFace entering_face(std::uint32_t axis, std::int32_t step) noexcept {
    if (axis == 0U) return step > 0 ? HitFace::NegativeX : HitFace::PositiveX;
    if (axis == 1U) return step > 0 ? HitFace::NegativeY : HitFace::PositiveY;
    return step > 0 ? HitFace::NegativeZ : HitFace::PositiveZ;
}

} // namespace

bool raycast_voxels(const RaycastQuery& query, BlockHit& out_hit) noexcept {
    if (query.get_block == nullptr || query.is_targetable == nullptr ||
        !std::isfinite(query.max_distance) || query.max_distance < 0.0 ||
        query.max_distance > kMaximumRayDistance ||
        !std::isfinite(query.origin.x) || !std::isfinite(query.origin.y) || !std::isfinite(query.origin.z) ||
        !std::isfinite(query.direction.x) || !std::isfinite(query.direction.y) || !std::isfinite(query.direction.z)) {
        return false;
    }

    const double length = std::sqrt(query.direction.x * query.direction.x +
                                    query.direction.y * query.direction.y +
                                    query.direction.z * query.direction.z);
    if (!std::isfinite(length) || length <= std::numeric_limits<double>::min()) return false;

    const std::array<double, 3> origin{query.origin.x, query.origin.y, query.origin.z};
    const std::array<double, 3> direction{
        query.direction.x / length, query.direction.y / length, query.direction.z / length};
    std::array<std::int64_t, 3> cell{};
    std::array<std::int32_t, 3> step{};
    std::array<double, 3> delta{};
    std::array<double, 3> maximum{};

    for (std::uint32_t axis = 0U; axis < 3U; ++axis) {
        if (std::abs(origin[axis]) > static_cast<double>(std::numeric_limits<std::int64_t>::max() / 2)) return false;
        const double floored = std::floor(origin[axis]);
        cell[axis] = static_cast<std::int64_t>(floored);
        step[axis] = direction[axis] > 0.0 ? 1 : (direction[axis] < 0.0 ? -1 : 0);
        if (step[axis] < 0 && origin[axis] == floored) --cell[axis];
        if (direction[axis] == 0.0) {
            delta[axis] = std::numeric_limits<double>::infinity();
            maximum[axis] = std::numeric_limits<double>::infinity();
        } else {
            delta[axis] = std::abs(1.0 / direction[axis]);
            maximum[axis] = step[axis] > 0
                ? (static_cast<double>(cell[axis] + 1) - origin[axis]) / direction[axis]
                : (origin[axis] - static_cast<double>(cell[axis])) / -direction[axis];
        }
    }

    double entry_distance = 0.0;
    HitFace last_face = HitFace::Inside;
    while (entry_distance <= query.max_distance + kTieEpsilon) {
        const auto state = query.get_block(query.context, cell[0], cell[1], cell[2]);
        if (query.is_targetable(state)) {
            out_hit = BlockHit{
                .x = cell[0], .y = cell[1], .z = cell[2], .state = state,
                .entered_face = last_face,
                .point = {
                    query.origin.x + direction[0] * entry_distance,
                    query.origin.y + direction[1] * entry_distance,
                    query.origin.z + direction[2] * entry_distance,
                },
                .distance = entry_distance,
            };
            return true;
        }

        const double next_boundary = std::min({maximum[0], maximum[1], maximum[2]});
        if (!std::isfinite(next_boundary) || next_boundary > query.max_distance + kTieEpsilon) break;

        bool advanced = false;
        // Deterministic tie policy: advance all tied axes, with X/Y/Z selecting
        // the reported single-face normal when the crossing is an edge/corner.
        for (std::uint32_t axis = 0U; axis < 3U; ++axis) {
            if (std::abs(maximum[axis] - next_boundary) <= kTieEpsilon) {
                if (!advanced) last_face = entering_face(axis, step[axis]);
                if ((step[axis] > 0 && cell[axis] == std::numeric_limits<std::int64_t>::max()) ||
                    (step[axis] < 0 && cell[axis] == std::numeric_limits<std::int64_t>::min())) return false;
                cell[axis] += step[axis];
                maximum[axis] += delta[axis];
                advanced = true;
            }
        }
        if (!advanced) break;
        entry_distance = next_boundary;
    }
    return false;
}

} // namespace mineshaft
