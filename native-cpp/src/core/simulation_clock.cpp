#include "mineshaft/core/simulation_clock.hpp"

namespace mineshaft {

void FixedStepClock::reset() noexcept {
    accumulator_ = 0.0;
    total_dropped_seconds_ = 0.0;
    tick_ = 0U;
}

} // namespace mineshaft
