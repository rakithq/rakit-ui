#pragma once

#include "rakit_test.hpp"
#include "rakit_ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rakit::test {

// The ids of the elements that `selector` matches now, in document order and
// with one space between them, or "invalid" when the library does not read
// it.
inline std::string matches_of(rkui_context* context, rkui_document document,
                              std::string_view selector) {
    std::vector<rkui_element> found(256);
    std::size_t count = 0;
    if (rkui_document_query_selector_all(context, document, selector.data(), selector.size(),
                                         found.data(), found.size(), &count) != RKUI_OK) {
        return "invalid";
    }
    CHECK(count <= found.size());
    std::string ids;
    for (std::size_t index = 0; index < count && index < found.size(); ++index) {
        std::array<char, 16> text{};
        std::size_t length = 0;
        std::uint32_t has = 0;
        CHECK(rkui_element_get_attribute(context, found[index], "id", 2, text.data(), text.size(),
                                         &length, &has) == RKUI_OK);
        ids += (ids.empty() ? "" : " ") + std::string(text.data(), length);
    }
    return ids;
}

} // namespace rakit::test
