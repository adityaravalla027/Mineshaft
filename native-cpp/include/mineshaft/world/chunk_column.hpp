#pragma once

#include "mineshaft/core/types.hpp"
#include "mineshaft/world/coordinates.hpp"
#include "mineshaft/world/subchunk.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace mineshaft::world {

inline constexpr std::size_t kChunkColumnSectionCount = kSectionsPerColumn;
inline constexpr std::uint64_t kChunkColumnInitialRevision = 1U;
inline constexpr std::uint64_t kChunkColumnMaxRevision = (std::uint64_t{1U} << 56U) - 1U;

enum class GenerationStage : std::uint8_t {
    Empty = 0U,
    StructureStarts = 1U,
    StructureRefs = 2U,
    Biomes = 3U,
    Noise = 4U,
    Surface = 5U,
    Carvers = 6U,
    Features = 7U,
    InitializeLight = 8U,
    Light = 9U,
    Full = 10U,
};

struct GenerationTicket final {
    std::uint64_t revision{};
    GenerationStage completed_stage{GenerationStage::Empty};
};

// Owns exactly 24 palette-compressed sub-chunks for a Y=-64..319 column.
// The pool must outlive this object. SubChunkPool is intentionally
// unsynchronized: allocate/modify/destroy columns on its owning thread or use
// one pool per worker. Generation progress is independently atomic.
class ChunkColumn final {
public:
    static constexpr std::size_t kSectionCount = kChunkColumnSectionCount;

    explicit ChunkColumn(ChunkPos position, SubChunkPool& pool,
                         BlockStateId initial_state = 0U) noexcept;
    ~ChunkColumn() = default;

    ChunkColumn(const ChunkColumn&) = delete;
    ChunkColumn& operator=(const ChunkColumn&) = delete;
    ChunkColumn(ChunkColumn&&) = delete;
    ChunkColumn& operator=(ChunkColumn&&) = delete;

    [[nodiscard]] constexpr ChunkPos position() const noexcept { return position_; }
    [[nodiscard]] constexpr std::size_t section_count() const noexcept { return sections_.size(); }
    [[nodiscard]] SubChunk* section(std::uint8_t section_y) noexcept;
    [[nodiscard]] const SubChunk* section(std::uint8_t section_y) const noexcept;

    [[nodiscard]] GenerationTicket generation_ticket() const noexcept;
    [[nodiscard]] bool try_advance(GenerationTicket expected,
                                  GenerationStage next) noexcept;
    // Invalidates every outstanding ticket and resets progress to Empty.
    // Returns false only after the 56-bit revision space is exhausted.
    [[nodiscard]] bool invalidate_generation() noexcept;

private:
    template <std::size_t... Indices>
    ChunkColumn(ChunkPos position, SubChunkPool& pool, BlockStateId initial_state,
                std::index_sequence<Indices...>) noexcept;

    [[nodiscard]] static constexpr std::uint64_t pack_progress(
        std::uint64_t revision, GenerationStage stage) noexcept {
        return (revision << 8U) | static_cast<std::uint8_t>(stage);
    }

    [[nodiscard]] static constexpr std::uint64_t unpack_revision(std::uint64_t packed) noexcept {
        return packed >> 8U;
    }

    [[nodiscard]] static constexpr GenerationStage unpack_stage(std::uint64_t packed) noexcept {
        return static_cast<GenerationStage>(packed & 0xFFU);
    }

    ChunkPos position_{};
    std::array<SubChunk, kSectionCount> sections_;
    // [63:8] = generation revision; [7:0] = completed stage.
    std::atomic<std::uint64_t> progress_{pack_progress(kChunkColumnInitialRevision, GenerationStage::Empty)};
};

static_assert(static_cast<std::uint8_t>(GenerationStage::Empty) == 0U);
static_assert(static_cast<std::uint8_t>(GenerationStage::Full) == 10U);
static_assert(kChunkColumnSectionCount == 24U);

} // namespace mineshaft::world
