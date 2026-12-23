#pragma once

#include "mineshaft/core/types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace mineshaft {

enum class Face : std::uint8_t { PositiveX = 0U, NegativeX = 1U, PositiveY = 2U, NegativeY = 3U, PositiveZ = 4U, NegativeZ = 5U };
enum class RenderPass : std::uint8_t { Opaque = 0U, Cutout = 1U, Translucent = 2U };

enum MaterialFlags : std::uint8_t {
    MaterialRenderable = 1U << 0U,
    MaterialOccludes = 1U << 1U,
    MaterialTwoSided = 1U << 2U,
    MaterialEmissive = 1U << 3U,
};

struct BlockMaterial final {
    std::array<std::uint16_t, 3> texture_layers{}; // top, side, bottom
    RenderPass render_pass{RenderPass::Opaque};
    std::uint8_t flags{};
};
static_assert(sizeof(BlockMaterial) == 8U);

struct VoxelCell final {
    BlockStateId state_id{};
    std::uint8_t packed_light{}; // low nibble skylight, high nibble blocklight
    std::uint8_t packed_ao_flags{}; // AO in low 2 bits; remaining bits reserved
};
static_assert(sizeof(VoxelCell) == 4U);

inline constexpr std::uint32_t kSnapshotEdge = 18U;
inline constexpr std::size_t kSnapshotCellCount = 18U * 18U * 18U;

struct alignas(64) ChunkSnapshot18 final {
    std::array<VoxelCell, kSnapshotCellCount> cells{};

    [[nodiscard]] static constexpr std::size_t index(std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept {
        return x + 18U * (z + 18U * y);
    }
    [[nodiscard]] VoxelCell& at(std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept {
        return cells[index(x, y, z)];
    }
    [[nodiscard]] const VoxelCell& at(std::uint32_t x, std::uint32_t y, std::uint32_t z) const noexcept {
        return cells[index(x, y, z)];
    }
};
static_assert(sizeof(ChunkSnapshot18) == 23360U);
static_assert(alignof(ChunkSnapshot18) == 64U);

// Explicit uint64_t ABI. Never rely on compiler bit-field ordering.
struct alignas(8) PackedVertex final {
    std::uint64_t bits{};

    [[nodiscard]] static constexpr PackedVertex encode(
        std::uint8_t x, std::uint8_t y, std::uint8_t z, Face face,
        std::uint8_t uv_corner, std::uint8_t ao,
        std::uint8_t sky_light, std::uint8_t block_light,
        std::uint16_t texture_layer, std::uint16_t flags = 0U) noexcept {
        const std::uint64_t value =
            (static_cast<std::uint64_t>(x & 0x1FU) << 0U) |
            (static_cast<std::uint64_t>(y & 0x1FU) << 5U) |
            (static_cast<std::uint64_t>(z & 0x1FU) << 10U) |
            (static_cast<std::uint64_t>(face) << 15U) |
            (static_cast<std::uint64_t>(uv_corner & 0x03U) << 18U) |
            (static_cast<std::uint64_t>(ao & 0x03U) << 20U) |
            (static_cast<std::uint64_t>(sky_light & 0x0FU) << 22U) |
            (static_cast<std::uint64_t>(block_light & 0x0FU) << 26U) |
            (static_cast<std::uint64_t>(texture_layer) << 30U) |
            (static_cast<std::uint64_t>(flags) << 46U);
        return PackedVertex{value};
    }

    [[nodiscard]] constexpr std::uint8_t x() const noexcept { return static_cast<std::uint8_t>((bits >> 0U) & 0x1FU); }
    [[nodiscard]] constexpr std::uint8_t y() const noexcept { return static_cast<std::uint8_t>((bits >> 5U) & 0x1FU); }
    [[nodiscard]] constexpr std::uint8_t z() const noexcept { return static_cast<std::uint8_t>((bits >> 10U) & 0x1FU); }
    [[nodiscard]] constexpr Face face() const noexcept { return static_cast<Face>((bits >> 15U) & 0x07U); }
    [[nodiscard]] constexpr std::uint8_t uv_corner() const noexcept { return static_cast<std::uint8_t>((bits >> 18U) & 0x03U); }
    [[nodiscard]] constexpr std::uint8_t ao() const noexcept { return static_cast<std::uint8_t>((bits >> 20U) & 0x03U); }
    [[nodiscard]] constexpr std::uint8_t sky_light() const noexcept { return static_cast<std::uint8_t>((bits >> 22U) & 0x0FU); }
    [[nodiscard]] constexpr std::uint8_t block_light() const noexcept { return static_cast<std::uint8_t>((bits >> 26U) & 0x0FU); }
    [[nodiscard]] constexpr std::uint16_t texture_layer() const noexcept { return static_cast<std::uint16_t>((bits >> 30U) & 0xFFFFU); }
    [[nodiscard]] constexpr std::uint16_t flags() const noexcept { return static_cast<std::uint16_t>((bits >> 46U) & 0xFFFFU); }
    [[nodiscard]] constexpr std::uint8_t reserved() const noexcept { return static_cast<std::uint8_t>((bits >> 62U) & 0x03U); }
};
static_assert(sizeof(PackedVertex) == 8U);
static_assert(alignof(PackedVertex) == 8U);

struct MeshData final {
    std::vector<PackedVertex> vertices{};
    std::vector<std::uint32_t> indices{};
    [[nodiscard]] std::size_t byte_size() const noexcept {
        return vertices.size() * sizeof(PackedVertex) + indices.size() * sizeof(std::uint32_t);
    }
};

class MeshResult final {
public:
    [[nodiscard]] const MeshData& pass(RenderPass render_pass) const noexcept {
        return passes_[static_cast<std::size_t>(render_pass)];
    }
    [[nodiscard]] MeshData& pass(RenderPass render_pass) noexcept {
        return passes_[static_cast<std::size_t>(render_pass)];
    }
    [[nodiscard]] std::size_t byte_size() const noexcept {
        return passes_[0].byte_size() + passes_[1].byte_size() + passes_[2].byte_size();
    }
private:
    std::array<MeshData, 3> passes_{};
};

class BinaryGreedyMesher final {
public:
    // The input is immutable and already padded by one voxel on each side.
    // Material lookup is direct-indexed by canonical uint16 BlockStateId.
    [[nodiscard]] static MeshResult build(
        const ChunkSnapshot18& snapshot,
        std::span<const BlockMaterial> materials);
};

} // namespace mineshaft
