#include "core/user_agent_sheet.hpp"

#include <string_view>

namespace rakit::ui {

std::string_view user_agent_sheet() noexcept {
    return "head, title, meta, link, script, style, template { display: none }\n"
           "html, body, div, p, h1, h2, h3, h4, h5, h6, ul, ol, li, section, header, nav, main, "
           "footer, article, aside, figure, figcaption, form, blockquote, pre, address, hr "
           "{ display: block }\n"
           "button, input { display: inline-block }\n"
           // Chrome's button style, but font-family inherits: the library
           // has no system fonts.
           "button { padding: 1px 6px; border: 2px outset #000; background-color: #efefef; "
           "color: #000; font-style: normal; font-weight: normal; font-size: 13.333333px; "
           "line-height: normal; letter-spacing: normal; text-align: center; text-shadow: none; "
           "box-sizing: border-box }\n"
           // 0x4d is the alpha 0.3.
           "button:disabled { color: #1010104d; background-color: #efefef4d; "
           "border-color: #7676764d }\n"
           // Chrome's text input style, but font-family inherits, as for
           // buttons. The size comes from the font (size_text_inputs). The
           // value shows on one line with its spaces, as in Chrome's inner
           // editor.
           "input { padding: 1px 2px; border: 2px inset #767676; background-color: #fff; "
           "color: #000; font-style: normal; font-weight: normal; font-size: 13.333333px; "
           "line-height: normal; letter-spacing: normal; text-align: start; "
           "text-shadow: none; white-space: pre }\n"
           "input[type=checkbox i], input[type=range i] { padding: 0; border: 0; "
           "background-color: transparent }\n"
           // Chrome draws a checkbox with its own look at this size.
           "input[type=checkbox i] { width: 13px; height: 13px; margin: 3px 3px 3px 4px; "
           "box-sizing: border-box }\n"
           "input[type=range i] { width: 129px; height: 16px; margin: 2px; "
           "box-sizing: border-box }\n"
           "b, strong { font-weight: bolder }\n"
           "i, em { font-style: italic }\n"
           "body { margin: 8px }\n"
           "p { margin: 1em 0 }\n"
           "pre { margin: 1em 0; white-space: pre }\n"
           "h1 { font-size: 2em; margin: 0.67em 0 }\n"
           "h1, h2, h3, h4, h5, h6 { font-weight: bold }\n"
           "h2 { font-size: 1.5em; margin: 0.83em 0 }\n"
           "h3 { font-size: 1.17em; margin: 1em 0 }\n"
           "h4 { margin: 1.33em 0 }\n"
           "h5 { font-size: 0.83em; margin: 1.67em 0 }\n"
           "h6 { font-size: 0.67em; margin: 2.33em 0 }\n"
           "ul, ol { margin: 1em 0; padding-left: 40px }\n"
           "ul ul, ul ol, ol ul, ol ol { margin-top: 0; margin-bottom: 0 }\n";
}

} // namespace rakit::ui
