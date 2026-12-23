#pragma once

#include "mineshaft/core/types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory_resource>

namespace mineshaft {

inline constexpr std::uint32_t kSubChunkEdge = 16U;
inline constexpr std::uint32_t kSubChunkVoxelCount = 16U * 16U * 16U;
inline constexpr std::size_t kSubChunkPalette4Bytes = 16U * sizeof(BlockStateId);
inline constexpr std::size_t kSubChunkIndices4Bytes = kSubChunkVoxelCount / 2U;
inline constexpr std::size_t kSubChunkPalette8Bytes = 256U * sizeof(BlockStateId);
inline constexpr std::size_t kSubChunkIndices8Bytes = kSubChunkVoxelCount;
inline constexpr std::size_t kSubChunkDirect16Bytes = kSubChunkVoxelCount * sizeof(BlockStateId);

[[nodiscard]] constexpr std::size_t align_up(std::size_t value, std::size_t alignment) noexcept {
    return (value + alignment - 1U) & ~(alignment - 1U);
}

class SubChunkPool final {
public:
    SubChunkPool() = default;
    SubChunkPool(const SubChunkPool&) = delete;
    SubChunkPool& operator=(const SubChunkPool&) = delete;

    [[nodiscard]] std::byte* allocate(std::size_t bytes);
    void deallocate(std::byte* ptr, std::size_t bytes) noexcept;

private:
    std::pmr::unsynchronized_pool_resource resource_{};
};

// Stable 64-byte native handle. Its payload lives in a 64-byte-aligned pool
// allocation sized to the active palette width; the handle owns that allocation.
class alignas(64) SubChunk final {
public:
    explicit SubChunk(SubChunkPool& pool, BlockStateId initial_state = 0U) noexcept;
    ~SubChunk();

    SubChunk(const SubChunk&) = delete;
    SubChunk& operator=(const SubChunk&) = delete;
    SubChunk(SubChunk&& other) noexcept;
    SubChunk& operator=(SubChunk&& other) noexcept;

    [[nodiscard]] BlockStateId get(std::uint32_t index) const noexcept;
    [[nodiscard]] bool set(std::uint32_t index, BlockStateId state);
    // Rebuilds the palette from live voxel values and selects the narrowest representation.
    // Returns true only when the storage representation changes. Run off the hot path.
    [[nodiscard]] bool compact();
    [[nodiscard]] std::uint8_t bits_per_entry() const noexcept { return bits_per_entry_; }
    [[nodiscard]] std::uint16_t palette_size() const noexcept { return palette_size_; }
    [[nodiscard]] std::uint32_t revision() const noexcept { return revision_; }
    [[nodiscard]] std::size_t payload_bytes() const noexcept { return payload_size_; }
    [[nodiscard]] std::size_t total_logical_bytes() const noexcept { return sizeof(SubChunk) + payload_size_; }
    [[nodiscard]] static constexpr std::uint32_t index_of(std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept {
        return x + 16U * (z + 16U * y);
    }

private:
    void release_payload() noexcept;
    void promote_to(std::uint8_t new_bits, std::uint32_t changed_index, BlockStateId new_state);
    [[nodiscard]] std::uint16_t palette_value(std::uint16_t palette_index) const noexcept;
    void set_palette_value(std::uint16_t palette_index, BlockStateId state) noexcept;
    [[nodiscard]] std::uint16_t packed_index(std::uint32_t index) const noexcept;
    void set_packed_index(std::uint32_t index, std::uint16_t value) noexcept;
    [[nodiscard]] std::size_t logical_payload_bytes(std::uint8_t bits) const noexcept;

    SubChunkPool* pool_{};                    // 8 bytes
    std::byte* payload_{};                    // 8 bytes, non-owning pool address
    std::uint32_t payload_size_{};            // 4 bytes, aligned allocation size
    std::uint16_t palette_size_{};            // 2 bytes
    BlockStateId uniform_state_{};            // 2 bytes, mode 0
    std::uint32_t revision_{};                // 4 bytes
    std::uint8_t bits_per_entry_{};           // 1 byte: 0, 4, 8, 16
    std::uint8_t flags_{};                    // 1 byte
    std::uint16_t reserved0_{};               // 2 bytes
    std::array<std::byte, 32> reserved_{};    // 32 bytes
};
static_assert(sizeof(SubChunk) == 64U);
static_assert(alignof(SubChunk) == 64U);
static_assert(kSubChunkPalette4Bytes + kSubChunkIndices4Bytes == 2080U);
static_assert(kSubChunkPalette8Bytes + kSubChunkIndices8Bytes == 4608U);
static_assert(kSubChunkDirect16Bytes == 8192U);

} // namespace mineshaft
