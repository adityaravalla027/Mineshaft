#include "mineshaft/generation/seed.hpp"

namespace mineshaft::generation {
namespace {

[[nodiscard]] constexpr std::uint64_t zigzag_encode(std::int64_t value) noexcept {
    if (value >= 0) {
        return static_cast<std::uint64_t>(value) << 1U;
    }
    return (static_cast<std::uint64_t>(-(value + 1)) << 1U) | 1U;
}

} // namespace

std::uint64_t derive_task_seed(
    std::uint64_t world_seed,
    DimensionId dimension,
    std::int64_t chunk_x,
    std::int64_t chunk_z,
    std::uint32_t stage_id,
    std::uint64_t feature_salt) noexcept {
    std::uint64_t state = splitmix64(world_seed ^ 0x4D494E4553484146ULL);
    state = splitmix64(state ^ splitmix64(static_cast<std::uint64_t>(dimension) ^ 0xD1B54A32D192ED03ULL));
    state = splitmix64(state ^ splitmix64(zigzag_encode(chunk_x) ^ 0x94D049BB133111EBULL));
    state = splitmix64(state ^ splitmix64(zigzag_encode(chunk_z) ^ 0xBF58476D1CE4E5B9ULL));
    state = splitmix64(state ^ splitmix64(static_cast<std::uint64_t>(stage_id) ^ 0xA0761D6478BD642FULL));
    return splitmix64(state ^ splitmix64(feature_salt ^ 0xE7037ED1A0B428DBULL));
}

std::optional<std::uint64_t> SplitMix64Rng::next_bounded(std::uint64_t bound) noexcept {
    if (bound == 0U) {
        return std::nullopt;
    }
    const std::uint64_t threshold = (0U - bound) % bound;
    for (;;) {
        const std::uint64_t value = next_u64();
        if (value >= threshold) {
            return value % bound;
        }
    }
}

} // namespace mineshaft::generation
