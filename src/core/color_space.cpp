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
    .to_xyz = {{
        {0.4123907992659595, 0.35758433938387796, 0.1804807884018343},
        {0.21263900587151036, 0.7151686787677559, 0.07219231536073371},
        {0.01933081871559185, 0.11919477979462599, 0.9505321522496606},
    }},
    .from_xyz = {{
        {3.2409699419045213, -1.5373831775700935, -0.4986107602930033},
        {-0.9692436362808798, 1.8759675015077206, 0.04155505740717561},
        {0.05563007969699361, -0.20397695888897657, 1.0569715142428786},
    }},
};
constexpr RgbMatrices display_p3_matrices = {
    .to_xyz = {{
        {0.48657094864821626, 0.26566769316909294, 0.1982172852343625},
        {0.22897456406974884, 0.6917385218365062, 0.079286914093745},
        {0.0, 0.045113381858902575, 1.0439443689009757},
    }},
    .from_xyz = {{
        {2.4934969119414245, -0.9313836179191236, -0.40271078445071684},
        {-0.829488969561575, 1.7626640603183468, 0.02362468584194359},
        {0.035845830243784335, -0.07617238926804171, 0.9568845240076873},
    }},
};
constexpr RgbMatrices a98_rgb_matrices = {
    .to_xyz = {{
        {0.5766690429101308, 0.18555823790654627, 0.18822864623499472},
        {0.29734497525053616, 0.627363566255466, 0.07529145849399789},
        {0.027031361386412378, 0.07068885253582714, 0.9913375368376389},
    }},
    .from_xyz = {{
        {2.041587903810746, -0.5650069742788596, -0.3447313507783295},
        {-0.9692436362808798, 1.8759675015077206, 0.04155505740717561},
        {0.013444280632031024, -0.11836239223101824, 1.0151749943912054},
    }},
};
constexpr RgbMatrices prophoto_rgb_matrices = {
    .to_xyz = {{
        {0.755590742296921, 0.11271984265940525, 0.08214534209534541},
        {0.268321843578572, 0.7151152566617912, 0.016562899759636852},
        {0.0039159727624258015, -0.012933442836841814, 1.0980752208342945},
    }},
    .from_xyz = {{
        {1.4031904633774979, -0.22301514479051668, -0.1016066850741379},
        {-0.5262384021633072, 1.4816319629234644, 0.017018790272526882},
        {-0.011202265286221504, 0.018246403479621, 0.9112472274915048},
    }},
};
constexpr RgbMatrices rec2020_matrices = {
    .to_xyz = {{
        {0.6369580483012913, 0.14461690358620838, 0.16888097516417205},
        {0.26270021201126703, 0.677998071518871, 0.059301716469861945},
        {0.0, 0.028072693049087508, 1.0609850577107909},
    }},
    .from_xyz = {{
        {1.7166511879712676, -0.3556707837763924, -0.2533662813736598},
        {-0.666684351832489, 1.616481236634939, 0.01576854581391113},
        {0.017639857445310915, -0.042770613257808655, 0.942103121235474},
    }},
};

// The Bradford change between the white points D65 and D50 (CSS Color 4,
// section 11).
constexpr Matrix d50_to_d65 = {{
    {0.9554734214880752, -0.023098454948764523, 0.06325924320057066},
    {-0.028369709333863583, 1.0099953980813041, 0.021041441191917306},
    {0.012314014864481996, -0.02050764929889898, 1.330365926242124},
}};
constexpr Vector d50_white = {0.9642956764295676, 1.0, 0.8251046025104602};

// Oklab (CSS Color 4, section 9.2): XYZ to the cone responses, and their
// cube roots to Oklab.
constexpr Matrix lms_to_xyz = {{
    {1.2268798758459243, -0.5578149944602172, 0.2813910456659647},
    {-0.04057574521480089, 1.1122868032803173, -0.07171105806551643},
    {-0.07637293667466004, -0.42149333240224324, 1.5869240198367818},
}};
constexpr Matrix oklab_to_lms = {{
    {1.0, 0.396337777376175, 0.2158037573099136},
    {1.0, -0.10556134581565856, -0.06385417282581334},
    {1.0, -0.08948417752981182, -1.2914855480194094},
}};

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
            .matrices = &prophoto_rgb_matrices, .curve = nullptr, .power = prophoto_rgb_power};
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

Vector oklab_to_xyz(const Vector& oklab) noexcept {
    Vector lms = oklab_to_lms * oklab;
    for (double& value : lms) {
        value = value * value * value;
    }
    return lms_to_xyz * lms;
}

// Lightness, chroma and hue to lightness, a and b.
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
        return rgb_to_xyz(rgb_space(ColorSpace::srgb), hsl_to_srgb(values));
    case ColorSpace::hwb:
        return rgb_to_xyz(rgb_space(ColorSpace::srgb), hwb_to_srgb(values));
    default:
        return rgb_to_xyz(rgb_space(space), values);
    }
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

SpaceColor convert_color(const SpaceColor& color, ColorSpace space) noexcept {
    if (color.space == space) {
        return color;
    }
    SpaceColor result{.space = space, .values = {}, .alpha = color.alpha, .missing = {}};
    result.missing[alpha_component] = color.missing[alpha_component];
    if (space == ColorSpace::srgb && color.space == ColorSpace::hsl) {
        // hsl() and hwb() are sRGB in another form: no XYZ, so that their
        // channels have no rounding.
        result.values = hsl_to_srgb(color.values);
    } else if (space == ColorSpace::srgb && color.space == ColorSpace::hwb) {
        result.values = hwb_to_srgb(color.values);
    } else {
        result.values = xyz_to_rgb(rgb_space(space), to_xyz(color.space, color.values));
    }
    return result;
}

} // namespace rakit::ui
