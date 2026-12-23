#include "mineshaft/game/game_runtime.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace mineshaft::game {
namespace {
struct Color final { float r; float g; float b; };

[[nodiscard]] Color biome_color(generation::BiomeId biome) noexcept {
    using generation::BiomeId;
    switch (biome) {
    case BiomeId::Plains: return {0.34F, 0.57F, 0.27F};
    case BiomeId::Forest: return {0.16F, 0.39F, 0.20F};
    case BiomeId::Desert: return {0.72F, 0.60F, 0.37F};
    case BiomeId::Taiga: return {0.23F, 0.43F, 0.29F};
    case BiomeId::SnowyTaiga: return {0.70F, 0.78F, 0.80F};
    case BiomeId::Swamp: return {0.30F, 0.43F, 0.28F};
    case BiomeId::Mountains: return {0.48F, 0.49F, 0.45F};
    case BiomeId::Ocean: return {0.14F, 0.43F, 0.62F};
    }
    return {0.32F, 0.50F, 0.28F};
}

[[nodiscard]] Color scale(Color c, float factor) noexcept {
    return {c.r * factor, c.g * factor, c.b * factor};
}

[[nodiscard]] float clamp_axis(float value) noexcept {
    return std::clamp(value, -1.0F, 1.0F);
}
} // namespace

GameRuntime::GameRuntime(std::uint64_t world_seed)
    : world_seed_(world_seed), terrain_(world_seed) {
    player_.x = 0.5;
    player_.z = 0.5;
    player_.y = walkable_surface(player_.x, player_.z) + 0.02;
    player_.grounded = true;
}

generation::TerrainSample GameRuntime::sample(std::int64_t x, std::int64_t z) const noexcept {
    return terrain_.sample(x, z);
}

double GameRuntime::walkable_surface(double x, double z) const noexcept {
    const auto sx = static_cast<std::int64_t>(std::floor(x));
    const auto sz = static_cast<std::int64_t>(std::floor(z));
    const auto s = terrain_.sample(sx, sz);
    const bool water = s.biome == generation::BiomeId::Ocean || s.surface_y < terrain_.sea_level();
    return static_cast<double>(water ? terrain_.sea_level() + 1 : s.surface_y + 1);
}

void GameRuntime::update(const GameInput& input, double delta_seconds) noexcept {
    const double dt = std::clamp(delta_seconds, 0.0, 0.05);
    player_.yaw += input.look_yaw;
    player_.pitch = std::clamp(player_.pitch + input.look_pitch, -1.35F, 1.35F);

    const float forward = clamp_axis(input.move_forward);
    const float strafe = clamp_axis(input.move_strafe);
    const float magnitude = std::sqrt(forward * forward + strafe * strafe);
    if (magnitude > 0.0001F && dt > 0.0) {
        const float f = forward / std::max(1.0F, magnitude);
        const float s = strafe / std::max(1.0F, magnitude);
        const double sin_yaw = std::sin(static_cast<double>(player_.yaw));
        const double cos_yaw = std::cos(static_cast<double>(player_.yaw));
        const double speed = input.sprint ? 5.612 : 4.317;
        const double dx = (sin_yaw * static_cast<double>(f) + cos_yaw * static_cast<double>(s)) * speed * dt;
        const double dz = (-cos_yaw * static_cast<double>(f) + sin_yaw * static_cast<double>(s)) * speed * dt;
        const double next_x = player_.x + dx;
        const double next_z = player_.z + dz;
        const double next_ground = walkable_surface(next_x, next_z);
        const double current_ground = walkable_surface(player_.x, player_.z);
        // Player AABB is 0.6 x 1.8 blocks. This first native client uses a
        // conservative heightfield step check; swept voxel collision is M6.
        if ((next_ground <= current_ground + 1.01 || !player_.grounded) && !survival_.snapshot().dead) {
            player_.x = next_x;
            player_.z = next_z;
            const double distance = std::sqrt(dx * dx + dz * dz);
            survival_.add_exhaustion(static_cast<float>(distance * (input.sprint ? 0.1 : 0.01)));
        }
    }

    if (input.jump && player_.grounded && !survival_.snapshot().dead) {
        player_.vertical_velocity = 8.0;
        player_.grounded = false;
        survival_.add_exhaustion(0.05F);
    }
    if (!player_.grounded) {
        player_.vertical_velocity -= 22.0 * dt;
        player_.y += player_.vertical_velocity * dt;
        const double floor_y = walkable_surface(player_.x, player_.z) + 0.02;
        if (player_.y <= floor_y) {
            player_.y = floor_y;
            player_.vertical_velocity = 0.0;
            player_.grounded = true;
        }
    } else {
        player_.y = walkable_surface(player_.x, player_.z) + 0.02;
    }

    survival_time_remainder_ += dt;
    constexpr double tick_seconds = 1.0 / 20.0;
    std::uint32_t ticks = 0U;
    while (survival_time_remainder_ + 1.0e-9 >= tick_seconds && ticks < 5U) {
        survival_.tick();
        survival_time_remainder_ -= tick_seconds;
        ++ticks;
    }
}

void GameRuntime::respawn() noexcept {
    survival_.respawn();
    player_ = PlayerState{};
    player_.x = 0.5;
    player_.z = 0.5;
    player_.y = walkable_surface(player_.x, player_.z) + 0.02;
    player_.grounded = true;
    survival_time_remainder_ = 0.0;
}

void GameRuntime::append_quad(std::vector<TerrainVertex>& output,
                              const TerrainVertex& a, const TerrainVertex& b,
                              const TerrainVertex& c, const TerrainVertex& d) {
    output.insert(output.end(), {a, b, c, a, c, d});
}

std::vector<TerrainVertex> GameRuntime::build_terrain_mesh(
    std::int32_t center_x, std::int32_t center_z, std::uint32_t radius) const {
    const std::uint32_t diameter = radius * 2U;
    if (radius == 0U || radius > 128U) return {};

    struct Cell final {
        std::int16_t height{};
        std::int16_t visible_height{};
        generation::BiomeId biome{generation::BiomeId::Plains};
    };
    const std::size_t count = static_cast<std::size_t>(diameter) * diameter;
    std::vector<Cell> cells(count);
    const std::int64_t origin_x = static_cast<std::int64_t>(center_x) - static_cast<std::int64_t>(radius);
    const std::int64_t origin_z = static_cast<std::int64_t>(center_z) - static_cast<std::int64_t>(radius);
    const auto index = [diameter](std::uint32_t x, std::uint32_t z) {
        return static_cast<std::size_t>(z) * diameter + x;
    };

    for (std::uint32_t z = 0U; z < diameter; ++z) {
        for (std::uint32_t x = 0U; x < diameter; ++x) {
            const auto s = terrain_.sample(origin_x + static_cast<std::int64_t>(x),
                                           origin_z + static_cast<std::int64_t>(z));
            const bool water = s.biome == generation::BiomeId::Ocean || s.surface_y < terrain_.sea_level();
            cells[index(x, z)] = Cell{s.surface_y,
                static_cast<std::int16_t>(water ? terrain_.sea_level() : s.surface_y), s.biome};
        }
    }

    std::vector<TerrainVertex> vertices;
    vertices.reserve(count * 30U);
    const auto make_vertex = [](float x, float y, float z, Color c) {
        return TerrainVertex{x, y, z, c.r, c.g, c.b};
    };

    for (std::uint32_t z = 0U; z < diameter; ++z) {
        for (std::uint32_t x = 0U; x < diameter; ++x) {
            const Cell& cell = cells[index(x, z)];
            const float x0 = static_cast<float>(origin_x + static_cast<std::int64_t>(x));
            const float z0 = static_cast<float>(origin_z + static_cast<std::int64_t>(z));
            const float y = static_cast<float>(cell.visible_height) + 1.0F;
            const Color top = biome_color(cell.biome);
            append_quad(vertices,
                make_vertex(x0, y, z0, top), make_vertex(x0 + 1.0F, y, z0, top),
                make_vertex(x0 + 1.0F, y, z0 + 1.0F, top), make_vertex(x0, y, z0 + 1.0F, top));

            const std::array<std::array<int, 2>, 4> offsets{{{{0, -1}}, {{1, 0}}, {{0, 1}}, {{-1, 0}}}};
            for (std::size_t face = 0U; face < offsets.size(); ++face) {
                const int nx = static_cast<int>(x) + offsets[face][0];
                const int nz = static_cast<int>(z) + offsets[face][1];
                std::int16_t neighbour_height = static_cast<std::int16_t>(-64);
                if (nx >= 0 && nz >= 0 && nx < static_cast<int>(diameter) && nz < static_cast<int>(diameter)) {
                    neighbour_height = cells[index(static_cast<std::uint32_t>(nx), static_cast<std::uint32_t>(nz))].visible_height;
                }
                const float lower = static_cast<float>(neighbour_height) + 1.0F;
                if (lower >= y) continue;
                const Color side = scale(top, 0.68F);
                const float x1 = x0 + 1.0F;
                const float z1 = z0 + 1.0F;
                switch (face) {
                case 0U: append_quad(vertices, make_vertex(x0, lower, z0, side), make_vertex(x1, lower, z0, side), make_vertex(x1, y, z0, side), make_vertex(x0, y, z0, side)); break;
                case 1U: append_quad(vertices, make_vertex(x1, lower, z0, side), make_vertex(x1, lower, z1, side), make_vertex(x1, y, z1, side), make_vertex(x1, y, z0, side)); break;
                case 2U: append_quad(vertices, make_vertex(x1, lower, z1, side), make_vertex(x0, lower, z1, side), make_vertex(x0, y, z1, side), make_vertex(x1, y, z1, side)); break;
                default: append_quad(vertices, make_vertex(x0, lower, z1, side), make_vertex(x0, lower, z0, side), make_vertex(x0, y, z0, side), make_vertex(x0, y, z1, side)); break;
                }
            }
        }
    }
    return vertices;
}

} // namespace mineshaft::game
