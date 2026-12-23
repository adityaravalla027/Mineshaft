#include "mineshaft/lighting/reference_lighting.hpp"

#include "mineshaft/world/greedy_mesher.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace mineshaft::lighting {
namespace {

inline constexpr std::size_t kQueueCapacity = kLightVoxelCount * 16U;
using LevelArray = std::array<std::uint8_t, kLightVoxelCount>;
using QueueArray = std::array<std::uint16_t, kQueueCapacity>;

[[nodiscard]] constexpr std::uint8_t propagation_cost(std::uint8_t opacity) noexcept {
    return std::max<std::uint8_t>(1U, opacity);
}

[[nodiscard]] bool flood_fill(LevelArray& levels,
                              const std::array<LightMaterial, kLightVoxelCount>& materials) noexcept {
    QueueArray queue{};
    std::array<bool, kLightVoxelCount> queued{};
    std::size_t head = 0U;
    std::size_t tail = 0U;

    const auto enqueue = [&](std::uint32_t index) noexcept -> bool {
        if (queued[index]) return true;
        if (tail >= queue.size()) return false;
        queue[tail++] = static_cast<std::uint16_t>(index);
        queued[index] = true;
        return true;
    };

    for (std::uint32_t index = 0U; index < kLightVoxelCount; ++index) {
        if (levels[index] != 0U && !enqueue(index)) return false;
    }

    while (head < tail) {
        const std::uint32_t index = queue[head++];
        queued[index] = false;
        const std::uint8_t current = levels[index];
        if (current <= 1U) continue;

        const std::uint32_t x = index % 16U;
        const std::uint32_t z = (index / 16U) % 16U;
        const std::uint32_t y = index / 256U;

        const auto relax = [&](std::uint32_t nx, std::uint32_t ny, std::uint32_t nz) noexcept -> bool {
            const std::uint32_t neighbour = LightVolume::index(nx, ny, nz);
            const std::uint8_t cost = propagation_cost(materials[neighbour].opacity);
            if (current <= cost) return true;
            const std::uint8_t candidate = static_cast<std::uint8_t>(current - cost);
            if (candidate <= levels[neighbour]) return true;
            levels[neighbour] = candidate;
            return enqueue(neighbour);
        };

        // Stable axis order: +X, -X, +Y, -Y, +Z, -Z.
        if (x < 15U && !relax(x + 1U, y, z)) return false;
        if (x > 0U && !relax(x - 1U, y, z)) return false;
        if (y < 15U && !relax(x, y + 1U, z)) return false;
        if (y > 0U && !relax(x, y - 1U, z)) return false;
        if (z < 15U && !relax(x, y, z + 1U)) return false;
        if (z > 0U && !relax(x, y, z - 1U)) return false;
    }
    return true;
}

} // namespace

bool solve_reference_light(const LightInput& input, LightVolume& output) noexcept {
    for (const LightMaterial material : input.materials) {
        if (material.opacity > 15U || material.block_emission > 15U) return false;
    }
    for (const std::uint8_t sky : input.incoming_sky) {
        if (sky > 15U) return false;
    }

    LevelArray sky_levels{};
    LevelArray block_levels{};

    // Direct vertical sky is applied first. Fully transparent material keeps
    // the incoming level; partial opacity attenuates it; opacity 15 blocks it.
    for (std::uint32_t z = 0U; z < 16U; ++z) {
        for (std::uint32_t x = 0U; x < 16U; ++x) {
            std::uint8_t level = input.incoming_sky[x + 16U * z];
            for (std::uint32_t y = 16U; y-- > 0U;) {
                const std::uint32_t index = LightVolume::index(x, y, z);
                const std::uint8_t opacity = input.materials[index].opacity;
                level = level > opacity ? static_cast<std::uint8_t>(level - opacity) : 0U;
                sky_levels[index] = level;
            }
        }
    }

    for (std::uint32_t index = 0U; index < kLightVoxelCount; ++index) {
        block_levels[index] = input.materials[index].block_emission;
    }

    if (!flood_fill(sky_levels, input.materials)
        || !flood_fill(block_levels, input.materials)) {
        return false;
    }

    LightVolume solved{};
    for (std::uint32_t index = 0U; index < kLightVoxelCount; ++index) {
        solved.packed[index] = LightChannels::encode(sky_levels[index], block_levels[index]).packed;
    }
    output = solved;
    return true;
}

void apply_to_snapshot(const LightVolume& light,
                       ChunkSnapshot18& snapshot) noexcept {
    for (std::uint32_t y = 0U; y < 16U; ++y) {
        for (std::uint32_t z = 0U; z < 16U; ++z) {
            for (std::uint32_t x = 0U; x < 16U; ++x) {
                snapshot.at(x + 1U, y + 1U, z + 1U).packed_light =
                    light.packed[LightVolume::index(x, y, z)];
            }
        }
    }
}

} // namespace mineshaft::lighting
