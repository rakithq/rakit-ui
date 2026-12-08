#pragma once

#include "core/error.hpp"
#include "core/expression.hpp"
#include "rakit_ui.h"

#include <array>
#include <cstddef>
#include <expected>
#include <string_view>

namespace rakit::ui {

// The most bytes of a language of rkui_set_language. A BCP 47 tag is
// shorter in practice.
constexpr std::size_t max_language_size = 64;

// The lookup function of the host for data-l10n text, and the language that
// the function gets. The language has a fixed buffer, so a change of it never
// allocates.
class Localization {
  public:
    Localization() noexcept = default;
    explicit Localization(const rkui_localization& host) noexcept : host_(host) {}

    [[nodiscard]] bool has_lookup() const noexcept { return host_.lookup != nullptr; }

    // Sets the language. Gives Error::invalid_argument, and keeps the old
    // language, for an empty language or a language of more than
    // max_language_size bytes.
    std::expected<void, Error> set_language(std::string_view language) noexcept;

    // The text of `key` in the language, which stays valid until the next
    // call. Gives NotFound::not_found when the host has no lookup function or
    // no text for the key.
    [[nodiscard]] std::expected<std::string_view, NotFound>
    lookup(std::string_view key) const noexcept;

  private:
    rkui_localization host_{};
    std::array<char, max_language_size> language_{};
    std::size_t language_size_ = 0;
};

} // namespace rakit::ui
