#pragma once

#include <cstdint>

namespace rakit::ui {

// Rounding of px values. The core has no <cmath>.

// The largest whole number at or below `value`. Floats from 2^23 up have no
// fraction, so they stay as they are, and NaN stays NaN.
inline float floor_pixels(float value) noexcept {
    constexpr float no_fraction = 8388608.0F;
    const bool has_fraction = value > -no_fraction && value < no_fraction;
    if (!has_fraction) {
        return value;
    }
    const auto truncated = static_cast<float>(static_cast<std::int32_t>(value));
    return truncated > value ? truncated - 1.0F : truncated;
}

// The nearest whole number to `value`, with halves up.
inline float nearest_pixels(float value) noexcept {
    constexpr float half = 0.5F;
    return floor_pixels(value + half);
}

} // namespace rakit::ui
