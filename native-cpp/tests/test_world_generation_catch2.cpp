#include <catch2/catch_test_macros.hpp>

#include "mineshaft/generation/terrain_generator.hpp"
#include "mineshaft/world/stable_hash.hpp"

#include <array>
#include <cstdint>

using namespace mineshaft;
using namespace mineshaft::generation;
using namespace mineshaft::world;

namespace {
void advance_to_biomes(ChunkColumn& column) {
    constexpr std::array stages{GenerationStage::StructureStarts,
                                GenerationStage::StructureRefs,
                                GenerationStage::Biomes};
    for (const auto next : stages) {
        const auto ticket = column.generation_ticket();
        REQUIRE(column.try_advance(ticket, next));
    }
}

BlockStateId read_local_block(const ChunkColumn& column,
                              std::uint32_t x,
                              std::uint32_t z,
                              std::int32_t world_y) {
    const auto offset = static_cast<std::uint32_t>(world_y - kWorldMinY);
    const auto section_y = static_cast<std::uint8_t>(offset / 16U);
    const auto local_y = offset % 16U;
    const auto* section = column.section(section_y);
    if (section == nullptr) return 0U;
    return section->get(SubChunk::index_of(x, local_y, z));
}
} // namespace

TEST_CASE("Fixed-point terrain sampling is deterministic and has a pinned version-1 vector", "[worldgen][noise]") {
    const TerrainGenerator a{0x4D494E4553484146ULL, DimensionId{0U}};
    const TerrainGenerator b{0x4D494E4553484146ULL, DimensionId{0U}};
    const TerrainGenerator other_dimension{0x4D494E4553484146ULL, DimensionId{1U}};
    const auto first = a.sample(-12345, 9876);
    const auto second = b.sample(-12345, 9876);
    const auto other = other_dimension.sample(-12345, 9876);

    CHECK(a.noise_version() == 1U);
    CHECK(first.surface_y == 43);
    CHECK(first.biome == BiomeId::Ocean);
    CHECK(first.fields.continentalness == -15906);
    CHECK(first.fields.erosion == -12608);
    CHECK(first.fields.peaks_valleys == -3382);
    CHECK(first.fields.temperature == -11022);
    CHECK(first.fields.humidity == -5930);
    CHECK(first.fields.weirdness == 9545);
    CHECK(first.surface_y == second.surface_y);
    CHECK(first.biome == second.biome);
    CHECK(first.fields.continentalness == second.fields.continentalness);
    CHECK(first.fields.erosion == second.fields.erosion);
    CHECK(first.fields.peaks_valleys == second.fields.peaks_valleys);
    CHECK(first.fields.temperature == second.fields.temperature);
    CHECK(first.fields.humidity == second.fields.humidity);
    CHECK(first.fields.weirdness == second.fields.weirdness);
    const bool dimension_changes_sample = first.biome != other.biome ||
        first.fields.continentalness != other.fields.continentalness ||
        first.fields.weirdness != other.fields.weirdness;
    const bool first_sample_in_world = first.surface_y >= kWorldMinY && first.surface_y <= kWorldMaxY;
    CHECK(dimension_changes_sample);
    CHECK(first_sample_in_world);
}

TEST_CASE("Terrain sampler handles signed 64-bit world coordinates", "[worldgen][coordinates]") {
    const TerrainGenerator generator{1234U};
    const auto minimum = generator.sample(INT64_MIN, INT64_MIN);
    const auto maximum = generator.sample(INT64_MAX, INT64_MAX);
    const bool minimum_in_world = minimum.surface_y >= kWorldMinY && minimum.surface_y <= kWorldMaxY;
    const bool maximum_in_world = maximum.surface_y >= kWorldMinY && maximum.surface_y <= kWorldMaxY;
    const bool endpoints_differ = minimum.fields.continentalness != maximum.fields.continentalness ||
        minimum.fields.weirdness != maximum.fields.weirdness || minimum.surface_y != maximum.surface_y;
    CHECK(minimum_in_world);
    CHECK(maximum_in_world);
    CHECK(endpoints_differ);
}

TEST_CASE("Noise and surface stages write a deterministic chunk column", "[worldgen][column]") {
    SubChunkPool pool;
    ChunkColumn column{{-7, 12}, pool};
    const TerrainGenerator generator{0x123456789ABCDEF0ULL, DimensionId{0U},
                                     TerrainGeneratorConfig{319}};
    CHECK(generator.generate_noise(column).error == TerrainGenerationError::WrongGenerationStage);
    advance_to_biomes(column);

    const auto sample = generator.sample((-7 * 16) + 3, (12 * 16) + 5);
    const auto noise = generator.generate_noise(column);
    REQUIRE(static_cast<bool>(noise));
    CHECK(column.generation_ticket().completed_stage == GenerationStage::Noise);
    CHECK(noise.stats.solid_blocks_written > 0U);
    CHECK(read_local_block(column, 3U, 5U, sample.surface_y)
          == static_cast<BlockStateId>(TerrainBlockId::Stone));
    CHECK(read_local_block(column, 3U, 5U, sample.surface_y + 1)
          == static_cast<BlockStateId>(TerrainBlockId::Air));

    const auto surface = generator.apply_surface_rules(column);
    REQUIRE(static_cast<bool>(surface));
    CHECK(column.generation_ticket().completed_stage == GenerationStage::Surface);
    CHECK(surface.stats.surface_blocks_written >= 256U);
    CHECK(surface.stats.water_blocks_written > 0U);
    CHECK(read_local_block(column, 3U, 5U, sample.surface_y + 1)
          == static_cast<BlockStateId>(TerrainBlockId::Water));
    CHECK(read_local_block(column, 3U, 5U, 319)
          == static_cast<BlockStateId>(TerrainBlockId::Water));
    CHECK(hash_column_state(column, DimensionId{0U}) == 0x4E8831B6C8D8D522ULL);
    CHECK(generator.apply_surface_rules(column).error == TerrainGenerationError::WrongGenerationStage);
}

TEST_CASE("Terrain generation rejects unrepresentable chunk extents", "[worldgen][bounds]") {
    SubChunkPool pool;
    ChunkColumn column{{INT64_MAX, 0}, pool};
    const TerrainGenerator generator{42U};
    advance_to_biomes(column);
    CHECK(generator.generate_noise(column).error ==
          TerrainGenerationError::UnrepresentableChunkCoordinate);
    CHECK(column.generation_ticket().completed_stage == GenerationStage::Biomes);
}
