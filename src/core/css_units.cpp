#include "core/css_units.hpp"

#include "core/source_cursor.hpp"
#include "core/style.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace rakit::ui {
namespace {

struct UnitInfo {
    std::string_view name;
    UnitKind kind;
    // 0 for a unit that depends on the context.
    double factor;
};

constexpr double pixels_per_inch = 96.0;
constexpr double centimeters_per_inch = 2.54;
constexpr double points_per_inch = 72.0;
constexpr double picas_per_inch = 6.0;
constexpr double millimeters_per_centimeter = 10.0;
constexpr double quarters_per_centimeter = 40.0;
constexpr double degrees_per_grad = 0.9;
constexpr double degrees_per_radian = 57.29577951308232;
constexpr double degrees_per_turn = 360.0;
constexpr double milliseconds_per_second = 1000.0;

constexpr std::array<UnitInfo, 19> units = {
    UnitInfo{.name = "px", .kind = UnitKind::length, .factor = 1.0},
    UnitInfo{.name = "em", .kind = UnitKind::length, .factor = 0.0},
    UnitInfo{.name = "rem", .kind = UnitKind::length, .factor = 0.0},
    UnitInfo{.name = "vw", .kind = UnitKind::length, .factor = 0.0},
    UnitInfo{.name = "vh", .kind = UnitKind::length, .factor = 0.0},
    UnitInfo{.name = "vmin", .kind = UnitKind::length, .factor = 0.0},
    UnitInfo{.name = "vmax", .kind = UnitKind::length, .factor = 0.0},
    UnitInfo{.name = "in", .kind = UnitKind::length, .factor = pixels_per_inch},
    UnitInfo{
        .name = "cm",
        .kind = UnitKind::length,
        .factor = pixels_per_inch / centimeters_per_inch,
    },
    UnitInfo{
        .name = "mm",
        .kind = UnitKind::length,
        .factor = pixels_per_inch / centimeters_per_inch / millimeters_per_centimeter,
    },
    UnitInfo{
        .name = "q",
        .kind = UnitKind::length,
        .factor = pixels_per_inch / centimeters_per_inch / quarters_per_centimeter,
    },
    UnitInfo{.name = "pt", .kind = UnitKind::length, .factor = pixels_per_inch / points_per_inch},
    UnitInfo{.name = "pc", .kind = UnitKind::length, .factor = pixels_per_inch / picas_per_inch},
    UnitInfo{.name = "deg", .kind = UnitKind::angle, .factor = 1.0},
    UnitInfo{.name = "grad", .kind = UnitKind::angle, .factor = degrees_per_grad},
    UnitInfo{.name = "rad", .kind = UnitKind::angle, .factor = degrees_per_radian},
    UnitInfo{.name = "turn", .kind = UnitKind::angle, .factor = degrees_per_turn},
    UnitInfo{.name = "s", .kind = UnitKind::time, .factor = 1.0},
    UnitInfo{.name = "ms", .kind = UnitKind::time, .factor = 1.0 / milliseconds_per_second},
};

// The px in one unit of a length that depends on the context, such as em.
double context_unit(std::string_view unit, const ValueContext& context) noexcept {
    constexpr double hundred = 100.0;
    const auto width = static_cast<double>(context.viewport.width);
    const auto height = static_cast<double>(context.viewport.height);
    if (unit == "em") {
        return static_cast<double>(context.font_size);
    }
    if (unit == "rem") {
        return static_cast<double>(context.root_font_size);
    }
    if (unit == "vw") {
        return width / hundred;
    }
    if (unit == "vh") {
        return height / hundred;
    }
    if (unit == "vmin") {
        return std::min(width, height) / hundred;
    }
    return std::max(width, height) / hundred;
}

} // namespace

CssUnit find_unit(std::string_view name, const ValueContext& context) noexcept {
    for (const UnitInfo& unit : units) {
        if (equals_ignoring_ascii_case(name, unit.name)) {
            return CssUnit{
                .kind = unit.kind,
                .factor = unit.factor != 0.0 ? unit.factor : context_unit(unit.name, context),
            };
        }
    }
    return CssUnit{};
}

} // namespace rakit::ui
