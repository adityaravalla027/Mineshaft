#include "mineshaft/generation/terrain_generator.hpp"

#include "mineshaft/generation/seed.hpp"
#include "mineshaft/world/coordinates.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <limits>

namespace mineshaft::generation {
namespace {
constexpr std::int64_t kQ16One = 65'536;
constexpr std::array<std::int32_t, 5> kOctaveWeights{16, 8, 4, 2, 1};

[[nodiscard]] constexpr std::int64_t floor_div(std::int64_t value,
                                                std::int64_t divisor) noexcept {
    const std::int64_t quotient = value / divisor;
    const std::int64_t remainder = value % divisor;
    return remainder < 0 ? quotient - 1 : quotient;
}

[[nodiscard]] constexpr std::int64_t floor_mod(std::int64_t value,
                                                std::int64_t divisor) noexcept {
    const std::int64_t remainder = value % divisor;
    return remainder < 0 ? remainder + divisor : remainder;
}

[[nodiscard]] constexpr std::int64_t mul_q16(std::int64_t lhs,
                                              std::int64_t rhs) noexcept {
    return (lhs * rhs + (kQ16One / 2)) / kQ16One;
}

[[nodiscard]] constexpr std::int64_t quintic_fade_q16(std::int64_t t) noexcept {
    const std::int64_t t2 = mul_q16(t, t);
    const std::int64_t t3 = mul_q16(t2, t);
    const std::int64_t inner = (6 * t2) - (15 * t) + (10 * kQ16One);
    return mul_q16(t3, inner);
}

[[nodiscard]] constexpr std::int32_t lerp_q15(std::int32_t a,
                                               std::int32_t b,
                                               std::int64_t t_q16) noexcept {
    const std::int64_t delta = static_cast<std::int64_t>(b) - a;
    return static_cast<std::int32_t>(static_cast<std::int64_t>(a)
        + ((delta * t_q16) / kQ16One));
}

[[nodiscard]] std::uint64_t lattice_hash(std::uint64_t seed,
                                         std::int64_t x,
                                         std::int64_t z) noexcept {
    const std::uint64_t x_bits = static_cast<std::uint64_t>(x);
    const std::uint64_t z_bits = static_cast<std::uint64_t>(z);
    const std::uint64_t mixed_x = splitmix64(x_bits ^ 0xA0761D6478BD642FULL);
    const std::uint64_t mixed_z = std::rotl(
        splitmix64(z_bits ^ 0xE7037ED1A0B428DBULL), 29);
    return splitmix64(seed ^ mixed_x ^ mixed_z);
}

[[nodiscard]] constexpr std::int32_t hash_to_q15(std::uint64_t hash) noexcept {
    return static_cast<std::int32_t>(hash & 0xFFFFU) - 32'768;
}

[[nodiscard]] bool chunk_world_origin(std::int64_t chunk,
                                      std::int64_t& origin) noexcept {
    constexpr std::int64_t kChunkEdge = 16;
    constexpr std::int64_t kMinChunk = std::numeric_limits<std::int64_t>::min() / kChunkEdge;
    constexpr std::int64_t kMaxChunk = (std::numeric_limits<std::int64_t>::max() - 15) / kChunkEdge;
    if (chunk < kMinChunk || chunk > kMaxChunk) return false;
    origin = chunk * kChunkEdge;
    return true;
}

[[nodiscard]] bool write_column_block(world::ChunkColumn& column,
                                      std::uint32_t local_x,
                                      std::uint32_t local_z,
                                      std::int32_t world_y,
                                      BlockStateId state) {
    const auto offset = static_cast<std::uint32_t>(world_y - world::kWorldMinY);
    const auto section_y = static_cast<std::uint8_t>(offset / 16U);
    const auto local_y = offset % 16U;
    auto* section = column.section(section_y);
    if (section == nullptr) return false;
    const auto index = SubChunk::index_of(local_x, local_y, local_z);
    const BlockStateId current = section->get(index);
    if (current == state) return false;
    return section->set(index, state);
}

} // namespace

TerrainGenerator::TerrainGenerator(std::uint64_t world_seed,
                                   DimensionId dimension,
                                   TerrainGeneratorConfig config) noexcept
    : world_seed_(world_seed), dimension_(dimension), config_(config) {
    config_.sea_level = std::clamp<std::int16_t>(
        config_.sea_level,
        static_cast<std::int16_t>(world::kWorldMinY),
        static_cast<std::int16_t>(world::kWorldMaxY));
}

std::uint64_t TerrainGenerator::field_seed(NoiseDomain domain) const noexcept {
    const auto dimension_salt = static_cast<std::uint64_t>(dimension_) << 48U;
    return splitmix64(world_seed_ ^ dimension_salt ^ static_cast<std::uint64_t>(domain));
}

std::int32_t TerrainGenerator::sample_value_noise(std::uint64_t seed,
                                                   std::int64_t world_x,
                                                   std::int64_t world_z,
                                                   std::int32_t scale) const noexcept {
    const std::int64_t divisor = scale;
    const std::int64_t lattice_x = floor_div(world_x, divisor);
    const std::int64_t lattice_z = floor_div(world_z, divisor);
    const std::int64_t fraction_x = floor_mod(world_x, divisor);
    const std::int64_t fraction_z = floor_mod(world_z, divisor);
    const auto tx = quintic_fade_q16((fraction_x * kQ16One) / divisor);
    const auto tz = quintic_fade_q16((fraction_z * kQ16One) / divisor);

    const std::int32_t v00 = hash_to_q15(lattice_hash(seed, lattice_x, lattice_z));
    const std::int32_t v10 = hash_to_q15(lattice_hash(seed, lattice_x + 1, lattice_z));
    const std::int32_t v01 = hash_to_q15(lattice_hash(seed, lattice_x, lattice_z + 1));
    const std::int32_t v11 = hash_to_q15(lattice_hash(seed, lattice_x + 1, lattice_z + 1));
    const std::int32_t north = lerp_q15(v00, v10, tx);
    const std::int32_t south = lerp_q15(v01, v11, tx);
    return lerp_q15(north, south, tz);
}

std::int16_t TerrainGenerator::sample_field(NoiseDomain domain,
                                             std::int64_t world_x,
                                             std::int64_t world_z,
                                             std::int32_t base_scale) const noexcept {
    const std::uint64_t seed = field_seed(domain);
    std::int64_t weighted_sum = 0;
    for (std::size_t octave = 0U; octave < kOctaveWeights.size(); ++octave) {
        const auto scale = base_scale >> static_cast<std::int32_t>(octave);
        const auto noise = sample_value_noise(seed, world_x, world_z, scale);
        weighted_sum += static_cast<std::int64_t>(noise) * kOctaveWeights[octave];
    }
    const auto normalized = weighted_sum / 31;
    return static_cast<std::int16_t>(std::clamp<std::int64_t>(normalized, -32'768, 32'767));
}

BiomeId TerrainGenerator::classify_biome(const TerrainNoiseFields& fields) noexcept {
    const auto continentalness = static_cast<std::int32_t>(fields.continentalness);
    const auto erosion = static_cast<std::int32_t>(fields.erosion);
    const auto peaks = static_cast<std::int32_t>(fields.peaks_valleys);
    const auto temperature = static_cast<std::int32_t>(fields.temperature);
    const auto humidity = static_cast<std::int32_t>(fields.humidity);

    if (continentalness < -11'000) return BiomeId::Ocean;
    if (peaks > 17'000 && erosion < -5'000) return BiomeId::Mountains;
    if (temperature < -14'000) return BiomeId::SnowyTaiga;
    if (temperature > 13'000 && humidity < -10'000) return BiomeId::Desert;
    if (humidity > 14'000 && temperature > -5'000) return BiomeId::Swamp;
    if (temperature < -4'000) return BiomeId::Taiga;
    if (humidity > 3'000) return BiomeId::Forest;
    return BiomeId::Plains;
}

std::int16_t TerrainGenerator::calculate_surface_y(const TerrainNoiseFields& fields,
                                                    std::int16_t sea_level) noexcept {
    const std::int64_t elevation =
        (static_cast<std::int64_t>(fields.continentalness) * 48)
        + (static_cast<std::int64_t>(fields.peaks_valleys) * 36)
        + (static_cast<std::int64_t>(fields.weirdness) * 8)
        - (static_cast<std::int64_t>(fields.erosion) * 12);
    const std::int64_t height = static_cast<std::int64_t>(sea_level) + (elevation / kNoiseQ15Scale);
    return static_cast<std::int16_t>(std::clamp<std::int64_t>(
        height,
        static_cast<std::int64_t>(world::kWorldMinY) + 8,
        static_cast<std::int64_t>(world::kWorldMaxY) - 8));
}

TerrainSample TerrainGenerator::sample(std::int64_t world_x,
                                       std::int64_t world_z) const noexcept {
    TerrainNoiseFields fields{};
    fields.continentalness = sample_field(NoiseDomain::Continentalness, world_x, world_z, 2048);
    fields.erosion = sample_field(NoiseDomain::Erosion, world_x, world_z, 1024);
    fields.peaks_valleys = sample_field(NoiseDomain::PeaksValleys, world_x, world_z, 512);
    fields.temperature = sample_field(NoiseDomain::Temperature, world_x, world_z, 4096);
    fields.humidity = sample_field(NoiseDomain::Humidity, world_x, world_z, 2048);
    fields.weirdness = sample_field(NoiseDomain::Weirdness, world_x, world_z, 256);
    return {
        calculate_surface_y(fields, config_.sea_level),
        classify_biome(fields),
        fields,
    };
}

TerrainGenerationResult TerrainGenerator::generate_noise(world::ChunkColumn& column) const {
    const auto ticket = column.generation_ticket();
    if (ticket.completed_stage != world::GenerationStage::Biomes) {
        return {TerrainGenerationError::WrongGenerationStage, {}};
    }

    std::int64_t origin_x{};
    std::int64_t origin_z{};
    const auto position = column.position();
    if (!chunk_world_origin(position.x, origin_x) || !chunk_world_origin(position.z, origin_z)) {
        return {TerrainGenerationError::UnrepresentableChunkCoordinate, {}};
    }

    TerrainGenerationStats stats{};
    for (std::uint32_t z = 0U; z < 16U; ++z) {
        for (std::uint32_t x = 0U; x < 16U; ++x) {
            const auto terrain = sample(origin_x + static_cast<std::int64_t>(x),
                                        origin_z + static_cast<std::int64_t>(z));
            for (std::int32_t y = world::kWorldMinY; y <= terrain.surface_y; ++y) {
                if (write_column_block(column, x, z, y,
                    static_cast<BlockStateId>(TerrainBlockId::Stone))) {
                    ++stats.solid_blocks_written;
                }
            }
        }
    }

    if (!column.try_advance(ticket, world::GenerationStage::Noise)) {
        return {TerrainGenerationError::StaleGenerationTicket, stats};
    }
    return {TerrainGenerationError::None, stats};
}

TerrainGenerationResult TerrainGenerator::apply_surface_rules(world::ChunkColumn& column) const {
    const auto ticket = column.generation_ticket();
    if (ticket.completed_stage != world::GenerationStage::Noise) {
        return {TerrainGenerationError::WrongGenerationStage, {}};
    }

    std::int64_t origin_x{};
    std::int64_t origin_z{};
    const auto position = column.position();
    if (!chunk_world_origin(position.x, origin_x) || !chunk_world_origin(position.z, origin_z)) {
        return {TerrainGenerationError::UnrepresentableChunkCoordinate, {}};
    }

    TerrainGenerationStats stats{};
    for (std::uint32_t z = 0U; z < 16U; ++z) {
        for (std::uint32_t x = 0U; x < 16U; ++x) {
            const auto terrain = sample(origin_x + static_cast<std::int64_t>(x),
                                        origin_z + static_cast<std::int64_t>(z));
            const auto top_y = static_cast<std::int32_t>(terrain.surface_y);
            const auto biome = terrain.biome;
            const TerrainBlockId top_block =
                (biome == BiomeId::Desert || biome == BiomeId::Ocean)
                    ? TerrainBlockId::Sand
                    : (biome == BiomeId::SnowyTaiga && terrain.fields.temperature < -18'000)
                        ? TerrainBlockId::Snow
                        : TerrainBlockId::Grass;

            if (write_column_block(column, x, z, top_y,
                                   static_cast<BlockStateId>(top_block))) {
                ++stats.surface_blocks_written;
            }
            for (std::int32_t depth = 1; depth <= 3; ++depth) {
                const std::int32_t y = top_y - depth;
                const TerrainBlockId filler =
                    (biome == BiomeId::Desert && depth >= 2)
                        ? TerrainBlockId::Sandstone
                        : (biome == BiomeId::Ocean ? TerrainBlockId::Sand : TerrainBlockId::Dirt);
                if (write_column_block(column, x, z, y,
                                       static_cast<BlockStateId>(filler))) {
                    ++stats.surface_blocks_written;
                }
            }

            if (top_y < config_.sea_level) {
                for (std::int32_t y = top_y + 1; y <= config_.sea_level; ++y) {
                    if (write_column_block(column, x, z, y,
                        static_cast<BlockStateId>(TerrainBlockId::Water))) {
                        ++stats.water_blocks_written;
                    }
                }
            }
        }
    }

    if (!column.try_advance(ticket, world::GenerationStage::Surface)) {
        return {TerrainGenerationError::StaleGenerationTicket, stats};
    }
    return {TerrainGenerationError::None, stats};
}

} // namespace mineshaft::generation
