#include "core/settings.hpp"
#include <algorithm>
#include <cmath>

namespace algol::core {

bool isAllowedMultiplier(double multiplier) {
    return multiplier == 0.5 || multiplier == 1.0 || multiplier == 2.0 || multiplier == 4.0;
}

uint32_t applyRewardMultiplier(uint32_t baseValue, double multiplier, uint32_t maxCap) {
    if (baseValue == 0u) {
        return 0u;
    }
    const double scaled = std::round(static_cast<double>(baseValue) * multiplier);
    const uint32_t clampedLow = scaled < 1.0 ? 1u : static_cast<uint32_t>(scaled);
    return std::min(clampedLow, maxCap);
}

} // namespace algol::core
