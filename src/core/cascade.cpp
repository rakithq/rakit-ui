#include "core/cascade.hpp"

#include "core/array.hpp"
#include "core/css_parser.hpp"
#include "core/css_tokenizer.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/source_cursor.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

// A var() can give a value with many tokens, and the value of a variable can
// hold more var() calls. These limits stop a small file that makes a very
// large value or a very deep call chain on the stack: the depth of var()
// calls in fallbacks, and the length of a chain of variables of one element
// that the cascade resolves one inside the other. A variable that is already
// resolved does not add to the chain, so a chain longer than the limit works
// when its variables come in the order of use.
constexpr std::size_t max_substituted_tokens = 10000;
constexpr int max_substitution_depth = 32;
constexpr int max_variable_chain = 128;

// The token count of a custom property that has no value: it was in a cycle,
// or a var() in it had no value.
constexpr std::uint32_t missing_value = std::numeric_limits<std::uint32_t>::max();

bool is_ident(const Token& token, std::string_view lower) noexcept {
    return token.type == TokenType::ident && equals_ignoring_ascii_case(token.value, lower);
}

enum class Keyword : std::uint8_t {
    none,
    inherit,
    initial,
    unset,
};

Keyword css_wide_keyword(std::span<const Token> value) noexcept {
    if (value.size() != 1) {
        return Keyword::none;
    }
    if (is_ident(value[0], "inherit")) {
        return Keyword::inherit;
    }
    if (is_ident(value[0], "initial")) {
        return Keyword::initial;
    }
    if (is_ident(value[0], "unset")) {
        return Keyword::unset;
    }
    return Keyword::none;
}

// True when the class attribute `classes` has `name` in its list, which is
// separated by white space.
bool has_class(std::string_view classes, std::string_view name) noexcept {
    std::size_t index = 0;
    while (index < classes.size()) {
        while (index < classes.size() && is_white_space(classes[index])) {
            ++index;
        }
        const std::size_t first = index;
        while (index < classes.size() && !is_white_space(classes[index])) {
            ++index;
        }
        if (classes.substr(first, index - first) == name) {
            return true;
        }
    }
    return false;
}

// Why a value has no result after var() substitution.
enum class SubstitutionFailure : std::uint8_t {
    // A var() names a variable with no value, and has no fallback.
    no_value,
    // The value depends on itself through var() calls. Then the custom
    // properties in the cycle have no value, also when a var() has a
    // fallback (CSS Variables 1, section 2.3).
    cycle,
    // A var() is not var(--name) or var(--name, fallback).
    invalid_var,
    // The value is too long, or the var() calls are too deep.
    too_large,
};

// One declaration that applies to the element: it comes from a rule whose
// selector matches, or from the style attribute.
struct Candidate {
    const Declaration* declaration;
    // The token list of the declaration.
    std::span<const Token> tokens;
    // The sheet of the declaration, or the sheet count for the style
    // attribute.
    std::uint32_t source;
    // The index of the declaration in all declarations, for the warning
    // flags.
    std::uint32_t declaration_number;
    // The cascade order: a candidate with a larger key wins. From the high
    // bits: important, style attribute, specificity, place in the sheets.
    std::uint64_t key;
};

// The state of a custom property of the current element during var()
// substitution.
enum class ResolveState : std::uint8_t {
    pending,
    resolving,
    done,
};

struct CustomWinner {
    std::uint32_t candidate;
    // The index of the custom property in the custom property list.
    std::uint32_t entry;
    ResolveState state;
};

// The value of a variable, or why it has none.
using VariableValue = std::expected<std::span<const Token>, SubstitutionFailure>;

// The parts of a var() call.
struct VarCall {
    std::string_view name;
    bool has_fallback;
    std::span<const Token> fallback;
    // The index after the call.
    std::size_t end;
};

// Reads the var() call whose function token is value[index]: var(--name) or
// var(--name, fallback).
std::expected<VarCall, SubstitutionFailure> read_var(std::span<const Token> value,
                                                     std::size_t index) noexcept {
    const std::size_t end = block_end(value, index);
    const std::size_t inner_end =
        value[end - 1].type == TokenType::close_paren && end - 1 > index ? end - 1 : end;
    std::size_t position = index + 1;
    const auto skip_white_space = [&] noexcept {
        while (position < inner_end && value[position].type == TokenType::whitespace) {
            ++position;
        }
    };
    skip_white_space();
    if (position == inner_end || value[position].type != TokenType::ident ||
        !value[position].value.starts_with("--")) {
        return std::unexpected(SubstitutionFailure::invalid_var);
    }
    VarCall call{.name = value[position].value, .has_fallback = false, .fallback = {}, .end = end};
    ++position;
    skip_white_space();
    if (position == inner_end) {
        return call;
    }
    if (value[position].type != TokenType::comma) {
        return std::unexpected(SubstitutionFailure::invalid_var);
    }
    call.has_fallback = true;
    call.fallback = value.subspan(position + 1, inner_end - position - 1);
    return call;
}

class Cascader {
  public:
    Cascader(const Dom& dom, const InlineStyles& inline_styles,
             std::span<const StyleSheetInput> sheets, const DiagnosticSink& inline_diagnostics,
             const HostAllocator& allocator) noexcept
        : dom_(&dom), inline_styles_(&inline_styles), sheets_(sheets),
          inline_diagnostics_(inline_diagnostics), allocator_(allocator),
          styles_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          custom_properties_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          tokens_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          candidates_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          custom_winners_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          scratch_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          first_declaration_numbers_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          reported_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    std::expected<ComputedStyles, Error> run() noexcept {
        const std::span<const Node> nodes = dom_->nodes();
        if (const std::expected<void, Error> prepared = prepare(); !prepared) {
            return std::unexpected(prepared.error());
        }
        if (const std::expected<void, Error> reserved = styles_.reserve(nodes.size()); !reserved) {
            return std::unexpected(reserved.error());
        }
        for (NodeIndex index = 0; index < nodes.size(); ++index) {
            styles_.push_back_within_capacity(Style{});
            if (nodes[index].kind != NodeKind::element) {
                continue;
            }
            if (const std::expected<void, Error> computed = compute(index); !computed) {
                return std::unexpected(computed.error());
            }
        }
        return ComputedStyles(std::move(styles_), std::move(custom_properties_),
                              std::move(tokens_));
    }

  private:
    // Numbers each declaration of the sheets and the style attributes, so
    // that each one gives its warning only once, not once for each element.
    std::expected<void, Error> prepare() noexcept {
        std::uint32_t count = 0;
        if (const std::expected<void, Error> reserved =
                first_declaration_numbers_.reserve(sheets_.size() + 1);
            !reserved) {
            return reserved;
        }
        for (const StyleSheetInput& input : sheets_) {
            first_declaration_numbers_.push_back_within_capacity(count);
            count += static_cast<std::uint32_t>(input.sheet->declarations().size());
        }
        first_declaration_numbers_.push_back_within_capacity(count);
        const std::size_t inline_count = inline_styles_->declaration_count();
        if (const std::expected<void, Error> reserved = reported_.reserve(count + inline_count);
            !reserved) {
            return reserved;
        }
        for (std::size_t index = 0; index < count + inline_count; ++index) {
            reported_.push_back_within_capacity(0);
        }
        return {};
    }

    [[nodiscard]] const Node& node(NodeIndex index) const noexcept { return dom_->nodes()[index]; }

    [[nodiscard]] bool matches_compound(const StyleSheet& sheet, const Compound& compound,
                                        NodeIndex index) const noexcept {
        const Node& element = node(index);
        for (const SimpleSelector& simple :
             sheet.simple_selectors().subspan(compound.first_simple, compound.simple_count)) {
            switch (simple.kind) {
            case SimpleSelectorKind::universal:
                break;
            case SimpleSelectorKind::type:
                // Element names are in lower case, and type selectors do not
                // depend on ASCII case.
                if (!equals_ignoring_ascii_case(simple.name, element.name_or_text)) {
                    return false;
                }
                break;
            case SimpleSelectorKind::id: {
                const Attribute* id_attribute = dom_->find_attribute(element, "id");
                if (id_attribute == nullptr || id_attribute->value != simple.name) {
                    return false;
                }
                break;
            }
            case SimpleSelectorKind::class_name: {
                const Attribute* classes = dom_->find_attribute(element, "class");
                if (classes == nullptr || !has_class(classes->value, simple.name)) {
                    return false;
                }
                break;
            }
            }
        }
        return true;
    }

    // Matches the compounds from right to left. After a failed child
    // combinator, the search goes back only to the last descendant
    // combinator: a chain of child combinators is fixed, so a match higher
    // up can only start at a higher ancestor there. This needs no recursion,
    // and its time grows only with depth times compounds.
    [[nodiscard]] bool matches(const StyleSheet& sheet, const Selector& selector,
                               NodeIndex index) const noexcept {
        const std::span<const Compound> compounds =
            sheet.compounds().subspan(selector.first_compound, selector.compound_count);
        if (!matches_compound(sheet, compounds[0], index)) {
            return false;
        }
        std::size_t current = 0;
        NodeIndex matched = index;
        // The compound after the last descendant combinator, and the
        // ancestor that it matched.
        std::size_t retry_compound = 0;
        NodeIndex retry_node = no_node;
        while (current + 1 < compounds.size()) {
            if (compounds[current].combinator == Combinator::child) {
                const NodeIndex parent = node(matched).parent;
                if (parent != no_node && matches_compound(sheet, compounds[current + 1], parent)) {
                    matched = parent;
                    ++current;
                    continue;
                }
                if (retry_node == no_node) {
                    return false;
                }
                // Look for the compound after the descendant combinator
                // higher up than the last match.
                current = retry_compound - 1;
                matched = retry_node;
            }
            NodeIndex ancestor = node(matched).parent;
            while (ancestor != no_node &&
                   !matches_compound(sheet, compounds[current + 1], ancestor)) {
                ancestor = node(ancestor).parent;
            }
            if (ancestor == no_node) {
                return false;
            }
            matched = ancestor;
            ++current;
            retry_compound = current;
            retry_node = ancestor;
        }
        return true;
    }

    std::expected<void, Error> collect(NodeIndex index) noexcept {
        candidates_.clear();
        constexpr unsigned important_bit = 63;
        constexpr unsigned inline_bit = 62;
        constexpr unsigned specificity_shift = 32;
        for (std::uint32_t source = 0; source < sheets_.size(); ++source) {
            const StyleSheet& sheet = *sheets_[source].sheet;
            for (const Rule& rule : sheet.rules()) {
                // The specificity of a selector list is the largest one of
                // the selectors that match.
                bool matched = false;
                std::uint32_t specificity = 0;
                for (const Selector& selector :
                     sheet.selectors().subspan(rule.first_selector, rule.selector_count)) {
                    if ((!matched || selector.specificity > specificity) &&
                        matches(sheet, selector, index)) {
                        matched = true;
                        specificity = selector.specificity;
                    }
                }
                if (!matched) {
                    continue;
                }
                for (std::uint32_t number = rule.first_declaration;
                     number < rule.first_declaration + rule.declaration_count; ++number) {
                    const Declaration& declaration = sheet.declarations()[number];
                    const std::uint32_t order = first_declaration_numbers_[source] + number;
                    if (const std::expected<void, Error> added = candidates_.push_back(Candidate{
                            .declaration = &declaration,
                            .tokens = sheet.tokens(),
                            .source = source,
                            .declaration_number = order,
                            .key = (std::uint64_t{declaration.important} << important_bit) |
                                   (std::uint64_t{specificity} << specificity_shift) | order,
                        });
                        !added) {
                        return added;
                    }
                }
            }
        }
        const std::span<const Declaration> inline_declarations =
            inline_styles_->declarations(index);
        const std::uint32_t inline_first =
            first_declaration_numbers_[sheets_.size()] + inline_styles_->first_declaration(index);
        for (std::uint32_t number = 0; number < inline_declarations.size(); ++number) {
            const Declaration& declaration = inline_declarations[number];
            if (const std::expected<void, Error> added = candidates_.push_back(Candidate{
                    .declaration = &declaration,
                    .tokens = inline_styles_->tokens(),
                    .source = static_cast<std::uint32_t>(sheets_.size()),
                    .declaration_number = inline_first + number,
                    .key = (std::uint64_t{declaration.important} << important_bit) |
                           (std::uint64_t{1} << inline_bit) | number,
                });
                !added) {
                return added;
            }
        }
        return {};
    }

    void warn(const Candidate& candidate, std::string_view message) noexcept {
        std::uint8_t& reported = reported_[candidate.declaration_number];
        if (reported != 0) {
            return;
        }
        reported = 1;
        const DiagnosticSink& sink = candidate.source < sheets_.size()
                                         ? sheets_[candidate.source].diagnostics
                                         : inline_diagnostics_;
        sink.report(Severity::warning, candidate.declaration->position, message);
    }

    static std::span<const Token> value_of(const Candidate& candidate) noexcept {
        return candidate.tokens.subspan(candidate.declaration->first_token,
                                        candidate.declaration->token_count);
    }

    // The value of the custom property `name` of the current element, with
    // its var() calls replaced. Resolves the property first when it is a
    // declaration of this element that is not resolved yet.
    // NOLINTNEXTLINE(misc-no-recursion): substitute() limits the depth.
    VariableValue variable(std::string_view name) noexcept {
        for (CustomWinner& winner : custom_winners_.span()) {
            const CustomProperty& entry = custom_properties_[winner.entry];
            if (entry.name != name) {
                continue;
            }
            if (winner.state == ResolveState::resolving) {
                // The resolve calls up to the one of this property are the
                // cycle.
                cycle_start_ = &winner;
                return std::unexpected(SubstitutionFailure::cycle);
            }
            if (winner.state == ResolveState::pending) {
                if (const std::expected<void, Error> resolved = resolve(winner); !resolved) {
                    out_of_memory_ = true;
                    return std::unexpected(SubstitutionFailure::too_large);
                }
                if (cycle_start_ != nullptr) {
                    // This property is in a cycle that started in a caller.
                    return std::unexpected(SubstitutionFailure::cycle);
                }
            }
            break;
        }
        for (const CustomProperty& entry :
             custom_properties_.span().subspan(first_entry_, entry_count_)) {
            if (entry.name == name) {
                if (entry.token_count == missing_value) {
                    return std::unexpected(SubstitutionFailure::no_value);
                }
                return tokens_.span().subspan(entry.first_token, entry.token_count);
            }
        }
        return std::unexpected(SubstitutionFailure::no_value);
    }

    // Appends `value` to `out`, with each var() replaced by the value of its
    // variable or its fallback.
    // NOLINTNEXTLINE(misc-no-recursion): max_substitution_depth limits the depth.
    std::expected<void, SubstitutionFailure> substitute(std::span<const Token> value,
                                                        Array<Token>& out) noexcept {
        if (++depth_ > max_substitution_depth) {
            --depth_;
            return std::unexpected(SubstitutionFailure::too_large);
        }
        const std::expected<void, SubstitutionFailure> result = substitute_tokens(value, out);
        --depth_;
        return result;
    }

    // NOLINTNEXTLINE(misc-no-recursion): substitute() limits the depth.
    std::expected<void, SubstitutionFailure> substitute_tokens(std::span<const Token> value,
                                                               Array<Token>& out) noexcept {
        std::size_t index = 0;
        while (index < value.size()) {
            const Token& token = value[index];
            if (token.type != TokenType::function ||
                !equals_ignoring_ascii_case(token.value, "var")) {
                if (!out.push_back(token)) {
                    out_of_memory_ = true;
                    return std::unexpected(SubstitutionFailure::too_large);
                }
                ++index;
                continue;
            }
            const std::expected<VarCall, SubstitutionFailure> call = read_var(value, index);
            if (!call) {
                return std::unexpected(call.error());
            }
            if (const std::expected<void, SubstitutionFailure> used = use_var(*call, out); !used) {
                return used;
            }
            if (out.size() > max_substituted_tokens) {
                return std::unexpected(SubstitutionFailure::too_large);
            }
            index = call->end;
        }
        return {};
    }

    // Appends the value of the variable of a var() call to `out`, or its
    // fallback when the variable has no value.
    // NOLINTNEXTLINE(misc-no-recursion): substitute() limits the depth.
    std::expected<void, SubstitutionFailure> use_var(const VarCall& call,
                                                     Array<Token>& out) noexcept {
        const VariableValue found = variable(call.name);
        if (out_of_memory_) {
            return std::unexpected(SubstitutionFailure::too_large);
        }
        if (found) {
            if (!out.append(*found)) {
                out_of_memory_ = true;
                return std::unexpected(SubstitutionFailure::too_large);
            }
            return {};
        }
        if (found.error() == SubstitutionFailure::cycle) {
            return std::unexpected(SubstitutionFailure::cycle);
        }
        if (call.has_fallback) {
            return substitute(call.fallback, out);
        }
        missing_ = call.name;
        return std::unexpected(found.error());
    }

    // Replaces the var() calls of a custom property of the current element,
    // and stores the result in the token list. A failure gives the property
    // no value.
    // NOLINTNEXTLINE(misc-no-recursion): substitute() limits the depth.
    std::expected<void, Error> resolve(CustomWinner& winner) noexcept {
        winner.state = ResolveState::resolving;
        const Candidate& candidate = candidates_[winner.candidate];
        Array<Token> value(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
        // The value of this variable starts a new count of fallback depth.
        const int outer_depth = std::exchange(depth_, 0);
        ++chain_length_;
        const std::expected<void, SubstitutionFailure> substituted =
            chain_length_ > max_variable_chain ? std::expected<void, SubstitutionFailure>(
                                                     std::unexpect, SubstitutionFailure::too_large)
                                               : substitute(value_of(candidate), value);
        --chain_length_;
        depth_ = outer_depth;
        if (out_of_memory_) {
            return std::unexpected(Error::out_of_memory);
        }
        CustomProperty& entry = custom_properties_[winner.entry];
        winner.state = ResolveState::done;
        if (!substituted) {
            entry.token_count = missing_value;
            report_failure(candidate, substituted.error());
            if (cycle_start_ == &winner) {
                // The cycle ends here. A property that uses this one is not
                // in the cycle, so its var() can use a fallback.
                cycle_start_ = nullptr;
            }
            return {};
        }
        entry.first_token = static_cast<std::uint32_t>(tokens_.size());
        entry.token_count = static_cast<std::uint32_t>(value.size());
        // Without white space at the start and the end, as the value of a
        // declaration.
        std::size_t first = 0;
        std::size_t last = value.size();
        while (first < last && value[first].type == TokenType::whitespace) {
            ++first;
        }
        while (last > first && value[last - 1].type == TokenType::whitespace) {
            --last;
        }
        entry.token_count = static_cast<std::uint32_t>(last - first);
        if (const std::expected<void, Error> added =
                tokens_.append(value.span().subspan(first, last - first));
            !added) {
            return added;
        }
        return {};
    }

    void report_failure(const Candidate& candidate, SubstitutionFailure failure) noexcept {
        MessageBuilder message;
        switch (failure) {
        case SubstitutionFailure::no_value:
            message.append("the variable '")
                .append(missing_)
                .append("' in the value of '")
                .append(candidate.declaration->name)
                .append("' has no value");
            break;
        case SubstitutionFailure::cycle:
            message.append("the value of '")
                .append(candidate.declaration->name)
                .append("' depends on itself through var()");
            break;
        case SubstitutionFailure::invalid_var:
            message.append("the value of '")
                .append(candidate.declaration->name)
                .append("' has a var() that is not valid: use var(--name) or "
                        "var(--name, fallback)");
            break;
        case SubstitutionFailure::too_large:
            message.append("the value of '")
                .append(candidate.declaration->name)
                .append("' is too large after var() substitution");
            break;
        }
        warn(candidate, message.view());
    }

    // Finds the winning declaration for each custom property name of the
    // candidates, in the order of first use.
    std::expected<void, Error> find_custom_winners() noexcept {
        custom_winners_.clear();
        for (std::uint32_t number = 0; number < candidates_.size(); ++number) {
            const Candidate& candidate = candidates_[number];
            if (!candidate.declaration->is_custom) {
                continue;
            }
            CustomWinner* existing = nullptr;
            for (CustomWinner& winner : custom_winners_.span()) {
                if (candidates_[winner.candidate].declaration->name ==
                    candidate.declaration->name) {
                    existing = &winner;
                    break;
                }
            }
            if (existing == nullptr) {
                if (const std::expected<void, Error> added = custom_winners_.push_back(
                        CustomWinner{.candidate = number, .entry = 0, .state = ResolveState::done});
                    !added) {
                    return added;
                }
            } else if (candidate.key > candidates_[existing->candidate].key) {
                existing->candidate = number;
            }
        }
        return {};
    }

    // Starts the custom property list of the element: a copy of the list of
    // its parent, with a place for each new name. Marks each winner that
    // needs var() substitution as pending.
    std::expected<void, Error> start_custom_list() noexcept {
        const auto first = static_cast<std::uint32_t>(custom_properties_.size());
        if (const std::expected<void, Error> reserved = custom_properties_.reserve(
                custom_properties_.size() + entry_count_ + custom_winners_.size());
            !reserved) {
            return reserved;
        }
        for (std::uint32_t entry = first_entry_; entry < first_entry_ + entry_count_; ++entry) {
            custom_properties_.push_back_within_capacity(custom_properties_[entry]);
        }
        first_entry_ = first;
        for (CustomWinner& winner : custom_winners_.span()) {
            const Candidate& candidate = candidates_[winner.candidate];
            const std::string_view name = candidate.declaration->name;
            std::uint32_t entry = first;
            while (entry < first + entry_count_ && custom_properties_[entry].name != name) {
                ++entry;
            }
            if (entry == first + entry_count_) {
                custom_properties_.push_back_within_capacity(
                    CustomProperty{.name = name, .first_token = 0, .token_count = missing_value});
                ++entry_count_;
            }
            winner.entry = entry;
            switch (css_wide_keyword(value_of(candidate))) {
            case Keyword::inherit:
            case Keyword::unset:
                // Custom properties inherit: keep the value of the parent.
                break;
            case Keyword::initial:
                custom_properties_[entry].token_count = missing_value;
                break;
            case Keyword::none:
                winner.state = ResolveState::pending;
                break;
            }
        }
        return {};
    }

    // Computes the custom properties of an element: the properties of its
    // parent, then its own declarations.
    std::expected<void, Error> compute_custom(Style& style, const Style* parent) noexcept {
        first_entry_ = parent == nullptr ? 0 : parent->first_custom;
        entry_count_ = parent == nullptr ? 0 : parent->custom_count;
        if (const std::expected<void, Error> found = find_custom_winners(); !found) {
            return found;
        }
        if (custom_winners_.empty()) {
            // The element has the same custom properties as its parent.
            style.first_custom = first_entry_;
            style.custom_count = entry_count_;
            return {};
        }
        if (const std::expected<void, Error> started = start_custom_list(); !started) {
            return started;
        }
        for (CustomWinner& winner : custom_winners_.span()) {
            if (winner.state == ResolveState::pending) {
                if (const std::expected<void, Error> resolved = resolve(winner); !resolved) {
                    return resolved;
                }
            }
        }
        // Remove the properties with no value.
        const std::uint32_t first = first_entry_;
        std::uint32_t kept = first;
        for (std::uint32_t entry = first; entry < first + entry_count_; ++entry) {
            if (custom_properties_[entry].token_count != missing_value) {
                custom_properties_[kept++] = custom_properties_[entry];
            }
        }
        custom_properties_.truncate(kept);
        style.first_custom = first;
        style.custom_count = kept - first;
        return {};
    }

    // Sets `property` of `style` from its winning declaration.
    std::expected<void, Error> compute_property(Property property, const Candidate& winner,
                                                const Style* parent, Style& style) noexcept {
        std::span<const Token> value = value_of(winner);
        // None of these properties inherits, so unset is initial.
        switch (css_wide_keyword(value)) {
        case Keyword::inherit:
            copy_value(property, parent == nullptr ? Style{} : *parent, style);
            return {};
        case Keyword::initial:
        case Keyword::unset:
            return {};
        case Keyword::none:
            break;
        }
        if (winner.declaration->has_var) {
            scratch_.clear();
            const std::expected<void, SubstitutionFailure> substituted =
                substitute(value, scratch_);
            if (out_of_memory_) {
                return std::unexpected(Error::out_of_memory);
            }
            if (!substituted) {
                // A value that is not valid after substitution makes the
                // property unset (CSS Variables 1, section 3.1).
                report_failure(winner, substituted.error());
                return {};
            }
            value = scratch_.span();
            while (!value.empty() && value.front().type == TokenType::whitespace) {
                value = value.subspan(1);
            }
            while (!value.empty() && value.back().type == TokenType::whitespace) {
                value = value.first(value.size() - 1);
            }
        }
        if (const std::expected<void, ValueResult> applied = apply_value(property, value, style);
            !applied) {
            MessageBuilder message;
            message.append("the value '");
            write_tokens(value, message);
            message.append("' of '").append(winner.declaration->name);
            if (applied.error() == ValueResult::too_large) {
                message.append("' is too large: the largest length is 16777216px");
            } else {
                message.append("' is not supported: use ").append(expected_value(property));
            }
            warn(winner, message.view());
        }
        return {};
    }

    std::expected<void, Error> compute(NodeIndex index) noexcept {
        if (const std::expected<void, Error> collected = collect(index); !collected) {
            return collected;
        }
        Style& style = styles_[index];
        const NodeIndex parent_index = node(index).parent;
        const Style* parent = parent_index == no_node ? nullptr : &styles_[parent_index];
        if (const std::expected<void, Error> computed = compute_custom(style, parent); !computed) {
            return computed;
        }
        // The custom properties of this element are known now; var() reads
        // them directly.
        custom_winners_.clear();
        first_entry_ = style.first_custom;
        entry_count_ = style.custom_count;

        std::array<const Candidate*, property_count> winner_storage{};
        const std::span<const Candidate*> winners(winner_storage);
        for (const Candidate& candidate : candidates_.span()) {
            if (candidate.declaration->is_custom) {
                continue;
            }
            const Candidate*& winner =
                winners[static_cast<std::size_t>(candidate.declaration->property)];
            if (winner == nullptr || candidate.key > winner->key) {
                winner = &candidate;
            }
        }
        for (std::size_t number = 0; number < property_count; ++number) {
            if (winners[number] == nullptr) {
                continue;
            }
            if (const std::expected<void, Error> computed = compute_property(
                    static_cast<Property>(number), *winners[number], parent, style);
                !computed) {
                return computed;
            }
        }
        return {};
    }

    const Dom* dom_;
    const InlineStyles* inline_styles_;
    std::span<const StyleSheetInput> sheets_;
    DiagnosticSink inline_diagnostics_;
    HostAllocator allocator_;
    Array<Style> styles_;
    Array<CustomProperty> custom_properties_;
    Array<Token> tokens_;
    Array<Candidate> candidates_;
    Array<CustomWinner> custom_winners_;
    Array<Token> scratch_;
    Array<std::uint32_t> first_declaration_numbers_;
    Array<std::uint8_t> reported_;
    // The custom properties of the current element.
    std::uint32_t first_entry_ = 0;
    std::uint32_t entry_count_ = 0;
    // The depth of var() calls in fallbacks in the current variable.
    int depth_ = 0;
    // The number of variables that the cascade resolves now, one inside the
    // other.
    int chain_length_ = 0;
    // The variable with no value of the last substitution failure.
    std::string_view missing_;
    // The custom property where the cycle of the last cycle failure starts,
    // or null.
    const CustomWinner* cycle_start_ = nullptr;
    bool out_of_memory_ = false;
};

} // namespace

std::expected<ComputedStyles, Error> compute_styles(const Dom& dom,
                                                    const InlineStyles& inline_styles,
                                                    std::span<const StyleSheetInput> sheets,
                                                    const DiagnosticSink& inline_diagnostics,
                                                    const HostAllocator& allocator) noexcept {
    return Cascader(dom, inline_styles, sheets, inline_diagnostics, allocator).run();
}

} // namespace rakit::ui
