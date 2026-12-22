#pragma once

#include "core/style.hpp"

#include <cstdint>
#include <string_view>

namespace rakit::ui {

enum class UnitKind : std::uint8_t {
    // Not a unit that the library knows.
    none,
    length,
    angle,
    time,
};

struct CssUnit {
    UnitKind kind = UnitKind::none;
    // The px, degrees or seconds in one unit.
    double factor = 0.0;
};

// The unit of a dimension, in any ASCII case. `context` gives the size of
// the units such as em and vw.
CssUnit find_unit(std::string_view name, const ValueContext& context) noexcept;

} // namespace rakit::ui
