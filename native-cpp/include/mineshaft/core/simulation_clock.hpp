#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace mineshaft {

struct ClockAdvance final {
    std::uint32_t steps{};
    double interpolation_alpha{};
    double dropped_seconds{};
    std::uint64_t tick{};
};

class FixedStepClock final {
public:
    static constexpr double kTickRate = 20.0;
    static constexpr double kStepSeconds = 1.0 / kTickRate;
    static constexpr double kMaxFrameSeconds = 0.25;
    static constexpr std::uint32_t kMaxStepsPerFrame = 5;

    template <typename Callback>
        requires std::is_invocable_r_v<void, Callback, double>
    [[nodiscard]] ClockAdvance advance(double frame_seconds, Callback&& on_step) {
        if (!std::isfinite(frame_seconds) || frame_seconds < 0.0) {
            throw std::invalid_argument("frame time must be finite and non-negative");
        }

        const double accepted = std::min(frame_seconds, kMaxFrameSeconds);
        double dropped = frame_seconds - accepted;
        accumulator_ += accepted;
        std::uint32_t steps = 0;
        constexpr double epsilon = kStepSeconds * 1.0e-10;

        while ((accumulator_ + epsilon) >= kStepSeconds && steps < kMaxStepsPerFrame) {
            accumulator_ -= kStepSeconds;
            if (accumulator_ < 0.0 && accumulator_ > -epsilon) accumulator_ = 0.0;
            std::forward<Callback>(on_step)(kStepSeconds);
            ++steps;
            ++tick_;
        }

        if (steps == kMaxStepsPerFrame && (accumulator_ + epsilon) >= kStepSeconds) {
            const auto whole_steps = static_cast<std::uint64_t>((accumulator_ + epsilon) / kStepSeconds);
            const double discarded = static_cast<double>(whole_steps) * kStepSeconds;
            accumulator_ = std::max(0.0, accumulator_ - discarded);
            dropped += discarded;
        }

        total_dropped_seconds_ += dropped;
        return ClockAdvance{
            .steps = steps,
            .interpolation_alpha = std::clamp(accumulator_ / kStepSeconds, 0.0, 1.0),
            .dropped_seconds = dropped,
            .tick = tick_,
        };
    }

    void reset() noexcept;
    [[nodiscard]] std::uint64_t tick() const noexcept { return tick_; }
    [[nodiscard]] double total_dropped_seconds() const noexcept { return total_dropped_seconds_; }
    [[nodiscard]] double interpolation_alpha() const noexcept {
        return std::clamp(accumulator_ / kStepSeconds, 0.0, 1.0);
    }

private:
    double accumulator_{};
    double total_dropped_seconds_{};
    std::uint64_t tick_{};
};

} // namespace mineshaft
