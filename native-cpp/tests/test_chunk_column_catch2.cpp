#include <catch2/catch_test_macros.hpp>

#include "mineshaft/world/chunk_column.hpp"
#include "mineshaft/world/stable_hash.hpp"

#include <atomic>
#include <cstdint>
#include <thread>

using namespace mineshaft;
using namespace mineshaft::world;

TEST_CASE("Chunk columns own exactly 24 bounded palette sub-chunks", "[world][column]") {
    SubChunkPool pool;
    ChunkColumn column{{-7, 12}, pool};

    CHECK(column.position() == (ChunkPos{-7, 12}));
    CHECK(column.section_count() == 24U);
    REQUIRE(column.section(0U) != nullptr);
    REQUIRE(column.section(23U) != nullptr);
    CHECK(column.section(24U) == nullptr);

    for (std::uint8_t section_y = 0U; section_y < 24U; ++section_y) {
        const auto* section = column.section(section_y);
        REQUIRE(section != nullptr);
        CHECK(section->bits_per_entry() == 0U);
        CHECK(section->get(0U) == 0U);
    }
}

TEST_CASE("Generation stage commits are sequential and single-winner", "[world][generation]") {
    SubChunkPool pool;
    ChunkColumn column{{0, 0}, pool};
    const GenerationTicket ticket = column.generation_ticket();
    std::atomic<std::uint32_t> successes{};

    std::jthread first([&] {
        if (column.try_advance(ticket, GenerationStage::StructureStarts)) {
            successes.fetch_add(1U, std::memory_order_relaxed);
        }
    });
    std::jthread second([&] {
        if (column.try_advance(ticket, GenerationStage::StructureStarts)) {
            successes.fetch_add(1U, std::memory_order_relaxed);
        }
    });
    first.join();
    second.join();

    CHECK(successes.load(std::memory_order_relaxed) == 1U);
    CHECK(column.generation_ticket().completed_stage == GenerationStage::StructureStarts);
    CHECK_FALSE(column.try_advance(ticket, GenerationStage::StructureRefs));
    CHECK_FALSE(column.try_advance(column.generation_ticket(), GenerationStage::Features));
}

TEST_CASE("Generation invalidation makes outstanding stage tickets stale", "[world][generation]") {
    SubChunkPool pool;
    ChunkColumn column{{-1, -1}, pool};
    const GenerationTicket stale = column.generation_ticket();
    REQUIRE(column.try_advance(stale, GenerationStage::StructureStarts));
    REQUIRE(column.invalidate_generation());

    const GenerationTicket current = column.generation_ticket();
    CHECK(current.revision == stale.revision + 1U);
    CHECK(current.completed_stage == GenerationStage::Empty);
    CHECK_FALSE(column.try_advance(stale, GenerationStage::StructureStarts));
    CHECK(column.try_advance(current, GenerationStage::StructureStarts));
}
