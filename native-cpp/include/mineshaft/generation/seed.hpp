#pragma once

#include "mineshaft/core/types.hpp"

#include <cstdint>
#include <optional>

namespace mineshaft::generation {

// SplitMix64 is used as a deterministic integer mixer, not as a cryptographic
// primitive. Its state is local to a generation task; no shared RNG is used.
[[nodiscard]] constexpr std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

// Derives a stable independent seed from the full generation-task identity.
// Signed chunk coordinates use overflow-safe ZigZag encoding before mixing.
[[nodiscard]] std::uint64_t derive_task_seed(
    std::uint64_t world_seed,
    DimensionId dimension,
    std::int64_t chunk_x,
    std::int64_t chunk_z,
    std::uint32_t stage_id,
    std::uint64_t feature_salt) noexcept;

class SplitMix64Rng final {
public:
    explicit constexpr SplitMix64Rng(std::uint64_t seed) noexcept : state_(seed) {}

    [[nodiscard]] constexpr std::uint64_t next_u64() noexcept {
        state_ += 0x9E3779B97F4A7C15ULL;
        std::uint64_t value = state_;
        value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
        return value ^ (value >> 31U);
    }

    // Unbiased integer in [0, bound). A zero bound is rejected.
    [[nodiscard]] std::optional<std::uint64_t> next_bounded(std::uint64_t bound) noexcept;

    // 53 random bits mapped to [0, 1), exactly representable as a double.
    [[nodiscard]] constexpr double next_unit_double() noexcept {
        return static_cast<double>(next_u64() >> 11U) * (1.0 / 9007199254740992.0);
    }

    [[nodiscard]] constexpr std::uint64_t state() const noexcept { return state_; }

private:
    std::uint64_t state_{};
};

} // namespace mineshaft::generation
