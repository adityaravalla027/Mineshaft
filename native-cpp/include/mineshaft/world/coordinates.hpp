#pragma once

#include <cstdint>
#include <limits>
#include <optional>

namespace mineshaft::world {

inline constexpr std::int64_t kBlocksPerChunk = 16;
inline constexpr std::int64_t kBlocksPerSubChunk = 16;
inline constexpr std::uint32_t kBlocksPerSubChunkCount = 16U * 16U * 16U;
inline constexpr std::int32_t kWorldMinY = -64;
inline constexpr std::int32_t kWorldMaxY = 319;
inline constexpr std::uint8_t kSectionsPerColumn = 24U;

struct BlockPos final {
    std::int64_t x{};
    std::int64_t y{};
    std::int64_t z{};
    friend constexpr bool operator==(const BlockPos&, const BlockPos&) noexcept = default;
};

struct ChunkPos final {
    std::int64_t x{};
    std::int64_t z{};
    friend constexpr bool operator==(const ChunkPos&, const ChunkPos&) noexcept = default;
};

struct LocalBlockPos final {
    std::uint8_t x{};
    std::uint8_t y{};
    std::uint8_t z{};
    friend constexpr bool operator==(const LocalBlockPos&, const LocalBlockPos&) noexcept = default;
};

// section_y is zero-based: 0 maps to Y=-64 and 23 maps to Y=304..319.
struct BlockAddress final {
    ChunkPos chunk{};
    std::uint8_t section_y{};
    std::uint8_t local_x{};
    std::uint8_t local_y{};
    std::uint8_t local_z{};
    friend constexpr bool operator==(const BlockAddress&, const BlockAddress&) noexcept = default;
};

[[nodiscard]] constexpr std::int64_t floor_div_16(std::int64_t value) noexcept {
    const std::int64_t quotient = value / kBlocksPerChunk;
    const std::int64_t remainder = value % kBlocksPerChunk;
    return remainder < 0 ? quotient - 1 : quotient;
}

[[nodiscard]] constexpr std::uint8_t floor_mod_16(std::int64_t value) noexcept {
    const std::int64_t remainder = value % kBlocksPerChunk;
    return static_cast<std::uint8_t>(remainder < 0 ? remainder + kBlocksPerChunk : remainder);
}

[[nodiscard]] constexpr bool valid_world_y(std::int64_t y) noexcept {
    return y >= kWorldMinY && y <= kWorldMaxY;
}

// On failure, out is left unchanged. Horizontal block coordinates preserve the
// complete signed 64-bit range; vertical coordinates are bounded by the world.
[[nodiscard]] constexpr bool locate_block(BlockPos position, BlockAddress& out) noexcept {
    if (!valid_world_y(position.y)) {
        return false;
    }
    const std::int64_t relative_y = position.y - static_cast<std::int64_t>(kWorldMinY);
    const BlockAddress candidate{
        .chunk = {floor_div_16(position.x), floor_div_16(position.z)},
        .section_y = static_cast<std::uint8_t>(relative_y / kBlocksPerSubChunk),
        .local_x = floor_mod_16(position.x),
        .local_y = static_cast<std::uint8_t>(relative_y % kBlocksPerSubChunk),
        .local_z = floor_mod_16(position.z),
    };
    out = candidate;
    return true;
}

// Compose is the inverse of locate_block for valid addresses. It checks the
// section/local fields and multiplication bounds before modifying out.
[[nodiscard]] constexpr bool compose_block_position(const BlockAddress& address, BlockPos& out) noexcept {
    if (address.section_y >= kSectionsPerColumn
        || address.local_x >= 16U || address.local_y >= 16U || address.local_z >= 16U) {
        return false;
    }

    constexpr std::int64_t min_chunk = std::numeric_limits<std::int64_t>::min() / kBlocksPerChunk;
    constexpr std::int64_t max_chunk = std::numeric_limits<std::int64_t>::max() / kBlocksPerChunk;
    if (address.chunk.x < min_chunk || address.chunk.x > max_chunk
        || address.chunk.z < min_chunk || address.chunk.z > max_chunk) {
        return false;
    }

    const std::int64_t base_x = address.chunk.x * kBlocksPerChunk;
    const std::int64_t base_z = address.chunk.z * kBlocksPerChunk;
    const auto local_x = static_cast<std::int64_t>(address.local_x);
    const auto local_z = static_cast<std::int64_t>(address.local_z);
    if (base_x > std::numeric_limits<std::int64_t>::max() - local_x
        || base_z > std::numeric_limits<std::int64_t>::max() - local_z) {
        return false;
    }

    const std::int64_t y = static_cast<std::int64_t>(kWorldMinY)
        + static_cast<std::int64_t>(address.section_y) * kBlocksPerSubChunk
        + static_cast<std::int64_t>(address.local_y);
    const BlockPos candidate{base_x + local_x, y, base_z + local_z};
    out = candidate;
    return true;
}

// Canonical dense sub-chunk index: x + 16 * (z + 16 * y).
[[nodiscard]] constexpr std::optional<std::uint16_t> local_index(LocalBlockPos local) noexcept {
    if (local.x >= 16U || local.y >= 16U || local.z >= 16U) {
        return std::nullopt;
    }
    const auto index = static_cast<std::uint32_t>(local.x)
        + 16U * (static_cast<std::uint32_t>(local.z)
        + 16U * static_cast<std::uint32_t>(local.y));
    return static_cast<std::uint16_t>(index);
}

[[nodiscard]] constexpr LocalBlockPos local_from_index(std::uint16_t index) noexcept {
    if (index >= kBlocksPerSubChunkCount) {
        return {};
    }
    return {
        static_cast<std::uint8_t>(index % 16U),
        static_cast<std::uint8_t>(index / 256U),
        static_cast<std::uint8_t>((index / 16U) % 16U),
    };
}

static_assert(floor_div_16(-1) == -1 && floor_mod_16(-1) == 15U);
static_assert(floor_div_16(-16) == -1 && floor_mod_16(-16) == 0U);
static_assert(floor_div_16(-17) == -2 && floor_mod_16(-17) == 15U);
static_assert(kSectionsPerColumn == 24U);
static_assert(kBlocksPerSubChunkCount == 4096U);

} // namespace mineshaft::world
