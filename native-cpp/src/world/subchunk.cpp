#include "mineshaft/world/subchunk.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace mineshaft {

std::byte* SubChunkPool::allocate(std::size_t bytes) {
    if (bytes == 0U) return nullptr;
    return static_cast<std::byte*>(resource_.allocate(bytes, 64U));
}

void SubChunkPool::deallocate(std::byte* ptr, std::size_t bytes) noexcept {
    if (ptr != nullptr && bytes != 0U) resource_.deallocate(ptr, bytes, 64U);
}

SubChunk::SubChunk(SubChunkPool& pool, BlockStateId initial_state) noexcept
    : pool_(&pool), palette_size_(1U), uniform_state_(initial_state) {}

SubChunk::~SubChunk() { release_payload(); }

SubChunk::SubChunk(SubChunk&& other) noexcept
    : pool_(std::exchange(other.pool_, nullptr)),
      payload_(std::exchange(other.payload_, nullptr)),
      payload_size_(std::exchange(other.payload_size_, 0U)),
      palette_size_(std::exchange(other.palette_size_, 0U)),
      uniform_state_(other.uniform_state_),
      revision_(other.revision_),
      bits_per_entry_(std::exchange(other.bits_per_entry_, 0U)),
      flags_(other.flags_) {}

SubChunk& SubChunk::operator=(SubChunk&& other) noexcept {
    if (this == &other) return *this;
    release_payload();
    pool_ = std::exchange(other.pool_, nullptr);
    payload_ = std::exchange(other.payload_, nullptr);
    payload_size_ = std::exchange(other.payload_size_, 0U);
    palette_size_ = std::exchange(other.palette_size_, 0U);
    uniform_state_ = other.uniform_state_;
    revision_ = other.revision_;
    bits_per_entry_ = std::exchange(other.bits_per_entry_, 0U);
    flags_ = other.flags_;
    return *this;
}

void SubChunk::release_payload() noexcept {
    if (pool_ != nullptr && payload_ != nullptr) pool_->deallocate(payload_, payload_size_);
    payload_ = nullptr;
    payload_size_ = 0U;
}

std::size_t SubChunk::logical_payload_bytes(std::uint8_t bits) const noexcept {
    switch (bits) {
    case 0U: return 0U;
    case 4U: return kSubChunkPalette4Bytes + kSubChunkIndices4Bytes;
    case 8U: return kSubChunkPalette8Bytes + kSubChunkIndices8Bytes;
    case 16U: return kSubChunkDirect16Bytes;
    default: return 0U;
    }
}

std::uint16_t SubChunk::palette_value(std::uint16_t palette_index) const noexcept {
    BlockStateId value{};
    const auto offset = static_cast<std::size_t>(palette_index) * sizeof(BlockStateId);
    std::memcpy(&value, payload_ + offset, sizeof(value));
    return value;
}

void SubChunk::set_palette_value(std::uint16_t palette_index, BlockStateId state) noexcept {
    const auto offset = static_cast<std::size_t>(palette_index) * sizeof(BlockStateId);
    std::memcpy(payload_ + offset, &state, sizeof(state));
}

std::uint16_t SubChunk::packed_index(std::uint32_t index) const noexcept {
    const std::size_t data_offset = bits_per_entry_ == 4U ? kSubChunkPalette4Bytes : kSubChunkPalette8Bytes;
    const std::uint32_t bit_offset = index * static_cast<std::uint32_t>(bits_per_entry_);
    const std::size_t byte_offset = data_offset + static_cast<std::size_t>(bit_offset / 8U);
    const auto shift = static_cast<unsigned int>(bit_offset % 8U);
    std::uint16_t value{};
    if (bits_per_entry_ == 4U) {
        value = static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(payload_[byte_offset]) >> shift) & 0x0FU;
    } else {
        value = std::to_integer<std::uint8_t>(payload_[byte_offset]);
    }
    return value;
}

void SubChunk::set_packed_index(std::uint32_t index, std::uint16_t value) noexcept {
    const std::size_t data_offset = bits_per_entry_ == 4U ? kSubChunkPalette4Bytes : kSubChunkPalette8Bytes;
    const std::uint32_t bit_offset = index * static_cast<std::uint32_t>(bits_per_entry_);
    const std::size_t byte_offset = data_offset + static_cast<std::size_t>(bit_offset / 8U);
    const auto shift = static_cast<unsigned int>(bit_offset % 8U);
    if (bits_per_entry_ == 4U) {
        auto byte = std::to_integer<std::uint8_t>(payload_[byte_offset]);
        const auto mask = static_cast<std::uint8_t>(0x0FU << shift);
        byte = static_cast<std::uint8_t>((byte & static_cast<std::uint8_t>(~mask)) |
            static_cast<std::uint8_t>((value & 0x0FU) << shift));
        payload_[byte_offset] = static_cast<std::byte>(byte);
    } else {
        payload_[byte_offset] = static_cast<std::byte>(static_cast<std::uint8_t>(value));
    }
}

BlockStateId SubChunk::get(std::uint32_t index) const noexcept {
    if (index >= kSubChunkVoxelCount) return 0U;
    if (bits_per_entry_ == 0U) return uniform_state_;
    if (bits_per_entry_ == 16U) {
        BlockStateId value{};
        const auto offset = static_cast<std::size_t>(index) * sizeof(BlockStateId);
        std::memcpy(&value, payload_ + offset, sizeof(value));
        return value;
    }
    return palette_value(packed_index(index));
}

void SubChunk::promote_to(std::uint8_t new_bits, std::uint32_t changed_index, BlockStateId new_state) {
    std::array<BlockStateId, kSubChunkVoxelCount> values{};
    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) values[i] = get(i);
    values[changed_index] = new_state;

    if (new_bits == 16U) {
        const auto bytes = align_up(kSubChunkDirect16Bytes, 64U);
        auto* next = pool_->allocate(bytes);
        std::memset(next, 0, bytes);
        for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
            std::memcpy(next + static_cast<std::size_t>(i) * sizeof(BlockStateId), &values[i], sizeof(BlockStateId));
        }
        release_payload();
        payload_ = next;
        payload_size_ = static_cast<std::uint32_t>(bytes);
        palette_size_ = 0U;
        bits_per_entry_ = 16U;
        ++revision_;
        return;
    }

    const std::uint16_t capacity = new_bits == 4U ? 16U : 256U;
    std::array<BlockStateId, 256> next_palette{};
    std::uint16_t next_palette_size = 0U;
    std::array<std::uint16_t, kSubChunkVoxelCount> indices{};

    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
        const BlockStateId state = values[i];
        std::uint16_t palette_index = 0U;
        while (palette_index < next_palette_size && next_palette[palette_index] != state) ++palette_index;
        if (palette_index == next_palette_size) {
            if (next_palette_size >= capacity) {
                promote_to(16U, changed_index, new_state);
                return;
            }
            next_palette[next_palette_size++] = state;
        }
        indices[i] = palette_index;
    }

    const std::size_t logical = (new_bits == 4U)
        ? (kSubChunkPalette4Bytes + kSubChunkIndices4Bytes)
        : (kSubChunkPalette8Bytes + kSubChunkIndices8Bytes);
    const std::size_t bytes = align_up(logical, 64U);
    auto* next = pool_->allocate(bytes);
    std::memset(next, 0, bytes);
    for (std::uint16_t i = 0U; i < next_palette_size; ++i) {
        std::memcpy(next + static_cast<std::size_t>(i) * sizeof(BlockStateId), &next_palette[i], sizeof(BlockStateId));
    }

    const std::size_t data_offset = new_bits == 4U ? kSubChunkPalette4Bytes : kSubChunkPalette8Bytes;
    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
        const std::uint32_t bit_offset = i * static_cast<std::uint32_t>(new_bits);
        const std::size_t byte_offset = data_offset + static_cast<std::size_t>(bit_offset / 8U);
        const auto shift = static_cast<unsigned int>(bit_offset % 8U);
        auto byte = std::to_integer<std::uint8_t>(next[byte_offset]);
        byte = static_cast<std::uint8_t>(byte | static_cast<std::uint8_t>(indices[i] << shift));
        next[byte_offset] = static_cast<std::byte>(byte);
    }

    release_payload();
    payload_ = next;
    payload_size_ = static_cast<std::uint32_t>(bytes);
    palette_size_ = next_palette_size;
    bits_per_entry_ = new_bits;
    ++revision_;
}

bool SubChunk::compact() {
    if (pool_ == nullptr || bits_per_entry_ == 0U) {
        return false;
    }

    std::array<BlockStateId, 256> next_palette{};
    std::array<std::uint16_t, kSubChunkVoxelCount> indices{};
    std::uint16_t next_palette_size = 0U;

    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
        const BlockStateId state = get(i);
        std::uint16_t palette_index = 0U;
        while (palette_index < next_palette_size && next_palette[palette_index] != state) {
            ++palette_index;
        }
        if (palette_index == next_palette_size) {
            if (next_palette_size == next_palette.size()) {
                // More than 256 live states cannot be palette encoded.
                return false;
            }
            next_palette[next_palette_size++] = state;
        }
        indices[i] = palette_index;
    }

    if (next_palette_size == 1U) {
        const BlockStateId uniform = next_palette[0U];
        release_payload();
        uniform_state_ = uniform;
        palette_size_ = 1U;
        bits_per_entry_ = 0U;
        ++revision_;
        return true;
    }

    const std::uint8_t next_bits = next_palette_size <= 16U ? 4U : 8U;
    if (bits_per_entry_ == next_bits && palette_size_ == next_palette_size) {
        return false;
    }

    const std::size_t logical_bytes = next_bits == 4U
        ? kSubChunkPalette4Bytes + kSubChunkIndices4Bytes
        : kSubChunkPalette8Bytes + kSubChunkIndices8Bytes;
    const std::size_t allocation_bytes = align_up(logical_bytes, 64U);
    auto* next_payload = pool_->allocate(allocation_bytes);
    std::memset(next_payload, 0, allocation_bytes);

    for (std::uint16_t i = 0U; i < next_palette_size; ++i) {
        const std::size_t offset = static_cast<std::size_t>(i) * sizeof(BlockStateId);
        std::memcpy(next_payload + offset, &next_palette[i], sizeof(BlockStateId));
    }

    const std::size_t data_offset = next_bits == 4U
        ? kSubChunkPalette4Bytes
        : kSubChunkPalette8Bytes;
    for (std::uint32_t i = 0U; i < kSubChunkVoxelCount; ++i) {
        if (next_bits == 4U) {
            const std::uint32_t bit_offset = i * 4U;
            const std::size_t byte_offset = data_offset + static_cast<std::size_t>(bit_offset / 8U);
            const auto shift = static_cast<unsigned int>(bit_offset % 8U);
            const auto existing = std::to_integer<std::uint8_t>(next_payload[byte_offset]);
            next_payload[byte_offset] = static_cast<std::byte>(
                existing | static_cast<std::uint8_t>(indices[i] << shift));
        } else {
            next_payload[data_offset + static_cast<std::size_t>(i)] =
                static_cast<std::byte>(static_cast<std::uint8_t>(indices[i]));
        }
    }

    release_payload();
    payload_ = next_payload;
    payload_size_ = static_cast<std::uint32_t>(allocation_bytes);
    palette_size_ = next_palette_size;
    uniform_state_ = next_palette[0U];
    bits_per_entry_ = next_bits;
    ++revision_;
    return true;
}

bool SubChunk::set(std::uint32_t index, BlockStateId state) {
    if (pool_ == nullptr || index >= kSubChunkVoxelCount) return false;
    if (get(index) == state) return false;

    if (bits_per_entry_ == 0U) {
        promote_to(4U, index, state);
        return true;
    }
    if (bits_per_entry_ == 16U) {
        std::memcpy(payload_ + static_cast<std::size_t>(index) * sizeof(BlockStateId), &state, sizeof(state));
        ++revision_;
        return true;
    }

    std::uint16_t palette_index = 0U;
    while (palette_index < palette_size_ && palette_value(palette_index) != state) ++palette_index;
    if (palette_index < palette_size_) {
        set_packed_index(index, palette_index);
        ++revision_;
        return true;
    }

    const std::uint16_t capacity = bits_per_entry_ == 4U ? 16U : 256U;
    if (palette_size_ < capacity) {
        set_palette_value(palette_size_, state);
        palette_index = palette_size_++;
        set_packed_index(index, palette_index);
        ++revision_;
        return true;
    }

    promote_to(bits_per_entry_ == 4U ? 8U : 16U, index, state);
    return true;
}

} // namespace mineshaft
