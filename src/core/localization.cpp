#include "core/localization.hpp"

#include "core/error.hpp"
#include "core/expression.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <expected>
#include <string_view>

namespace rakit::ui {

std::expected<void, Error> Localization::set_language(std::string_view language) noexcept {
    if (language.empty() || language.size() > max_language_size) {
        return std::unexpected(Error::invalid_argument);
    }
    language.copy(language_.data(), language.size());
    language_size_ = language.size();
    return {};
}

std::expected<std::string_view, NotFound>
Localization::lookup(std::string_view key) const noexcept {
    if (host_.lookup == nullptr) {
        return std::unexpected(NotFound::not_found);
    }
    const char* text = nullptr;
    std::size_t text_length = 0;
    if (host_.lookup(host_.user_data, key.data(), key.size(), language_.data(), language_size_,
                     &text, &text_length) != RKUI_OK) {
        return std::unexpected(NotFound::not_found);
    }
    // A null text has no characters, whatever its length.
    if (text == nullptr) {
        return std::string_view();
    }
    return std::string_view(text, text_length);
}

} // namespace rakit::ui
