#pragma once

#include "core/diagnostics.hpp"
#include "core/utf8.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace rakit::ui {

// The offset of the first byte of `text` that does not start a valid UTF-8
// form, or npos when all of `text` is valid. A valid form is the shortest one
// for its code point, and is not a UTF-16 surrogate or above U+10FFFF.
inline std::size_t first_invalid_utf8(std::string_view text) noexcept {
    constexpr unsigned char two_byte_lead = 0xC2;
    constexpr unsigned char three_byte_lead = 0xE0;
    constexpr unsigned char four_byte_lead = 0xF0;
    constexpr unsigned char past_last_lead = 0xF5;
    constexpr unsigned char ascii_limit = 0x80;
    constexpr char32_t three_byte_start = 0x800;
    constexpr char32_t four_byte_start = 0x10000;
    // The bits of the code point in a lead byte of 2, 3 and 4 bytes.
    constexpr unsigned two_byte_payload = 0x1FU;
    constexpr unsigned three_byte_payload = 0x0FU;
    constexpr unsigned four_byte_payload = 0x07U;
    std::size_t offset = 0;
    while (offset < text.size()) {
        const auto lead = static_cast<unsigned char>(text[offset]);
        std::size_t length = 1;
        char32_t code_point = lead;
        char32_t minimum = 0;
        if (lead < ascii_limit) {
            ++offset;
            continue;
        }
        if (lead >= two_byte_lead && lead < three_byte_lead) {
            length = 2;
            code_point = lead & two_byte_payload;
            minimum = ascii_limit;
        } else if (lead >= three_byte_lead && lead < four_byte_lead) {
            length = 3;
            code_point = lead & three_byte_payload;
            minimum = three_byte_start;
        } else if (lead >= four_byte_lead && lead < past_last_lead) {
            length = 4;
            code_point = lead & four_byte_payload;
            minimum = four_byte_start;
        } else {
            return offset;
        }
        if (offset + length > text.size()) {
            return offset;
        }
        for (std::size_t index = 1; index < length; ++index) {
            const char byte = text[offset + index];
            if (!is_utf8_continuation_byte(byte)) {
                return offset;
            }
            code_point = (code_point << utf8_continuation_bits) |
                         (static_cast<unsigned char>(byte) & utf8_continuation_payload);
        }
        if (code_point < minimum || code_point > max_code_point ||
            (code_point >= first_surrogate && code_point <= last_surrogate)) {
            return offset;
        }
        offset += length;
    }
    return std::string_view::npos;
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

// Calls `visit` with each word of a list separated by white space, such as a
// class attribute, until `visit` gives true. Gives true when it did.
template <class Visit> bool any_word(std::string_view list, Visit visit) noexcept {
    std::size_t index = 0;
    while (index < list.size()) {
        while (index < list.size() && is_white_space(list[index])) {
            ++index;
        }
        const std::size_t first = index;
        while (index < list.size() && !is_white_space(list[index])) {
            ++index;
        }
        if (index != first && visit(list.substr(first, index - first))) {
            return true;
        }
    }
    return false;
}

inline bool is_hex_digit(char character) noexcept {
    const char lower = to_ascii_lower(character);
    return is_ascii_digit(character) || (lower >= 'a' && lower <= 'f');
}

// The value of a hex digit; `character` must be one.
inline std::uint32_t hex_digit_value(char character) noexcept {
    constexpr std::uint32_t value_of_hex_a = 10;
    if (is_ascii_digit(character)) {
        return static_cast<std::uint32_t>(character - '0');
    }
    return static_cast<std::uint32_t>(to_ascii_lower(character) - 'a') + value_of_hex_a;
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
        return at_end() ? std::string_view()
                        : source_.substr(offset_, utf8_form_length(source_, offset_));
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
