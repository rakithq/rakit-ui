#pragma once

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

// The length of the UTF-8 form that starts at `offset`: the lead byte and the
// continuation bytes after it.
inline std::size_t utf8_form_length(std::string_view text, std::size_t offset) noexcept {
    std::size_t end = offset + 1;
    while (end < text.size() && is_utf8_continuation_byte(text[end])) {
        ++end;
    }
    return end - offset;
}

} // namespace rakit::ui
