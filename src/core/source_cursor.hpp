#pragma once

#include "core/diagnostics.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace rakit::ui {

// UTF-8 (RFC 3629): a code point is a lead byte and 0 to 3 continuation
// bytes. Each continuation byte holds 6 bits of the code point.
constexpr std::uint32_t utf8_continuation_bits = 6;
constexpr std::uint32_t utf8_continuation_tag = 0x80U;
constexpr std::uint32_t utf8_continuation_payload = 0x3FU;
constexpr std::uint32_t utf8_continuation_tag_mask = 0xC0U;

// The largest code point and the UTF-16 surrogates, which are not characters.
constexpr char32_t max_code_point = 0x10FFFF;
constexpr char32_t first_surrogate = 0xD800;
constexpr char32_t last_surrogate = 0xDFFF;

inline bool is_utf8_continuation_byte(char character) noexcept {
    return (static_cast<unsigned char>(character) & utf8_continuation_tag_mask) ==
           utf8_continuation_tag;
}

// ASCII character classes and case. Markup and CSS names are ASCII, and
// they do not depend on the locale.
inline bool is_ascii_alpha(char character) noexcept {
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
}

inline bool is_ascii_digit(char character) noexcept {
    return character >= '0' && character <= '9';
}

inline bool is_white_space(char character) noexcept {
    return character == ' ' || character == '\t' || character == '\n' || character == '\r' ||
           character == '\f';
}

inline char to_ascii_lower(char character) noexcept {
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a')
                                                : character;
}

// Compares `text` with `lower`, which must be in ASCII lower case.
inline bool equals_ignoring_ascii_case(std::string_view text, std::string_view lower) noexcept {
    return std::ranges::equal(text, lower,
                              [](char left, char right) { return to_ascii_lower(left) == right; });
}

// Reads a source text from start to end and keeps the line and column of the
// next character.
class SourceCursor {
  public:
    explicit SourceCursor(std::string_view source,
                          SourcePosition start = {.line = 1, .column = 1}) noexcept
        : source_(source), position_(start) {}

    [[nodiscard]] bool at_end() const noexcept { return offset_ == source_.size(); }
    [[nodiscard]] char peek() const noexcept { return at_end() ? '\0' : source_[offset_]; }
    [[nodiscard]] SourcePosition position() const noexcept { return position_; }
    [[nodiscard]] std::string_view rest() const noexcept { return source_.substr(offset_); }

    void advance() noexcept {
        const char character = source_[offset_];
        ++offset_;
        if (character == '\n') {
            ++position_.line;
            position_.column = 1;
        } else if (!is_utf8_continuation_byte(character)) {
            // A UTF-8 continuation byte is part of the code point before it.
            ++position_.column;
        }
    }

    void advance(std::size_t count) noexcept {
        for (std::size_t i = 0; i < count; ++i) {
            advance();
        }
    }

    // The bytes of the next code point, or an empty view at the end.
    [[nodiscard]] std::string_view code_point() const noexcept {
        std::size_t end = offset_ + 1;
        while (end < source_.size() && is_utf8_continuation_byte(source_[end])) {
            ++end;
        }
        return at_end() ? std::string_view() : source_.substr(offset_, end - offset_);
    }

    // Moves past `text` when the source continues with it.
    bool consume(std::string_view text) noexcept {
        if (!rest().starts_with(text)) {
            return false;
        }
        advance(text.size());
        return true;
    }

  private:
    std::string_view source_;
    std::size_t offset_ = 0;
    SourcePosition position_;
};

} // namespace rakit::ui
