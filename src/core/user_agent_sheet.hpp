#pragma once

#include <string_view>

namespace rakit::ui {

// The built-in style sheet: the default styles of a browser for the
// properties that the library supports (HTML, section 15.3). Author styles
// come after it in the cascade.
std::string_view user_agent_sheet() noexcept;

} // namespace rakit::ui
