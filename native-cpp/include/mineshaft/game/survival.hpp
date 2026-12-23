#pragma once

#include <cstdint>

namespace mineshaft::game {

enum class Difficulty : std::uint8_t {
    Peaceful = 0U,
    Easy = 1U,
    Normal = 2U,
    Hard = 3U,
};

struct SurvivalSnapshot final {
    float health{20.0F};
    std::uint8_t food{20U};
    float saturation{5.0F};
    float exhaustion{};
    Difficulty difficulty{Difficulty::Normal};
    std::uint16_t regeneration_ticks{};
    std::uint16_t starvation_ticks{};
    std::uint64_t total_ticks{};
    bool dead{};
};

// Deterministic Minecraft-style survival state. The caller advances this at
// exactly 20 simulation ticks per second; it owns no timers or platform state.
class SurvivalState final {
public:
    static constexpr float kMaximumHealth = 20.0F;
    static constexpr std::uint8_t kMaximumFood = 20U;
    static constexpr float kExhaustionPerFood = 4.0F;

    SurvivalState() noexcept = default;

    void tick() noexcept;
    void add_exhaustion(float amount) noexcept;
    [[nodiscard]] bool eat(std::uint8_t nutrition, float saturation_modifier) noexcept;
    [[nodiscard]] bool apply_damage(float amount) noexcept;
    [[nodiscard]] bool apply_fall_damage(float fall_distance) noexcept;
    void respawn() noexcept;

    [[nodiscard]] const SurvivalSnapshot& snapshot() const noexcept { return state_; }
    [[nodiscard]] bool restore(const SurvivalSnapshot& candidate) noexcept;
    [[nodiscard]] static bool valid(const SurvivalSnapshot& candidate) noexcept;

private:
    SurvivalSnapshot state_{};
};

} // namespace mineshaft::game
