#pragma once

#include "mineshaft/world/subchunk.hpp"

#include <array>
#include <cstdint>

namespace mineshaft {
struct ChunkSnapshot18;
}

namespace mineshaft::lighting {

inline constexpr std::size_t kLightVoxelCount = kSubChunkVoxelCount;
inline constexpr std::size_t kLightColumnCount = 16U * 16U;

// Material opacity and block emission are 4-bit values. Opacity 0 is
// transparent; opacity 15 blocks incoming propagation. Emissive opaque
// cells may still seed their own block-light channel.
struct LightMaterial final {
    std::uint8_t opacity{};
    std::uint8_t block_emission{};
};
static_assert(sizeof(LightMaterial) == 2U);

struct LightInput final {
    std::array<LightMaterial, kLightVoxelCount> materials{};
    // Incoming direct sky level above each (x,z) column, in [0,15]. This is
    // supplied by the section above or by the dimension's sky boundary.
    std::array<std::uint8_t, kLightColumnCount> incoming_sky{};
};

struct LightChannels final {
    std::uint8_t packed{};

    [[nodiscard]] constexpr std::uint8_t sky() const noexcept {
        return static_cast<std::uint8_t>(packed & 0x0FU);
    }
    [[nodiscard]] constexpr std::uint8_t block() const noexcept {
        return static_cast<std::uint8_t>((packed >> 4U) & 0x0FU);
    }
    [[nodiscard]] static constexpr LightChannels encode(
        std::uint8_t sky_level, std::uint8_t block_level) noexcept {
        return {static_cast<std::uint8_t>((sky_level & 0x0FU)
            | static_cast<std::uint8_t>((block_level & 0x0FU) << 4U))};
    }
};
static_assert(sizeof(LightChannels) == 1U);

struct LightVolume final {
    std::array<std::uint8_t, kLightVoxelCount> packed{};

    [[nodiscard]] static constexpr std::uint32_t index(
        std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept {
        return x + 16U * (z + 16U * y);
    }
    [[nodiscard]] constexpr LightChannels at(
        std::uint32_t x, std::uint32_t y, std::uint32_t z) const noexcept {
        if (x >= 16U || y >= 16U || z >= 16U) return {};
        return {packed[index(x, y, z)]};
    }
};

// Deterministic, synchronous correctness reference. Uses fixed-size work
// storage and performs no heap allocation. On invalid 4-bit input, returns
// false and leaves output unchanged. This is a full-section solve, not an
// incremental queue scheduler or a cross-chunk border transaction system.
[[nodiscard]] bool solve_reference_light(const LightInput& input,
                                         LightVolume& output) noexcept;

// Copies only the 16^3 interior light bytes into the one-cell-padded mesher
// snapshot. State IDs, AO flags and all halo cells are preserved.
void apply_to_snapshot(const LightVolume& light,
                       ChunkSnapshot18& snapshot) noexcept;

} // namespace mineshaft::lighting
