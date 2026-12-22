#pragma once

#include <cstdint>

namespace rakit::ui {

enum class LengthType : std::uint8_t {
    pixels,
    percent,
    auto_value,
    none,
    normal,
    content,
    // The sizes of the content (CSS Sizing 3, section 3.2).
    min_content,
    max_content,
    fit_content,
    // Pixels plus a percentage, as calc(10% + 4px).
    mixed,
    // A formula with a percentage, as min(100%, 300px) (see LengthFormulas).
    formula,
    // A part of the free space of a grid, as 1fr. Only a column or a row has
    // it.
    fraction,
};

// A computed length: pixels, a percentage that layout resolves, or a
// keyword.
struct Length {
    // Pixels, a percentage or the factor of fr. 0 for a keyword. The pixels of
    // a mixed length.
    // The progress of a formula that mixes two lengths in a transition.
    float value = 0.0F;
    LengthType type = LengthType::pixels;
    // The number of a formula in the LengthFormulas of the style.
    std::uint16_t formula = 0;
    // The percentage of a mixed length.
    float percent = 0.0F;

    [[nodiscard]] bool is_auto() const noexcept { return type == LengthType::auto_value; }
    // True for a size that comes from the content: min-content, max-content
    // or fit-content.
    [[nodiscard]] bool is_content_size() const noexcept {
        return type == LengthType::min_content || type == LengthType::max_content ||
               type == LengthType::fit_content;
    }
    // True when the length needs its percentage basis.
    [[nodiscard]] bool has_percent() const noexcept {
        return type == LengthType::percent || type == LengthType::mixed ||
               type == LengthType::formula;
    }

    bool operator==(const Length&) const = default;
};

constexpr Length pixels(float value) noexcept {
    return Length{.value = value, .type = LengthType::pixels};
}

constexpr Length keyword_length(LengthType type) noexcept {
    return Length{.value = 0.0F, .type = type};
}

} // namespace rakit::ui
