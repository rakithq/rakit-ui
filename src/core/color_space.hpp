#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace rakit::ui {

// The color spaces of CSS Color 4 that a color function can have.
enum class ColorSpace : std::uint8_t {
    srgb,
    srgb_linear,
    display_p3,
    a98_rgb,
    prophoto_rgb,
    rec2020,
    xyz_d50,
    xyz_d65,
    lab,
    lch,
    oklab,
    oklch,
    hsl,
    hwb,
};

// The place of the alpha value in SpaceColor::missing.
constexpr std::size_t alpha_component = 3;

// A color in a color space, with straight (not premultiplied) alpha. The
// components have the order of the CSS function and no limits: a color can
// be outside sRGB. A hue is in degrees. The components of rgb, hsl and hwb
// colors, and the lightness of oklab and oklch, are 1 for 100%; the lightness
// of lab and lch is 100 for 100%.
struct SpaceColor {
    ColorSpace space = ColorSpace::srgb;
    std::array<double, 3> values{};
    double alpha = 1.0;
    // True for each component that is none, which has the value 0. The last
    // one is the alpha value.
    std::array<bool, alpha_component + 1> missing{};

    bool operator==(const SpaceColor&) const = default;
};

// The same color in the space `space`. A missing component is 0.
SpaceColor convert_color(const SpaceColor& color, ColorSpace space) noexcept;

// The ways between two hues (CSS Color 4, section 12.4).
enum class HueMethod : std::uint8_t {
    shorter,
    longer,
    increasing,
    decreasing,
};

// How to mix two colors.
struct MixMethod {
    ColorSpace space;
    // Only for a space with a hue.
    HueMethod hue;

    bool operator==(const MixMethod&) const = default;
};

// Mixes two colors with premultiplied alpha (CSS Color 4, section 12):
// `progress` 0 gives `first` and 1 gives `second`. A component that is
// missing in one color comes from the other color. The result is in the
// space of `method`.
SpaceColor mix_colors(const SpaceColor& first, const SpaceColor& second, double progress,
                      const MixMethod& method) noexcept;

// The numbers of one color-mix() (CSS Color 5, section 2).
struct ColorMix {
    MixMethod method{.space = ColorSpace::oklab, .hue = HueMethod::shorter};
    double progress = 0.0;
    // A factor for the alpha of the result, from 0 to 1: below 1 when the
    // sum of the percentages is below 100%.
    double alpha = 1.0;

    bool operator==(const ColorMix&) const = default;
};

// The result of a color-mix(). A mix in hsl or hwb is an sRGB color, so an
// outer color-mix() converts it. As in Chrome, a result with a missing
// component stays in its space.
SpaceColor mix_colors(const SpaceColor& first, const SpaceColor& second,
                      const ColorMix& mix) noexcept;

// True for a space with a hue: lch, oklch, hsl or hwb.
bool has_hue(ColorSpace space) noexcept;

// A hue in degrees from 0 to 360: the rest after whole turns, exact as
// fmod() is. As in Chrome, a hue above the largest float, infinity or NaN
// gives 0.
double wrapped_hue(double degrees) noexcept;

} // namespace rakit::ui
