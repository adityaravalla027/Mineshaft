#include "mineshaft/world/chunk_column.hpp"

#include <utility>

namespace mineshaft::world {

template <std::size_t... Indices>
ChunkColumn::ChunkColumn(ChunkPos position, SubChunkPool& pool,
                         BlockStateId initial_state,
                         std::index_sequence<Indices...>) noexcept
    : position_(position),
      sections_{((void)Indices, SubChunk{pool, initial_state})...},
      progress_(pack_progress(kChunkColumnInitialRevision, GenerationStage::Empty)) {}

ChunkColumn::ChunkColumn(ChunkPos position, SubChunkPool& pool,
                         BlockStateId initial_state) noexcept
    : ChunkColumn(position, pool, initial_state,
                  std::make_index_sequence<kSectionCount>{}) {}

SubChunk* ChunkColumn::section(std::uint8_t section_y) noexcept {
    return section_y < sections_.size() ? &sections_[section_y] : nullptr;
}

const SubChunk* ChunkColumn::section(std::uint8_t section_y) const noexcept {
    return section_y < sections_.size() ? &sections_[section_y] : nullptr;
}

GenerationTicket ChunkColumn::generation_ticket() const noexcept {
    const std::uint64_t packed = progress_.load(std::memory_order_acquire);
    return {unpack_revision(packed), unpack_stage(packed)};
}

bool ChunkColumn::try_advance(GenerationTicket expected, GenerationStage next) noexcept {
    const auto expected_value = static_cast<std::uint8_t>(expected.completed_stage);
    const auto next_value = static_cast<std::uint8_t>(next);
    if (expected.revision == 0U || expected.revision > kChunkColumnMaxRevision
        || expected_value >= static_cast<std::uint8_t>(GenerationStage::Full)
        || next_value != static_cast<std::uint8_t>(expected_value + 1U)) {
        return false;
    }

    std::uint64_t packed = pack_progress(expected.revision, expected.completed_stage);
    return progress_.compare_exchange_strong(
        packed,
        pack_progress(expected.revision, next),
        std::memory_order_acq_rel,
        std::memory_order_acquire);
}

bool ChunkColumn::invalidate_generation() noexcept {
    std::uint64_t current = progress_.load(std::memory_order_acquire);
    for (;;) {
        const std::uint64_t revision = unpack_revision(current);
        if (revision >= kChunkColumnMaxRevision) {
            return false;
        }
        const std::uint64_t replacement = pack_progress(revision + 1U, GenerationStage::Empty);
        if (progress_.compare_exchange_weak(
                current, replacement,
                std::memory_order_acq_rel,
                std::memory_order_acquire)) {
            return true;
        }
    }
}

} // namespace mineshaft::world
