#include "mineshaft/world/stable_hash.hpp"

#include <cstddef>
#include <cstdint>

namespace mineshaft::world {
namespace {

inline constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
inline constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

[[nodiscard]] constexpr std::uint64_t add_byte(std::uint64_t hash, std::uint8_t value) noexcept {
    return (hash ^ value) * kFnvPrime;
}

[[nodiscard]] constexpr std::uint64_t add_u16(std::uint64_t hash, std::uint16_t value) noexcept {
    hash = add_byte(hash, static_cast<std::uint8_t>(value & 0xFFU));
    return add_byte(hash, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

[[nodiscard]] constexpr std::uint64_t add_u32(std::uint64_t hash, std::uint32_t value) noexcept {
    for (unsigned int shift = 0U; shift < 32U; shift += 8U) {
        hash = add_byte(hash, static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
    return hash;
}

[[nodiscard]] constexpr std::uint64_t add_u64(std::uint64_t hash, std::uint64_t value) noexcept {
    for (unsigned int shift = 0U; shift < 64U; shift += 8U) {
        hash = add_byte(hash, static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
    return hash;
}

} // namespace

std::uint64_t hash_column_state(const ChunkColumn& column, DimensionId dimension) noexcept {
    std::uint64_t hash = kFnvOffsetBasis;
    // Domain tag: ASCII "MSHCOL" plus format version, hashed as explicit bytes.
    hash = add_byte(hash, static_cast<std::uint8_t>('M'));
    hash = add_byte(hash, static_cast<std::uint8_t>('S'));
    hash = add_byte(hash, static_cast<std::uint8_t>('H'));
    hash = add_byte(hash, static_cast<std::uint8_t>('C'));
    hash = add_byte(hash, static_cast<std::uint8_t>('O'));
    hash = add_byte(hash, static_cast<std::uint8_t>('L'));
    hash = add_u32(hash, kColumnStateHashVersion);
    hash = add_u16(hash, dimension);
    const ChunkPos position = column.position();
    hash = add_u64(hash, static_cast<std::uint64_t>(position.x));
    hash = add_u64(hash, static_cast<std::uint64_t>(position.z));
    hash = add_u32(hash, kChunkColumnSectionCount);

    // Canonical order: section 0..23, then each section's existing x-z-y linear index.
    for (std::uint8_t section_y = 0U; section_y < kChunkColumnSectionCount; ++section_y) {
        const auto* section = column.section(section_y);
        if (section == nullptr) {
            // The fixed 24-section column contract makes this unreachable. Keep
            // a deterministic sentinel should a future sparse-column type differ.
            return add_byte(hash, 0xFFU);
        }
        hash = add_byte(hash, section_y);
        for (std::uint32_t index = 0U; index < kSubChunkVoxelCount; ++index) {
            hash = add_u16(hash, section->get(index));
        }
    }
    return hash;
}

} // namespace mineshaft::world
