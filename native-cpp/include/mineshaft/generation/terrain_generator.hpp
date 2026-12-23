#pragma once

#include "mineshaft/core/types.hpp"
#include "mineshaft/world/chunk_column.hpp"

#include <cstdint>

namespace mineshaft::generation {

inline constexpr std::uint32_t kTerrainNoiseVersion = 1U;
inline constexpr std::int32_t kNoiseQ15Scale = 32'768;

// Prototype registry IDs are stable for this generator milestone. They will
// be replaced by runtime registry handles without changing terrain sampling.
enum class TerrainBlockId : BlockStateId {
    Air = 0U,
    Stone = 1U,
    Dirt = 2U,
    Grass = 3U,
    Sand = 4U,
    Snow = 5U,
    Sandstone = 6U,
    Water = 7U,
};

enum class BiomeId : std::uint8_t {
    Plains = 0U,
    Forest = 1U,
    Desert = 2U,
    Taiga = 3U,
    SnowyTaiga = 4U,
    Swamp = 5U,
    Mountains = 6U,
    Ocean = 7U,
};

// All noise fields are signed Q1.15 integers in [-32768, 32767]. This avoids
// architecture-dependent float accumulation in the initial terrain sampler.
struct TerrainNoiseFields final {
    std::int16_t continentalness{};
    std::int16_t erosion{};
    std::int16_t peaks_valleys{};
    std::int16_t temperature{};
    std::int16_t humidity{};
    std::int16_t weirdness{};
};

struct TerrainSample final {
    std::int16_t surface_y{};
    BiomeId biome{BiomeId::Plains};
    TerrainNoiseFields fields{};
};

struct TerrainGenerationStats final {
    std::uint32_t solid_blocks_written{};
    std::uint32_t surface_blocks_written{};
    std::uint32_t water_blocks_written{};
    [[nodiscard]] constexpr std::uint32_t total_blocks_written() const noexcept {
        return solid_blocks_written + surface_blocks_written + water_blocks_written;
    }
};

enum class TerrainGenerationError : std::uint8_t {
    None = 0U,
    WrongGenerationStage = 1U,
    UnrepresentableChunkCoordinate = 2U,
    StaleGenerationTicket = 3U,
};

struct TerrainGenerationResult final {
    TerrainGenerationError error{TerrainGenerationError::None};
    TerrainGenerationStats stats{};
    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return error == TerrainGenerationError::None;
    }
};

struct TerrainGeneratorConfig final {
    std::int16_t sea_level{63};
};

// Deterministic, integer-only base terrain sampler. This is the portable
// bootstrap implementation behind the future FastNoise2 graph adapter.
// Generator version, field domains, scales and interpolation are persistent
// world-format decisions and must be versioned before changing them.
class TerrainGenerator final {
public:
    explicit TerrainGenerator(std::uint64_t world_seed,
                              DimensionId dimension = DimensionId{0U},
                              TerrainGeneratorConfig config = {}) noexcept;

    [[nodiscard]] TerrainSample sample(std::int64_t world_x,
                                       std::int64_t world_z) const noexcept;

    // Requires exclusive single-writer ownership of the target column and its
    // SubChunkPool. The current worker scheduler must prevent invalidation or
    // other voxel writes until this call returns. The method is idempotent if
    // a failed allocation is retried while the ticket remains current.
    // Success advances the column generation ticket Biomes -> Noise.
    [[nodiscard]] TerrainGenerationResult generate_noise(
        world::ChunkColumn& column) const;

    // Requires the Noise stage and the same exclusive-writer guarantee.
    // Applies biome top/filler blocks and fills ocean water up to sea_level.
    // Success advances Noise -> Surface.
    [[nodiscard]] TerrainGenerationResult apply_surface_rules(
        world::ChunkColumn& column) const;

    [[nodiscard]] constexpr std::int16_t sea_level() const noexcept {
        return config_.sea_level;
    }
    [[nodiscard]] constexpr std::uint32_t noise_version() const noexcept {
        return kTerrainNoiseVersion;
    }

private:
    enum class NoiseDomain : std::uint64_t {
        Continentalness = 0x434F4E54494E454EULL,
        Erosion = 0x45524F53494F4E00ULL,
        PeaksValleys = 0x5045414B5356414CULL,
        Temperature = 0x54454D5045524154ULL,
        Humidity = 0x48554D4944495459ULL,
        Weirdness = 0x57454952444E4553ULL,
    };

    [[nodiscard]] std::int16_t sample_field(NoiseDomain domain,
                                            std::int64_t world_x,
                                            std::int64_t world_z,
                                            std::int32_t base_scale) const noexcept;
    [[nodiscard]] std::int32_t sample_value_noise(std::uint64_t field_seed,
                                                  std::int64_t world_x,
                                                  std::int64_t world_z,
                                                  std::int32_t scale) const noexcept;
    [[nodiscard]] std::uint64_t field_seed(NoiseDomain domain) const noexcept;
    [[nodiscard]] static BiomeId classify_biome(const TerrainNoiseFields& fields) noexcept;
    [[nodiscard]] static std::int16_t calculate_surface_y(
        const TerrainNoiseFields& fields, std::int16_t sea_level) noexcept;

    std::uint64_t world_seed_{};
    DimensionId dimension_{};
    TerrainGeneratorConfig config_{};
};

} // namespace mineshaft::generation
