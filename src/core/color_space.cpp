#include "core/color_space.hpp"

#include "core/math.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace rakit::ui {
namespace {

using Vector = std::array<double, 3>;
using Matrix = std::array<Vector, 3>;

Vector operator*(const Matrix& matrix, const Vector& vector) noexcept {
    Vector result{};
    for (std::size_t row = 0; row < result.size(); ++row) {
        const Vector& factors = matrix.at(row);
        result.at(row) =
            (factors[0] * vector[0]) + (factors[1] * vector[1]) + (factors[2] * vector[2]);
    }
    return result;
}

// The matrices between the linear RGB spaces and XYZ with the white point
// D65, from the primaries and white points of CSS Color 4, section 10. The
// matrices of prophoto-rgb, whose white point is D50, contain the change of
// the white point. They have all digits of a double, so that gray stays gray
// in each space.
struct RgbMatrices {
    Matrix to_xyz;
    Matrix from_xyz;
};

constexpr RgbMatrices srgb_matrices = {
    .to_xyz =
        {
            {
                {0.4123907992659595, 0.35758433938387796, 0.1804807884018343},
                {0.21263900587151036, 0.7151686787677559, 0.07219231536073371},
                {0.01933081871559185, 0.11919477979462599, 0.9505321522496606},
            },
        },
    .from_xyz =
        {
            {
                {3.2409699419045213, -1.5373831775700935, -0.4986107602930033},
                {-0.9692436362808798, 1.8759675015077206, 0.04155505740717561},
                {0.05563007969699361, -0.20397695888897657, 1.0569715142428786},
            },
        },
};
constexpr RgbMatrices display_p3_matrices = {
    .to_xyz =
        {
            {
                {0.48657094864821626, 0.26566769316909294, 0.1982172852343625},
                {0.22897456406974884, 0.6917385218365062, 0.079286914093745},
                {0.0, 0.045113381858902575, 1.0439443689009757},
            },
        },
    .from_xyz =
        {
            {
                {2.4934969119414245, -0.9313836179191236, -0.40271078445071684},
                {-0.829488969561575, 1.7626640603183468, 0.02362468584194359},
                {0.035845830243784335, -0.07617238926804171, 0.9568845240076873},
            },
        },
};
// NOLINTBEGIN(modernize-use-std-numbers): matrix entries that are near a
// constant by chance.
constexpr RgbMatrices a98_rgb_matrices = {
    .to_xyz =
        {
            {
                {0.5766690429101308, 0.18555823790654627, 0.18822864623499472},
                {0.29734497525053616, 0.627363566255466, 0.07529145849399789},
                {0.027031361386412378, 0.07068885253582714, 0.9913375368376389},
            },
        },
    .from_xyz =
        {
            {
                {2.041587903810746, -0.5650069742788596, -0.3447313507783295},
                {-0.9692436362808798, 1.8759675015077206, 0.04155505740717561},
                {0.013444280632031024, -0.11836239223101824, 1.0151749943912054},
            },
        },
};
// NOLINTEND(modernize-use-std-numbers)
constexpr RgbMatrices prophoto_rgb_matrices = {
    .to_xyz =
        {
            {
                {0.755590742296921, 0.11271984265940525, 0.08214534209534541},
                {0.268321843578572, 0.7151152566617912, 0.016562899759636852},
                {0.0039159727624258015, -0.012933442836841814, 1.0980752208342945},
            },
        },
    .from_xyz =
        {
            {
                {1.4031904633774979, -0.22301514479051668, -0.1016066850741379},
                {-0.5262384021633072, 1.4816319629234644, 0.017018790272526882},
                {-0.011202265286221504, 0.018246403479621, 0.9112472274915048},
            },
        },
};
constexpr RgbMatrices rec2020_matrices = {
    .to_xyz =
        {
            {
                {0.6369580483012913, 0.14461690358620838, 0.16888097516417205},
                {0.26270021201126703, 0.677998071518871, 0.059301716469861945},
                {0.0, 0.028072693049087508, 1.0609850577107909},
            },
        },
    .from_xyz =
        {
            {
                {1.7166511879712676, -0.3556707837763924, -0.2533662813736598},
                {-0.666684351832489, 1.616481236634939, 0.01576854581391113},
                {0.017639857445310915, -0.042770613257808655, 0.942103121235474},
            },
        },
};

// The Bradford change between the white points D65 and D50 (CSS Color 4,
// section 11).
constexpr Matrix d65_to_d50 = {
    {
        {1.0479297925449966, 0.022946870601609527, -0.050192266289205194},
        {0.029627808770055674, 0.99043442675388, -0.01707379906341879},
        {-0.009243040646204521, 0.015055191490298164, 0.751874281428137},
    },
};
constexpr Matrix d50_to_d65 = {
    {
        {0.9554734214880752, -0.023098454948764523, 0.06325924320057066},
        {-0.028369709333863583, 1.0099953980813041, 0.021041441191917306},
        {0.012314014864481996, -0.02050764929889898, 1.330365926242124},
    },
};
constexpr Vector d50_white = {0.9642956764295676, 1.0, 0.8251046025104602};

// Oklab (CSS Color 4, section 9.2): XYZ to the cone responses, and their
// cube roots to Oklab.
constexpr Matrix xyz_to_lms = {
    {
        {0.819022437996703, 0.3619062600528904, -0.1288737815209879},
        {0.0329836539323885, 0.9292868615863434, 0.0361446663506424},
        {0.0481771893596242, 0.2642395317527308, 0.6335478284694309},
    },
};
constexpr Matrix lms_to_xyz = {
    {
        {1.2268798758459243, -0.5578149944602172, 0.2813910456659647},
        {-0.04057574521480089, 1.1122868032803173, -0.07171105806551643},
        {-0.07637293667466004, -0.42149333240224324, 1.5869240198367818},
    },
};
constexpr Matrix lms_to_oklab = {
    {
        {0.210454268309314, 0.7936177747023054, -0.0040720430116193},
        {1.9779985324311684, -2.42859224204858, 0.450593709617411},
        {0.0259040424655478, 0.7827717124575296, -0.8086757549230774},
    },
};
constexpr Matrix oklab_to_lms = {
    {
        {1.0, 0.396337777376175, 0.2158037573099136},
        {1.0, -0.10556134581565856, -0.06385417282581334},
        {1.0, -0.08948417752981182, -1.2914855480194094},
    },
};

double size_of(double value) noexcept {
    return value < 0.0 ? -value : value;
}

double with_sign(double size, double value) noexcept {
    return value < 0.0 ? -size : size;
}

// The curve of a color space with a line near 0: the linear value of a
// channel is ((value + offset) / (1 + offset)) ^ power above `line_end`, and
// value / slope below it.
struct Curve {
    double offset;
    double power;
    double slope;
    double line_end;
};

constexpr Curve srgb_curve = {
    .offset = 0.055,
    .power = 2.4,
    .slope = 12.92,
    .line_end = 0.04045,
};
// The curve of rec2020 that Chrome 158 uses: the camera curve of ITU-R
// BT.2020.
constexpr Curve rec2020_curve = {
    .offset = 0.09929682680944,
    .power = 1.0 / 0.45,
    .slope = 4.5,
    .line_end = 0.018053968510807 * 4.5,
};
// As in Chrome 158, the curve of prophoto-rgb has no line near 0. The line
// of the specification changes an 8-bit color by 1 step at most.
constexpr double prophoto_rgb_power = 1.8;
constexpr double a98_rgb_power = 563.0 / 256.0;

double to_linear(const Curve& curve, double value) noexcept {
    const double size = size_of(value);
    if (size <= curve.line_end) {
        return value / curve.slope;
    }
    return with_sign(signed_power((size + curve.offset) / (1.0 + curve.offset), curve.power),
                     value);
}

double from_linear(const Curve& curve, double value) noexcept {
    const double size = size_of(value);
    if (size <= curve.line_end / curve.slope) {
        return value * curve.slope;
    }
    return with_sign(((1.0 + curve.offset) * signed_power(size, 1.0 / curve.power)) - curve.offset,
                     value);
}

// The parts of an RGB space: its matrices and the curve of its channels.
struct RgbSpace {
    const RgbMatrices* matrices;
    // Null for a space with a power curve or no curve.
    const Curve* curve;
    // The power of the curve when `curve` is null.
    double power;
};

RgbSpace rgb_space(ColorSpace space) noexcept {
    switch (space) {
    case ColorSpace::srgb_linear:
        return RgbSpace{.matrices = &srgb_matrices, .curve = nullptr, .power = 1.0};
    case ColorSpace::display_p3:
        return RgbSpace{.matrices = &display_p3_matrices, .curve = &srgb_curve, .power = 1.0};
    case ColorSpace::a98_rgb:
        return RgbSpace{.matrices = &a98_rgb_matrices, .curve = nullptr, .power = a98_rgb_power};
    case ColorSpace::prophoto_rgb:
        return RgbSpace{
            .matrices = &prophoto_rgb_matrices,
            .curve = nullptr,
            .power = prophoto_rgb_power,
        };
    case ColorSpace::rec2020:
        return RgbSpace{.matrices = &rec2020_matrices, .curve = &rec2020_curve, .power = 1.0};
    default:
        return RgbSpace{.matrices = &srgb_matrices, .curve = &srgb_curve, .power = 1.0};
    }
}

Vector rgb_to_xyz(const RgbSpace& space, Vector values) noexcept {
    for (double& value : values) {
        if (space.curve != nullptr) {
            value = to_linear(*space.curve, value);
        } else if (space.power != 1.0) {
            value = signed_power(value, space.power);
        }
    }
    return space.matrices->to_xyz * values;
}

Vector xyz_to_rgb(const RgbSpace& space, const Vector& xyz) noexcept {
    Vector values = space.matrices->from_xyz * xyz;
    for (double& value : values) {
        if (space.curve != nullptr) {
            value = from_linear(*space.curve, value);
        } else if (space.power != 1.0) {
            value = signed_power(value, 1.0 / space.power);
        }
    }
    return values;
}

// CIE Lab (CSS Color 4, section 9.1): a cube root with a line near 0.
constexpr double lab_epsilon = 216.0 / 24389.0;
constexpr double lab_kappa = 24389.0 / 27.0;
constexpr double lab_offset = 16.0;
constexpr double lab_lightness = 116.0;
constexpr double lab_a_factor = 500.0;
constexpr double lab_b_factor = 200.0;
constexpr double third = 1.0 / 3.0;

Vector lab_to_xyz(const Vector& lab) noexcept {
    const auto cube = [](double value) noexcept { return value * value * value; };
    const auto channel = [&](double root) noexcept {
        const double power = cube(root);
        return power > lab_epsilon ? power : ((lab_lightness * root) - lab_offset) / lab_kappa;
    };
    const double middle = (lab[0] + lab_offset) / lab_lightness;
    const Vector ratios = {
        channel(middle + (lab[1] / lab_a_factor)),
        lab[0] > lab_kappa * lab_epsilon ? cube(middle) : lab[0] / lab_kappa,
        channel(middle - (lab[2] / lab_b_factor)),
    };
    return d50_to_d65 * Vector{
                            ratios[0] * d50_white[0],
                            ratios[1] * d50_white[1],
                            ratios[2] * d50_white[2],
                        };
}

Vector xyz_to_lab(const Vector& xyz) noexcept {
    Vector roots = d65_to_d50 * xyz;
    for (std::size_t index = 0; index < roots.size(); ++index) {
        const double ratio = roots.at(index) / d50_white.at(index);
        roots.at(index) = ratio > lab_epsilon ? signed_power(ratio, third)
                                              : ((lab_kappa * ratio) + lab_offset) / lab_lightness;
    }
    return {
        (lab_lightness * roots[1]) - lab_offset,
        lab_a_factor * (roots[0] - roots[1]),
        lab_b_factor * (roots[1] - roots[2]),
    };
}

Vector oklab_to_xyz(const Vector& oklab) noexcept {
    Vector lms = oklab_to_lms * oklab;
    for (double& value : lms) {
        value = value * value * value;
    }
    return lms_to_xyz * lms;
}

Vector xyz_to_oklab(const Vector& xyz) noexcept {
    Vector lms = xyz_to_lms * xyz;
    for (double& value : lms) {
        value = signed_power(value, third);
    }
    return lms_to_oklab * lms;
}

// Lightness, a and b to lightness, chroma and hue, and back.
Vector to_polar(const Vector& lab) noexcept {
    return {
        lab[0],
        square_root((lab[1] * lab[1]) + (lab[2] * lab[2])),
        wrapped_hue(angle_of(lab[2], lab[1])),
    };
}

Vector from_polar(const Vector& lch) noexcept {
    const SineCosine angle = sine_cosine(lch[2]);
    return {lch[0], lch[1] * angle.cosine, lch[1] * angle.sine};
}

// The sRGB color of a hue, a saturation and a lightness (CSS Color 4,
// section 7.1).
Vector hsl_to_srgb(const Vector& hsl) noexcept {
    constexpr double sector = 30.0;
    constexpr double sectors = 12.0;
    constexpr double rise_start = 3.0;
    constexpr double fall_end = 9.0;
    const double hue = hsl[0];
    const double lightness = hsl[2];
    const double amount = hsl[1] * std::min(lightness, 1.0 - lightness);
    const auto channel = [&](double start) noexcept {
        double place = start + (hue / sector);
        if (place >= sectors) {
            place -= sectors;
        }
        const double step = std::min(place - rise_start, fall_end - place);
        return lightness - (amount * std::clamp(step, -1.0, 1.0));
    };
    constexpr double red_start = 0.0;
    constexpr double green_start = 8.0;
    constexpr double blue_start = 4.0;
    return {channel(red_start), channel(green_start), channel(blue_start)};
}

Vector hwb_to_srgb(const Vector& hwb) noexcept {
    const double white = hwb[1];
    const double black = hwb[2];
    // White and black of 1 or more together give a gray.
    if (white + black >= 1.0) {
        const double gray = white / (white + black);
        return {gray, gray, gray};
    }
    constexpr double half = 0.5;
    Vector color = hsl_to_srgb({hwb[0], 1.0, half});
    for (double& value : color) {
        value = (value * (1.0 - white - black)) + white;
    }
    return color;
}

// The hue of an sRGB color in degrees, or 0 for a gray (CSS Color 4,
// section 7.2). The color can be outside sRGB.
double srgb_hue(const Vector& rgb) noexcept {
    constexpr double sector = 60.0;
    constexpr double green_start = 2.0;
    constexpr double blue_start = 4.0;
    const double high = std::max({rgb[0], rgb[1], rgb[2]});
    const double range = high - std::min({rgb[0], rgb[1], rgb[2]});
    if (!(range > 0.0)) {
        return 0.0;
    }
    if (high == rgb[0]) {
        return wrapped_hue(sector * (rgb[1] - rgb[2]) / range);
    }
    if (high == rgb[1]) {
        return sector * (((rgb[2] - rgb[0]) / range) + green_start);
    }
    return sector * (((rgb[0] - rgb[1]) / range) + blue_start);
}

Vector srgb_to_hsl(const Vector& rgb) noexcept {
    constexpr double half = 0.5;
    constexpr double half_turn = 180.0;
    const double high = std::max({rgb[0], rgb[1], rgb[2]});
    const double low = std::min({rgb[0], rgb[1], rgb[2]});
    const double lightness = (high + low) * half;
    const double room = std::min(lightness, 1.0 - lightness);
    const double saturation = room == 0.0 ? 0.0 : (high - lightness) / room;
    const double hue = srgb_hue(rgb);
    // A color far outside sRGB can have a saturation below 0. The opposite
    // hue with the positive saturation is the same color.
    if (saturation < 0.0) {
        return {wrapped_hue(hue + half_turn), -saturation, lightness};
    }
    return {hue, saturation, lightness};
}

Vector srgb_to_hwb(const Vector& rgb) noexcept {
    return {
        srgb_hue(rgb),
        std::min({rgb[0], rgb[1], rgb[2]}),
        1.0 - std::max({rgb[0], rgb[1], rgb[2]}),
    };
}

// True for the forms of an sRGB color. A conversion between them does not go
// through XYZ, so that it has almost no rounding.
bool is_srgb_form(ColorSpace space) noexcept {
    return space == ColorSpace::srgb || space == ColorSpace::hsl || space == ColorSpace::hwb;
}

Vector form_to_srgb(ColorSpace form, const Vector& values) noexcept {
    if (form == ColorSpace::hsl) {
        return hsl_to_srgb(values);
    }
    return form == ColorSpace::hwb ? hwb_to_srgb(values) : values;
}

Vector srgb_to_form(ColorSpace form, const Vector& rgb) noexcept {
    if (form == ColorSpace::hsl) {
        return srgb_to_hsl(rgb);
    }
    return form == ColorSpace::hwb ? srgb_to_hwb(rgb) : rgb;
}

// The color in XYZ with the white point D65, which connects all spaces.
Vector to_xyz(ColorSpace space, const Vector& values) noexcept {
    switch (space) {
    case ColorSpace::xyz_d65:
        return values;
    case ColorSpace::xyz_d50:
        return d50_to_d65 * values;
    case ColorSpace::lab:
        return lab_to_xyz(values);
    case ColorSpace::lch:
        return lab_to_xyz(from_polar(values));
    case ColorSpace::oklab:
        return oklab_to_xyz(values);
    case ColorSpace::oklch:
        return oklab_to_xyz(from_polar(values));
    case ColorSpace::hsl:
    case ColorSpace::hwb:
        return rgb_to_xyz(rgb_space(ColorSpace::srgb), form_to_srgb(space, values));
    default:
        return rgb_to_xyz(rgb_space(space), values);
    }
}

Vector from_xyz(ColorSpace space, const Vector& xyz) noexcept {
    switch (space) {
    case ColorSpace::xyz_d65:
        return xyz;
    case ColorSpace::xyz_d50:
        return d65_to_d50 * xyz;
    case ColorSpace::lab:
        return xyz_to_lab(xyz);
    case ColorSpace::lch:
        return to_polar(xyz_to_lab(xyz));
    case ColorSpace::oklab:
        return xyz_to_oklab(xyz);
    case ColorSpace::oklch:
        return to_polar(xyz_to_oklab(xyz));
    case ColorSpace::hsl:
    case ColorSpace::hwb:
        return srgb_to_form(space, xyz_to_rgb(rgb_space(ColorSpace::srgb), xyz));
    default:
        return xyz_to_rgb(rgb_space(space), xyz);
    }
}

// The types of components, as bits of a set. A missing component stays
// missing in a space with a component of the same type (CSS Color 4,
// section 12.2).
using ComponentSet = std::uint16_t;
// Also x, y and z.
constexpr ComponentSet red_component = 1U << 0U;
constexpr ComponentSet green_component = 1U << 1U;
constexpr ComponentSet blue_component = 1U << 2U;
constexpr ComponentSet lightness_component = 1U << 3U;
// Chroma or saturation.
constexpr ComponentSet colorfulness_component = 1U << 4U;
constexpr ComponentSet hue_component = 1U << 5U;
constexpr ComponentSet a_component = 1U << 6U;
constexpr ComponentSet b_component = 1U << 7U;
constexpr ComponentSet whiteness_component = 1U << 8U;
constexpr ComponentSet blackness_component = 1U << 9U;

std::array<ComponentSet, 3> component_types(ColorSpace space) noexcept {
    switch (space) {
    case ColorSpace::lab:
    case ColorSpace::oklab:
        return {lightness_component, a_component, b_component};
    case ColorSpace::lch:
    case ColorSpace::oklch:
        return {lightness_component, colorfulness_component, hue_component};
    case ColorSpace::hsl:
        return {hue_component, colorfulness_component, lightness_component};
    case ColorSpace::hwb:
        return {hue_component, whiteness_component, blackness_component};
    default:
        return {red_component, green_component, blue_component};
    }
}

// The types of the components that are missing in a color, and of those that
// are then also missing in the space `target`.
ComponentSet missing_types(const SpaceColor& color, ColorSpace target) noexcept {
    constexpr ComponentSet all = 0xFFFF;
    constexpr unsigned rectangular = a_component | b_component;
    constexpr unsigned polar = colorfulness_component | hue_component;
    constexpr unsigned shade = lightness_component | colorfulness_component;
    constexpr unsigned white_and_black = whiteness_component | blackness_component;
    const std::array<ComponentSet, 3> types = component_types(color.space);
    unsigned missing = 0;
    for (std::size_t index = 0; index < types.size(); ++index) {
        missing |= color.missing.at(index) ? types.at(index) : 0U;
    }
    if (missing == (unsigned{types[0]} | types[1] | types[2])) {
        return all;
    }
    // a and b together say the same as chroma and hue together.
    if ((missing & rectangular) == rectangular || (missing & polar) == polar) {
        missing |= rectangular | polar;
    }
    // Whiteness and blackness together say the same as lightness and chroma
    // together. Alone, the lightness of lab and oklab is not such a set, and
    // it keeps its value.
    const std::array<ComponentSet, 3> targets = component_types(target);
    const bool target_has_shade =
        ((unsigned{targets[0]} | targets[1] | targets[2]) & shade) == shade;
    if ((missing & shade) == shade ||
        ((missing & white_and_black) == white_and_black && target_has_shade)) {
        missing |= shade | white_and_black;
    }
    return static_cast<ComponentSet>(missing);
}

// The place of the hue in a space that has one.
std::size_t hue_index(ColorSpace space) noexcept {
    return is_srgb_form(space) ? 0 : 2;
}

// True when a color that comes from another space has no hue: it is a gray.
// The limits are above the rounding of the conversion. As in Chrome, lch and
// oklch have the same limit for the chroma.
bool is_gray(ColorSpace space, const Vector& values) noexcept {
    constexpr double chroma_limit = 0.02;
    constexpr double srgb_limit = 1e-6;
    if (!is_srgb_form(space)) {
        return values[1] <= chroma_limit;
    }
    const Vector rgb = form_to_srgb(space, values);
    return std::max({rgb[0], rgb[1], rgb[2]}) - std::min({rgb[0], rgb[1], rgb[2]}) <= srgb_limit;
}

// The color in the space of a mix, with the components that have no value in
// that space.
SpaceColor prepare_for_mix(const SpaceColor& color, ColorSpace space) noexcept {
    if (color.space == space) {
        return color;
    }
    SpaceColor result = convert_color(color, space);
    const ComponentSet missing = missing_types(color, space);
    const std::array<ComponentSet, 3> types = component_types(space);
    for (std::size_t index = 0; index < types.size(); ++index) {
        result.missing.at(index) = (types.at(index) & missing) != 0;
    }
    if (has_hue(space) && is_gray(space, result.values)) {
        result.missing.at(hue_index(space)) = true;
    }
    return result;
}

// The lightness of 100% in a space of the lab type, or 0 for other spaces.
double full_lightness(ColorSpace space) noexcept {
    constexpr double lab_white = 100.0;
    switch (space) {
    case ColorSpace::lab:
    case ColorSpace::lch:
        return lab_white;
    case ColorSpace::oklab:
    case ColorSpace::oklch:
        return 1.0;
    default:
        return 0.0;
    }
}

// Adds a turn to one of the hues, so that the straight way between them is
// the way of `method`.
void adjust_hues(double& first, double& second, HueMethod method) noexcept {
    constexpr double turn = 360.0;
    constexpr double half_turn = 180.0;
    const double difference = second - first;
    bool raise_first = false;
    bool raise_second = false;
    switch (method) {
    case HueMethod::shorter:
        raise_first = difference > half_turn;
        raise_second = difference < -half_turn;
        break;
    case HueMethod::longer:
        raise_first = difference > 0.0 && difference < half_turn;
        raise_second = difference > -half_turn && difference <= 0.0;
        break;
    case HueMethod::increasing:
        raise_second = difference < 0.0;
        break;
    case HueMethod::decreasing:
        raise_first = difference > 0.0;
        break;
    }
    first += raise_first ? turn : 0.0;
    second += raise_second ? turn : 0.0;
}

double mix_values(double first, double second, double progress) noexcept {
    return (first * (1.0 - progress)) + (second * progress);
}

} // namespace

double wrapped_hue(double degrees) noexcept {
    constexpr double turn = 360.0;
    constexpr double half = 0.5;
    const bool negative = degrees < 0.0;
    double rest = negative ? -degrees : degrees;
    // Also false for NaN.
    const bool in_range = rest <= static_cast<double>(std::numeric_limits<float>::max());
    if (!in_range) {
        return 0.0;
    }
    // Long division in base 2: each step is a turn times a power of 2. A step
    // at or below the rest and above half of it gives an exact difference.
    double step = turn;
    while (step + step <= rest) {
        step += step;
    }
    while (step >= turn) {
        if (rest >= step) {
            rest -= step;
        }
        step *= half;
    }
    return negative && rest > 0.0 ? turn - rest : rest;
}

bool has_hue(ColorSpace space) noexcept {
    return space == ColorSpace::lch || space == ColorSpace::oklch || space == ColorSpace::hsl ||
           space == ColorSpace::hwb;
}

SpaceColor convert_color(const SpaceColor& color, ColorSpace space) noexcept {
    if (color.space == space) {
        return color;
    }
    SpaceColor result{.space = space, .values = {}, .alpha = color.alpha, .missing = {}};
    result.missing[alpha_component] = color.missing[alpha_component];
    result.values = is_srgb_form(space) && is_srgb_form(color.space)
                        ? srgb_to_form(space, form_to_srgb(color.space, color.values))
                        : from_xyz(space, to_xyz(color.space, color.values));
    return result;
}

SpaceColor mix_colors(const SpaceColor& first, const SpaceColor& second, double progress,
                      const MixMethod& method) noexcept {
    SpaceColor from = prepare_for_mix(first, method.space);
    SpaceColor target = prepare_for_mix(second, method.space);
    SpaceColor result{.space = method.space, .values = {}, .alpha = 1.0, .missing = {}};
    // A component that is missing in one color has the value of the other
    // color. The result has no value for a component that both do not have.
    for (std::size_t index = 0; index < result.values.size(); ++index) {
        if (from.missing.at(index)) {
            from.values.at(index) = target.values.at(index);
        } else if (target.missing.at(index)) {
            target.values.at(index) = from.values.at(index);
        }
        result.missing.at(index) = from.missing.at(index) && target.missing.at(index);
    }
    const bool no_alpha = from.missing[alpha_component] && target.missing[alpha_component];
    if (no_alpha) {
        from.alpha = 1.0;
        target.alpha = 1.0;
    } else if (from.missing[alpha_component]) {
        from.alpha = target.alpha;
    } else if (target.missing[alpha_component]) {
        target.alpha = from.alpha;
    }
    // The progress of a transition can be outside 0 to 1.
    const double alpha = std::clamp(mix_values(from.alpha, target.alpha, progress), 0.0, 1.0);
    result.alpha = no_alpha ? 0.0 : alpha;
    result.missing[alpha_component] = no_alpha;

    const double lightness_limit = full_lightness(method.space);
    // The hue is an angle, so it has no premultiplied form.
    const std::size_t hue = has_hue(method.space) ? hue_index(method.space) : result.values.size();
    for (std::size_t index = 0; index < result.values.size(); ++index) {
        double start = from.values.at(index);
        double end = target.values.at(index);
        if (result.missing.at(index)) {
            continue;
        }
        if (index == hue) {
            adjust_hues(start, end, method.hue);
            result.values.at(index) = wrapped_hue(mix_values(start, end, progress));
        } else if (alpha > 0.0) {
            double value = mix_values(start * from.alpha, end * target.alpha, progress);
            // As in Chrome, the premultiplied lightness has limits.
            if (index == 0 && lightness_limit > 0.0) {
                value = std::clamp(value, 0.0, lightness_limit);
            }
            result.values.at(index) = value / alpha;
        }
    }
    return result;
}

SpaceColor mix_colors(const SpaceColor& first, const SpaceColor& second,
                      const ColorMix& mix) noexcept {
    SpaceColor color = mix_colors(first, second, mix.progress, mix.method);
    color.alpha *= mix.alpha;
    const bool complete =
        std::ranges::none_of(color.missing, [](bool missing) noexcept { return missing; });
    if (complete && (color.space == ColorSpace::hsl || color.space == ColorSpace::hwb)) {
        return convert_color(color, ColorSpace::srgb);
    }
    return color;
}

} // namespace rakit::ui
