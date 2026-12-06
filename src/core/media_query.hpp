#pragma once

#include "core/array.hpp"
#include "core/css_tokenizer.hpp"
#include "core/diagnostics.hpp"
#include "core/error.hpp"
#include "core/style.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

enum class MediaNodeKind : std::uint8_t {
    // A comma list of queries: true when one query is true. An empty list is
    // true.
    list,
    // A media type: true for all and screen.
    type,
    all_of,
    any_of,
    negation,
    feature,
    // A part that the library does not know: a feature that it does not
    // support, or text in parentheses that is not a feature. It is neither
    // true nor false, and a query with it is false.
    unknown,
    // A query that is not valid: false.
    invalid,
};

enum class MediaFeatureName : std::uint8_t {
    width,
    height,
    aspect_ratio,
    resolution,
};

enum class MediaComparison : std::uint8_t {
    less,
    less_or_equal,
    greater,
    greater_or_equal,
    equal,
};

enum class MediaUnit : std::uint8_t {
    // A length in px, or a resolution in dppx, or a ratio as a number.
    fixed,
    // Lengths that depend on the viewport.
    viewport_width,
    viewport_height,
    viewport_min,
    viewport_max,
};

// One test of a feature: "feature comparison value".
struct MediaTest {
    MediaComparison comparison;
    // A length or a resolution, or the numerator of a ratio.
    float value;
    // The denominator of a ratio, or 1.
    float denominator;
    MediaUnit unit;
};

// A node of the tree of a media query list. The children of a node follow
// it as a linked list.
struct MediaNode {
    MediaNodeKind kind;
    // For a type: true when the type matches a screen.
    bool matches;
    MediaFeatureName feature;
    // The tests of a feature: 0 for the boolean form, such as "(width)",
    // and 2 for a range with two comparisons.
    std::uint8_t test_count;
    std::array<MediaTest, 2> tests;
    std::uint32_t first_child;
    std::uint32_t next_sibling;
};

constexpr std::uint32_t no_media_node = 0xFFFFFFFFU;

// Parses a media query list, such as "screen and (min-width: 600px)", from
// its tokens into `nodes`, and gives the index of its root node. Reports a
// warning for each query that is not valid and for each feature that the
// library does not support; these parts are false. `position` is the place
// for a warning about the full list. Gives Error::out_of_memory when the
// host has no memory.
std::expected<std::uint32_t, Error>
parse_media_query_list(std::span<const Token> tokens, SourcePosition position,
                       Array<MediaNode>& nodes, const DiagnosticSink& diagnostics) noexcept;

// True when the media query list at `root` matches the viewport.
bool media_matches(std::span<const MediaNode> nodes, std::uint32_t root,
                   const Viewport& viewport) noexcept;

} // namespace rakit::ui
