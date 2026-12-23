#include "mineshaft/game/survival.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mineshaft::game {
namespace {

[[nodiscard]] bool finite(float value) noexcept { return std::isfinite(value); }

} // namespace

void SurvivalState::add_exhaustion(float amount) noexcept {
    if (state_.dead || !finite(amount) || amount <= 0.0F) return;
    state_.exhaustion = std::min(40.0F, state_.exhaustion + amount);
    while (state_.exhaustion >= kExhaustionPerFood) {
        state_.exhaustion -= kExhaustionPerFood;
        if (state_.saturation > 0.0F) {
            state_.saturation = std::max(0.0F, state_.saturation - 1.0F);
        } else if (state_.food > 0U) {
            --state_.food;
        }
    }
}

bool SurvivalState::eat(std::uint8_t nutrition, float saturation_modifier) noexcept {
    if (state_.dead || nutrition == 0U || !finite(saturation_modifier) ||
        saturation_modifier < 0.0F || saturation_modifier > 2.0F) return false;
    const auto new_food = static_cast<unsigned int>(state_.food) + nutrition;
    state_.food = static_cast<std::uint8_t>(std::min<unsigned int>(kMaximumFood, new_food));
    const float saturation_gain = static_cast<float>(nutrition) * saturation_modifier * 2.0F;
    state_.saturation = std::min(static_cast<float>(state_.food), state_.saturation + saturation_gain);
    return true;
}

bool SurvivalState::apply_damage(float amount) noexcept {
    if (state_.dead || !finite(amount) || amount <= 0.0F) return false;
    state_.health = std::max(0.0F, state_.health - amount);
    if (state_.health <= 0.0F) {
        state_.health = 0.0F;
        state_.dead = true;
    }
    return true;
}

bool SurvivalState::apply_fall_damage(float fall_distance) noexcept {
    if (state_.dead || !finite(fall_distance) || fall_distance < 0.0F) return false;
    // Vanilla-style fall damage starts after three blocks, rounded down.
    const float damage = std::floor(std::max(0.0F, fall_distance - 3.0F));
    if (damage <= 0.0F) return true;
    return apply_damage(damage);
}

void SurvivalState::tick() noexcept {
    if (state_.dead) return;
    ++state_.total_ticks;

    if (state_.difficulty == Difficulty::Peaceful) {
        state_.food = kMaximumFood;
        state_.saturation = std::max(state_.saturation, 5.0F);
        state_.regeneration_ticks = static_cast<std::uint16_t>(state_.regeneration_ticks + 1U);
        if (state_.regeneration_ticks >= 10U) {
            state_.health = std::min(kMaximumHealth, state_.health + 1.0F);
            state_.regeneration_ticks = 0U;
        }
        state_.starvation_ticks = 0U;
        return;
    }

    if (state_.health < kMaximumHealth && state_.food >= 18U) {
        ++state_.regeneration_ticks;
        const std::uint16_t interval = state_.saturation > 0.0F ? 10U : 80U;
        if (state_.regeneration_ticks >= interval) {
            state_.health = std::min(kMaximumHealth, state_.health + 1.0F);
            state_.regeneration_ticks = 0U;
            add_exhaustion(6.0F);
        }
    } else {
        state_.regeneration_ticks = 0U;
    }

    if (state_.food == 0U) {
        ++state_.starvation_ticks;
        if (state_.starvation_ticks >= 80U) {
            state_.starvation_ticks = 0U;
            float floor_health = 0.0F;
            switch (state_.difficulty) {
            case Difficulty::Easy: floor_health = 10.0F; break;
            case Difficulty::Normal: floor_health = 1.0F; break;
            case Difficulty::Hard: floor_health = 0.0F; break;
            case Difficulty::Peaceful: floor_health = 20.0F; break;
            }
            if (state_.health > floor_health) {
                (void)apply_damage(std::min(1.0F, state_.health - floor_health));
            }
        }
    } else {
        state_.starvation_ticks = 0U;
    }
}

void SurvivalState::respawn() noexcept {
    const Difficulty difficulty = state_.difficulty;
    const std::uint64_t total_ticks = state_.total_ticks;
    state_ = SurvivalSnapshot{};
    state_.difficulty = difficulty;
    state_.total_ticks = total_ticks;
}

bool SurvivalState::valid(const SurvivalSnapshot& candidate) noexcept {
    const auto raw_difficulty = static_cast<std::uint8_t>(candidate.difficulty);
    return finite(candidate.health) && candidate.health >= 0.0F && candidate.health <= kMaximumHealth &&
        candidate.food <= kMaximumFood && finite(candidate.saturation) && candidate.saturation >= 0.0F &&
        candidate.saturation <= static_cast<float>(candidate.food) && finite(candidate.exhaustion) &&
        candidate.exhaustion >= 0.0F && candidate.exhaustion < kExhaustionPerFood &&
        raw_difficulty <= static_cast<std::uint8_t>(Difficulty::Hard) &&
        candidate.regeneration_ticks < 80U && candidate.starvation_ticks < 80U &&
        candidate.dead == (candidate.health <= 0.0F);
}

bool SurvivalState::restore(const SurvivalSnapshot& candidate) noexcept {
    if (!valid(candidate)) return false;
    state_ = candidate;
    return true;
}

} // namespace mineshaft::game
