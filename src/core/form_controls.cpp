#include "core/form_controls.hpp"

#include "core/dom.hpp"
#include "core/source_cursor.hpp"

namespace rakit::ui {

ControlType control_type(const Dom& dom, const Node& node) noexcept {
    if (node.kind != NodeKind::element || node.name_or_text != "input") {
        return ControlType::none;
    }
    const Attribute* type = dom.find_attribute(node, "type");
    if (type != nullptr && equals_ignoring_ascii_case(type->value, "checkbox")) {
        return ControlType::checkbox;
    }
    return ControlType::text;
}

} // namespace rakit::ui
