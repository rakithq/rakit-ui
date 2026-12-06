#include "core/media_query.hpp"

#include "core/array.hpp"
#include "core/css_tokenizer.hpp"
#include "core/diagnostics.hpp"
#include "core/error.hpp"
#include "core/source_cursor.hpp"
#include "core/style.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {
namespace {

// The deepest nesting of parentheses in a query. A deeper part is unknown,
// so that the parser stays inside a small stack.
constexpr int max_depth = 32;
// A part of a query that does not follow the grammar.
constexpr std::uint32_t syntax_error = no_media_node - 1;

constexpr double pixels_per_inch = 96.0;
constexpr double centimeters_per_inch = 2.54;

// The three results of a media condition (Media Queries 4, section 3).
enum class Truth : std::uint8_t {
    no,
    yes,
    unknown,
};

Truth truth_of(bool value) noexcept {
    return value ? Truth::yes : Truth::no;
}

struct FeatureInfo {
    std::string_view name;
    MediaFeatureName feature;
};

constexpr std::array<FeatureInfo, 4> features = {
    FeatureInfo{.name = "width", .feature = MediaFeatureName::width},
    FeatureInfo{.name = "height", .feature = MediaFeatureName::height},
    FeatureInfo{.name = "aspect-ratio", .feature = MediaFeatureName::aspect_ratio},
    FeatureInfo{.name = "resolution", .feature = MediaFeatureName::resolution},
};

const FeatureInfo* find_feature(std::string_view name) noexcept {
    for (const FeatureInfo& info : features) {
        if (equals_ignoring_ascii_case(name, info.name)) {
            return &info;
        }
    }
    return nullptr;
}

// Why a media feature value has no test: it is not a value of the feature.
enum class InvalidValue : std::uint8_t {
    not_supported,
};

bool is_delim(const Token& token, char character) noexcept {
    return token.type == TokenType::delim && token.value.size() == 1 && token.value[0] == character;
}

MediaComparison flipped(MediaComparison comparison) noexcept {
    switch (comparison) {
    case MediaComparison::less:
        return MediaComparison::greater;
    case MediaComparison::less_or_equal:
        return MediaComparison::greater_or_equal;
    case MediaComparison::greater:
        return MediaComparison::less;
    case MediaComparison::greater_or_equal:
        return MediaComparison::less_or_equal;
    case MediaComparison::equal:
        return MediaComparison::equal;
    }
    return comparison;
}

bool is_less(MediaComparison comparison) noexcept {
    return comparison == MediaComparison::less || comparison == MediaComparison::less_or_equal;
}

bool is_greater(MediaComparison comparison) noexcept {
    return comparison == MediaComparison::greater ||
           comparison == MediaComparison::greater_or_equal;
}

// A length in a media query. em and rem are the initial font size, 16px.
std::expected<MediaTest, InvalidValue> length_test(const Token& token) noexcept {
    MediaTest test{
        .comparison = MediaComparison::equal,
        .value = 0.0F,
        .denominator = 1.0F,
        .unit = MediaUnit::fixed,
    };
    if (token.type == TokenType::number && token.number == 0.0) {
        return test;
    }
    if (token.type != TokenType::dimension) {
        return std::unexpected(InvalidValue::not_supported);
    }
    struct Unit {
        std::string_view name;
        double factor;
        MediaUnit unit;
    };
    constexpr double points_per_inch = 72.0;
    constexpr double picas_per_inch = 6.0;
    constexpr double millimeters_per_centimeter = 10.0;
    constexpr double quarters_per_centimeter = 40.0;
    constexpr auto font_size = static_cast<double>(initial_font_size);
    constexpr std::array<Unit, 13> units = {
        Unit{.name = "px", .factor = 1.0, .unit = MediaUnit::fixed},
        Unit{.name = "em", .factor = font_size, .unit = MediaUnit::fixed},
        Unit{.name = "rem", .factor = font_size, .unit = MediaUnit::fixed},
        Unit{.name = "vw", .factor = 1.0, .unit = MediaUnit::viewport_width},
        Unit{.name = "vh", .factor = 1.0, .unit = MediaUnit::viewport_height},
        Unit{.name = "vmin", .factor = 1.0, .unit = MediaUnit::viewport_min},
        Unit{.name = "vmax", .factor = 1.0, .unit = MediaUnit::viewport_max},
        Unit{.name = "in", .factor = pixels_per_inch, .unit = MediaUnit::fixed},
        Unit{
            .name = "cm",
            .factor = pixels_per_inch / centimeters_per_inch,
            .unit = MediaUnit::fixed,
        },
        Unit{
            .name = "mm",
            .factor = pixels_per_inch / centimeters_per_inch / millimeters_per_centimeter,
            .unit = MediaUnit::fixed,
        },
        Unit{
            .name = "q",
            .factor = pixels_per_inch / centimeters_per_inch / quarters_per_centimeter,
            .unit = MediaUnit::fixed,
        },
        Unit{.name = "pt", .factor = pixels_per_inch / points_per_inch, .unit = MediaUnit::fixed},
        Unit{.name = "pc", .factor = pixels_per_inch / picas_per_inch, .unit = MediaUnit::fixed},
    };
    for (const Unit& unit : units) {
        if (equals_ignoring_ascii_case(token.value, unit.name)) {
            const double value = token.number * unit.factor;
            if (value < -static_cast<double>(max_length) ||
                value > static_cast<double>(max_length) || value != value) {
                return std::unexpected(InvalidValue::not_supported);
            }
            test.value = static_cast<float>(value);
            test.unit = unit.unit;
            return test;
        }
    }
    return std::unexpected(InvalidValue::not_supported);
}

// A resolution in dppx: dppx, x, dpi or dpcm.
std::expected<MediaTest, InvalidValue> resolution_test(const Token& token) noexcept {
    if (token.type != TokenType::dimension || !(token.number >= 0.0) ||
        !(token.number <= static_cast<double>(max_length))) {
        return std::unexpected(InvalidValue::not_supported);
    }
    double dppx = 0.0;
    if (equals_ignoring_ascii_case(token.value, "dppx") ||
        equals_ignoring_ascii_case(token.value, "x")) {
        dppx = token.number;
    } else if (equals_ignoring_ascii_case(token.value, "dpi")) {
        dppx = token.number / pixels_per_inch;
    } else if (equals_ignoring_ascii_case(token.value, "dpcm")) {
        dppx = token.number * centimeters_per_inch / pixels_per_inch;
    } else {
        return std::unexpected(InvalidValue::not_supported);
    }
    return MediaTest{
        .comparison = MediaComparison::equal,
        .value = static_cast<float>(dppx),
        .denominator = 1.0F,
        .unit = MediaUnit::fixed,
    };
}

bool is_ratio_number(const Token& token) noexcept {
    return token.type == TokenType::number && token.number >= 0.0 &&
           token.number <= static_cast<double>(max_length);
}

class MediaParser {
  public:
    MediaParser(std::span<const Token> tokens, Array<MediaNode>& nodes,
                const DiagnosticSink& diagnostics) noexcept
        : tokens_(tokens), nodes_(&nodes), diagnostics_(diagnostics) {}

    std::expected<std::uint32_t, Error> parse_list(SourcePosition position) noexcept {
        list_position_ = position;
        const std::uint32_t root = add(MediaNodeKind::list);
        std::size_t begin = 0;
        std::uint32_t last = no_media_node;
        if (skip_white_space(0, tokens_.size()) != tokens_.size()) {
            while (begin <= tokens_.size() && !out_of_memory_) {
                const std::size_t end = top_level_comma(begin);
                const std::uint32_t query = parse_query(begin, end);
                append(root, last, query);
                last = query;
                begin = end + 1;
            }
        }
        if (out_of_memory_) {
            return std::unexpected(Error::out_of_memory);
        }
        return root;
    }

  private:
    // Adds a node with no children, and gives its index. After a failure to
    // get memory, gives index 0 and sets out_of_memory_.
    std::uint32_t add(MediaNodeKind kind) noexcept {
        const auto index = static_cast<std::uint32_t>(nodes_->size());
        if (!nodes_->push_back(MediaNode{
                .kind = kind,
                .matches = false,
                .feature = MediaFeatureName::width,
                .test_count = 0,
                .tests = std::array<MediaTest, 2>(),
                .first_child = no_media_node,
                .next_sibling = no_media_node,
            })) {
            out_of_memory_ = true;
            return 0;
        }
        return index;
    }

    // Puts `child` after `last` in the children of `parent`.
    void append(std::uint32_t parent, std::uint32_t last, std::uint32_t child) noexcept {
        if (out_of_memory_) {
            return;
        }
        if (last == no_media_node) {
            (*nodes_)[parent].first_child = child;
        } else {
            (*nodes_)[last].next_sibling = child;
        }
    }

    [[nodiscard]] std::size_t skip_white_space(std::size_t index, std::size_t end) const noexcept {
        while (index < end && tokens_[index].type == TokenType::whitespace) {
            ++index;
        }
        return index;
    }

    // The index after a token, or after the block that it opens.
    [[nodiscard]] std::size_t after(std::size_t index, std::size_t end) const noexcept {
        return opens_block(tokens_[index].type) ? std::min(block_end(tokens_, index), end)
                                                : index + 1;
    }

    [[nodiscard]] std::size_t top_level_comma(std::size_t begin) const noexcept {
        std::size_t index = begin;
        while (index < tokens_.size() && tokens_[index].type != TokenType::comma) {
            index = after(index, tokens_.size());
        }
        return index;
    }

    // The source text of the tokens from `begin` to `end`, with no white
    // space at the ends.
    [[nodiscard]] MessageBuilder& append_text(MessageBuilder& message, std::size_t begin,
                                              std::size_t end) const noexcept {
        write_tokens(tokens_.subspan(begin, end - begin), message);
        return message;
    }

    [[nodiscard]] SourcePosition position_of(std::size_t index) const noexcept {
        return index < tokens_.size() ? tokens_[index].position : list_position_;
    }

    // A query of the list: a media condition, or a media type with an
    // optional condition. A query that does not follow the grammar never
    // matches, with a warning.
    std::uint32_t parse_query(std::size_t begin, std::size_t end) noexcept {
        const std::size_t first = skip_white_space(begin, end);
        const std::uint32_t query = first == end ? syntax_error : query_node(first, end);
        if (query != syntax_error) {
            return query;
        }
        MessageBuilder message;
        SourcePosition position = position_of(first);
        if (first == end) {
            message.append("the media query list has an empty query: it never matches");
            // An empty query has no token: give the place of the comma before
            // it, or after it for the first query.
            if (begin > 0) {
                position = position_of(begin - 1);
            }
        } else {
            message.append("the media query '");
            append_text(message, begin, end).append("' is not valid: it never matches");
        }
        diagnostics_.report(Severity::warning, position, message.view());
        return add(MediaNodeKind::invalid);
    }

    std::uint32_t query_node(std::size_t first, std::size_t end) noexcept {
        const Token& token = tokens_[first];
        if (token.type != TokenType::ident) {
            return condition(first, end, true, 0);
        }
        const bool negated = is_ident(token, "not");
        const bool only = is_ident(token, "only");
        std::size_t type = first;
        if (negated || only) {
            type = skip_white_space(first + 1, end);
            if (type == end || tokens_[type].type != TokenType::ident) {
                return negated ? condition(first, end, true, 0) : syntax_error;
            }
        }
        if (is_ident(tokens_[type], "not") || is_ident(tokens_[type], "only") ||
            is_ident(tokens_[type], "and") || is_ident(tokens_[type], "or") ||
            is_ident(tokens_[type], "layer")) {
            return syntax_error;
        }
        std::uint32_t result = add(MediaNodeKind::type);
        if (!out_of_memory_) {
            (*nodes_)[result].matches =
                is_ident(tokens_[type], "all") || is_ident(tokens_[type], "screen");
        }
        const std::size_t rest = skip_white_space(type + 1, end);
        if (rest != end) {
            if (!is_ident(tokens_[rest], "and")) {
                return syntax_error;
            }
            const std::uint32_t tail = condition(rest + 1, end, false, 0);
            if (tail == syntax_error) {
                return syntax_error;
            }
            const std::uint32_t both = add(MediaNodeKind::all_of);
            append(both, no_media_node, result);
            append(both, result, tail);
            result = both;
        }
        if (negated) {
            const std::uint32_t negation = add(MediaNodeKind::negation);
            append(negation, no_media_node, result);
            result = negation;
        }
        return result;
    }

    // A media condition: "not (...)", or parts in parentheses joined by
    // "and" or by "or" (not both).
    // NOLINTNEXTLINE(misc-no-recursion): max_depth limits the depth.
    std::uint32_t condition(std::size_t begin, std::size_t end, bool allow_or, int depth) noexcept {
        std::size_t index = skip_white_space(begin, end);
        if (index == end) {
            return syntax_error;
        }
        if (is_ident(tokens_[index], "not")) {
            const std::size_t part = skip_white_space(index + 1, end);
            if (part == end || skip_white_space(after(part, end), end) != end) {
                return syntax_error;
            }
            const std::uint32_t inner = in_parens(part, end, depth);
            if (inner == syntax_error) {
                return syntax_error;
            }
            const std::uint32_t negation = add(MediaNodeKind::negation);
            append(negation, no_media_node, inner);
            return negation;
        }
        std::uint32_t first = in_parens(index, end, depth);
        if (first == syntax_error) {
            return syntax_error;
        }
        index = skip_white_space(after(index, end), end);
        if (index == end) {
            return first;
        }
        const bool any = is_ident(tokens_[index], "or");
        if ((!any && !is_ident(tokens_[index], "and")) || (any && !allow_or)) {
            return syntax_error;
        }
        const std::uint32_t group = add(any ? MediaNodeKind::any_of : MediaNodeKind::all_of);
        append(group, no_media_node, first);
        std::uint32_t last = first;
        while (index != end) {
            if (!is_ident(tokens_[index], any ? "or" : "and")) {
                return syntax_error;
            }
            const std::size_t part = skip_white_space(index + 1, end);
            if (part == end) {
                return syntax_error;
            }
            const std::uint32_t next = in_parens(part, end, depth);
            if (next == syntax_error) {
                return syntax_error;
            }
            append(group, last, next);
            last = next;
            index = skip_white_space(after(part, end), end);
        }
        return group;
    }

    void warn_part(std::size_t index, std::size_t end, std::string_view prefix,
                   std::string_view suffix) const noexcept {
        MessageBuilder message;
        message.append(prefix);
        append_text(message, index, end).append(suffix);
        diagnostics_.report(Severity::warning, position_of(index), message.view());
    }

    // A part in parentheses: a condition or a feature. Text in parentheses
    // that is neither one, and a function, are unknown, with a warning.
    // NOLINTNEXTLINE(misc-no-recursion): max_depth limits the depth.
    std::uint32_t in_parens(std::size_t index, std::size_t end, int depth) noexcept {
        const Token& token = tokens_[index];
        if (token.type == TokenType::function) {
            warn_part(index, after(index, end), "the media condition '",
                      "' is not supported: it never matches");
            return add(MediaNodeKind::unknown);
        }
        if (token.type != TokenType::open_paren) {
            return syntax_error;
        }
        const std::size_t block = after(index, end);
        const std::size_t inner_end =
            tokens_[block - 1].type == TokenType::close_paren && block - 1 > index ? block - 1
                                                                                   : block;
        const std::size_t inner = skip_white_space(index + 1, inner_end);
        if (depth >= max_depth || inner == inner_end) {
            warn_part(index, block, "the media condition '",
                      "' is not supported: it never matches");
            return add(MediaNodeKind::unknown);
        }
        if (tokens_[inner].type == TokenType::open_paren || is_ident(tokens_[inner], "not")) {
            const std::uint32_t nested = condition(inner, inner_end, true, depth + 1);
            if (nested != syntax_error) {
                return nested;
            }
            warn_part(index, block, "the media condition '", "' is not valid: it never matches");
            return add(MediaNodeKind::unknown);
        }
        return feature(index, inner, inner_end);
    }

    // The tokens of a feature, with no white space. A comparison of two
    // characters, such as "<=", has no white space in it.
    struct FeatureTokens {
        static constexpr std::size_t capacity = 8;
        std::array<const Token*, capacity> items{};
        // True when white space comes before the token.
        std::array<bool, capacity> spaced{};
        std::size_t count = 0;
    };

    [[nodiscard]] bool collect(std::size_t begin, std::size_t end,
                               FeatureTokens& out) const noexcept {
        bool spaced = false;
        for (std::size_t index = begin; index < end; ++index) {
            if (tokens_[index].type == TokenType::whitespace) {
                spaced = true;
                continue;
            }
            if (out.count == FeatureTokens::capacity || opens_block(tokens_[index].type)) {
                return false;
            }
            out.items.at(out.count) = &tokens_[index];
            out.spaced.at(out.count) = spaced;
            ++out.count;
            spaced = false;
        }
        return true;
    }

    // A media feature: "(name)", "(name: value)" or a range such as
    // "(400px < width <= 800px)".
    std::uint32_t feature(std::size_t open, std::size_t begin, std::size_t end) noexcept {
        const std::size_t block = after(open, tokens_.size());
        FeatureTokens parts;
        if (!collect(begin, end, parts)) {
            warn_part(open, block, "the media condition '", "' is not valid: it never matches");
            return add(MediaNodeKind::unknown);
        }
        // The name is the first ident: a value is never an ident here.
        std::size_t name_index = 0;
        while (name_index < parts.count && parts.items.at(name_index)->type != TokenType::ident) {
            ++name_index;
        }
        if (name_index == parts.count) {
            warn_part(open, block, "the media condition '", "' is not valid: it never matches");
            return add(MediaNodeKind::unknown);
        }
        std::string_view name = parts.items.at(name_index)->value;
        MediaComparison prefix = MediaComparison::equal;
        const bool plain =
            name_index == 0 && parts.count > 1 && parts.items.at(1)->type == TokenType::colon;
        if (plain && name.size() > 4 && equals_ignoring_ascii_case(name.substr(0, 4), "min-")) {
            prefix = MediaComparison::greater_or_equal;
            name.remove_prefix(4);
        } else if (plain && name.size() > 4 &&
                   equals_ignoring_ascii_case(name.substr(0, 4), "max-")) {
            prefix = MediaComparison::less_or_equal;
            name.remove_prefix(4);
        }
        const FeatureInfo* info = find_feature(name);
        if (info == nullptr) {
            MessageBuilder message;
            message.append("the media feature '")
                .append(parts.items.at(name_index)->value)
                .append("' is not supported: it never matches");
            diagnostics_.report(Severity::warning, position_of(open), message.view());
            return add(MediaNodeKind::unknown);
        }
        MediaNode node{
            .kind = MediaNodeKind::feature,
            .matches = false,
            .feature = info->feature,
            .test_count = 0,
            .tests = std::array<MediaTest, 2>(),
            .first_child = no_media_node,
            .next_sibling = no_media_node,
        };
        bool valid = true;
        if (parts.count > 1) {
            valid = plain ? plain_tests(parts, prefix, node) : range_tests(parts, name_index, node);
        }
        if (!valid) {
            MessageBuilder message;
            message.append("the value of the media feature '")
                .append(info->name)
                .append("' is not valid: it never matches");
            diagnostics_.report(Severity::warning, position_of(open), message.view());
            return add(MediaNodeKind::unknown);
        }
        const std::uint32_t index = add(MediaNodeKind::feature);
        if (!out_of_memory_) {
            (*nodes_)[index] = node;
        }
        return index;
    }

    // Reads a value of the feature of `node` from `parts`, from `first` on,
    // and gives the index after it. A ratio has the form "16/9" or "2".
    [[nodiscard]] static std::size_t read_value(const FeatureTokens& parts, std::size_t first,
                                                const MediaNode& node, MediaTest& out) noexcept {
        if (first >= parts.count) {
            return 0;
        }
        const Token& token = *parts.items.at(first);
        if (node.feature == MediaFeatureName::aspect_ratio) {
            if (!is_ratio_number(token)) {
                return 0;
            }
            out = MediaTest{
                .comparison = MediaComparison::equal,
                .value = static_cast<float>(token.number),
                .denominator = 1.0F,
                .unit = MediaUnit::fixed,
            };
            if (first + 2 < parts.count + 1 && first + 1 < parts.count &&
                is_delim(*parts.items.at(first + 1), '/')) {
                if (first + 2 >= parts.count || !is_ratio_number(*parts.items.at(first + 2))) {
                    return 0;
                }
                out.denominator = static_cast<float>(parts.items.at(first + 2)->number);
                return first + 3;
            }
            return first + 1;
        }
        const std::expected<MediaTest, InvalidValue> test =
            node.feature == MediaFeatureName::resolution ? resolution_test(token)
                                                         : length_test(token);
        if (!test) {
            return 0;
        }
        out = *test;
        return first + 1;
    }

    // "name: value", with "min-" or "max-" before the name for a comparison.
    [[nodiscard]] static bool plain_tests(const FeatureTokens& parts, MediaComparison comparison,
                                          MediaNode& node) noexcept {
        MediaTest test{};
        if (read_value(parts, 2, node, test) != parts.count) {
            return false;
        }
        test.comparison = comparison;
        node.tests[0] = test;
        node.test_count = 1;
        return true;
    }

    // Reads a comparison: "<", "<=", ">", ">=" or "=". Gives the index after
    // it, or 0.
    [[nodiscard]] static std::size_t read_comparison(const FeatureTokens& parts, std::size_t index,
                                                     MediaComparison& out) noexcept {
        if (index >= parts.count) {
            return 0;
        }
        const Token& token = *parts.items.at(index);
        if (is_delim(token, '=')) {
            out = MediaComparison::equal;
            return index + 1;
        }
        const bool less = is_delim(token, '<');
        if (!less && !is_delim(token, '>')) {
            return 0;
        }
        const bool with_equal = index + 1 < parts.count &&
                                is_delim(*parts.items.at(index + 1), '=') &&
                                !parts.spaced.at(index + 1);
        if (less) {
            out = with_equal ? MediaComparison::less_or_equal : MediaComparison::less;
        } else {
            out = with_equal ? MediaComparison::greater_or_equal : MediaComparison::greater;
        }
        return index + (with_equal ? 2 : 1);
    }

    // "name < value", "value < name" or "value < name < value".
    [[nodiscard]] static bool range_tests(const FeatureTokens& parts, std::size_t name_index,
                                          MediaNode& node) noexcept {
        MediaComparison comparison = MediaComparison::equal;
        if (name_index == 0) {
            const std::size_t value = read_comparison(parts, 1, comparison);
            MediaTest test{};
            if (value == 0 || read_value(parts, value, node, test) != parts.count) {
                return false;
            }
            test.comparison = comparison;
            node.tests[0] = test;
            node.test_count = 1;
            return true;
        }
        MediaTest left{};
        const std::size_t after_left = read_value(parts, 0, node, left);
        if (after_left == 0 || read_comparison(parts, after_left, comparison) != name_index) {
            return false;
        }
        left.comparison = flipped(comparison);
        node.tests[0] = left;
        node.test_count = 1;
        if (name_index + 1 == parts.count) {
            return true;
        }
        // Two comparisons go the same way, and "=" is not one of them.
        MediaComparison second = MediaComparison::equal;
        const std::size_t value = read_comparison(parts, name_index + 1, second);
        MediaTest right{};
        if (value == 0 || read_value(parts, value, node, right) != parts.count ||
            !((is_less(comparison) && is_less(second)) ||
              (is_greater(comparison) && is_greater(second)))) {
            return false;
        }
        right.comparison = second;
        node.tests[1] = right;
        node.test_count = 2;
        return true;
    }

    std::span<const Token> tokens_;
    Array<MediaNode>* nodes_;
    DiagnosticSink diagnostics_;
    // The place of the list, for a warning about a part with no tokens.
    SourcePosition list_position_{.line = 0, .column = 0};
    bool out_of_memory_ = false;
};

bool compare(double actual, MediaComparison comparison, double expected) noexcept {
    switch (comparison) {
    case MediaComparison::less:
        return actual < expected;
    case MediaComparison::less_or_equal:
        return actual <= expected;
    case MediaComparison::greater:
        return actual > expected;
    case MediaComparison::greater_or_equal:
        return actual >= expected;
    case MediaComparison::equal:
        return actual == expected;
    }
    return false;
}

double length_in_pixels(const MediaTest& test, const Viewport& viewport) noexcept {
    constexpr double hundred = 100.0;
    const auto width = static_cast<double>(viewport.width);
    const auto height = static_cast<double>(viewport.height);
    const auto value = static_cast<double>(test.value);
    switch (test.unit) {
    case MediaUnit::fixed:
        return value;
    case MediaUnit::viewport_width:
        return value * width / hundred;
    case MediaUnit::viewport_height:
        return value * height / hundred;
    case MediaUnit::viewport_min:
        return value * std::min(width, height) / hundred;
    case MediaUnit::viewport_max:
        return value * std::max(width, height) / hundred;
    }
    return value;
}

bool feature_matches(const MediaNode& node, const Viewport& viewport) noexcept {
    const auto width = static_cast<double>(viewport.width);
    const auto height = static_cast<double>(viewport.height);
    const auto ratio = static_cast<double>(viewport.pixel_ratio);
    if (node.test_count == 0) {
        // The boolean form is true when the value is not zero.
        switch (node.feature) {
        case MediaFeatureName::width:
            return width != 0.0;
        case MediaFeatureName::height:
            return height != 0.0;
        case MediaFeatureName::aspect_ratio:
            return width != 0.0 && height != 0.0;
        case MediaFeatureName::resolution:
            return ratio != 0.0;
        }
    }
    for (std::size_t index = 0; index < node.test_count; ++index) {
        const MediaTest& test = node.tests.at(index);
        bool matches = false;
        switch (node.feature) {
        case MediaFeatureName::width:
            matches = compare(width, test.comparison, length_in_pixels(test, viewport));
            break;
        case MediaFeatureName::height:
            matches = compare(height, test.comparison, length_in_pixels(test, viewport));
            break;
        case MediaFeatureName::aspect_ratio:
            // width / height against value / denominator, with no division.
            matches = compare(width * static_cast<double>(test.denominator), test.comparison,
                              height * static_cast<double>(test.value));
            break;
        case MediaFeatureName::resolution:
            matches = compare(ratio, test.comparison, static_cast<double>(test.value));
            break;
        }
        if (!matches) {
            return false;
        }
    }
    return true;
}

// NOLINTNEXTLINE(misc-no-recursion): the parser limits the depth of the tree.
Truth evaluate(std::span<const MediaNode> nodes, std::uint32_t index,
               const Viewport& viewport) noexcept {
    const MediaNode& node = nodes[index];
    switch (node.kind) {
    case MediaNodeKind::list: {
        if (node.first_child == no_media_node) {
            return Truth::yes;
        }
        for (std::uint32_t child = node.first_child; child != no_media_node;
             child = nodes[child].next_sibling) {
            if (evaluate(nodes, child, viewport) == Truth::yes) {
                return Truth::yes;
            }
        }
        return Truth::no;
    }
    case MediaNodeKind::type:
        return truth_of(node.matches);
    case MediaNodeKind::all_of:
    case MediaNodeKind::any_of: {
        const bool all = node.kind == MediaNodeKind::all_of;
        Truth result = all ? Truth::yes : Truth::no;
        for (std::uint32_t child = node.first_child; child != no_media_node;
             child = nodes[child].next_sibling) {
            const Truth part = evaluate(nodes, child, viewport);
            if (part == (all ? Truth::no : Truth::yes)) {
                return part;
            }
            if (part == Truth::unknown) {
                result = Truth::unknown;
            }
        }
        return result;
    }
    case MediaNodeKind::negation: {
        const Truth inner = evaluate(nodes, node.first_child, viewport);
        if (inner == Truth::unknown) {
            return Truth::unknown;
        }
        return inner == Truth::yes ? Truth::no : Truth::yes;
    }
    case MediaNodeKind::feature:
        return truth_of(feature_matches(node, viewport));
    case MediaNodeKind::unknown:
        return Truth::unknown;
    case MediaNodeKind::invalid:
        return Truth::no;
    }
    return Truth::no;
}

} // namespace

std::expected<std::uint32_t, Error>
parse_media_query_list(std::span<const Token> tokens, SourcePosition position,
                       Array<MediaNode>& nodes, const DiagnosticSink& diagnostics) noexcept {
    return MediaParser(tokens, nodes, diagnostics).parse_list(position);
}

bool media_matches(std::span<const MediaNode> nodes, std::uint32_t root,
                   const Viewport& viewport) noexcept {
    // A query that is unknown is false.
    return evaluate(nodes, root, viewport) == Truth::yes;
}

} // namespace rakit::ui
