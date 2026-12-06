#include "core/user_agent_sheet.hpp"

#include <string_view>

namespace rakit::ui {

std::string_view user_agent_sheet() noexcept {
    return "head, title, meta, link, script, style, template { display: none }\n"
           "body { margin: 8px }\n"
           "p { margin: 1em 0 }\n"
           "h1 { font-size: 2em; margin: 0.67em 0 }\n"
           "h2 { font-size: 1.5em; margin: 0.83em 0 }\n"
           "h3 { font-size: 1.17em; margin: 1em 0 }\n"
           "h4 { margin: 1.33em 0 }\n"
           "h5 { font-size: 0.83em; margin: 1.67em 0 }\n"
           "h6 { font-size: 0.67em; margin: 2.33em 0 }\n"
           "ul, ol { margin: 1em 0; padding-left: 40px }\n"
           "ul ul, ul ol, ol ul, ol ol { margin-top: 0; margin-bottom: 0 }\n";
}

} // namespace rakit::ui
