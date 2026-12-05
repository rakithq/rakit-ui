#pragma once

#include "core/array.hpp"
#include "core/css_parser.hpp"
#include "core/css_tokenizer.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/style.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {

// A custom property of an element, such as "--accent: #f80", with each
// var() in its value already replaced.
struct CustomProperty {
    std::string_view name;
    // The tokens of the value, in the token list of the computed styles.
    std::uint32_t first_token;
    std::uint32_t token_count;
};

// A style sheet for the cascade, and where its warnings go.
struct StyleSheetInput {
    const StyleSheet* sheet;
    DiagnosticSink diagnostics;
    // True for the built-in sheet of the library, whose normal declarations
    // come before all author declarations.
    bool user_agent;
};

// The computed values of each node of a DOM. The style and the node have the
// same index.
class ComputedStyles {
  public:
    ComputedStyles(Array<Style> styles, Array<CustomProperty> custom_properties,
                   Array<Token> tokens) noexcept
        : styles_(std::move(styles)), custom_properties_(std::move(custom_properties)),
          tokens_(std::move(tokens)) {}

    [[nodiscard]] std::span<const Style> styles() const noexcept { return styles_.span(); }

    // The custom property `name` of the node at `index`, or null.
    [[nodiscard]] const CustomProperty* find_custom(NodeIndex index,
                                                    std::string_view name) const noexcept {
        const Style& style = styles_[index];
        for (const CustomProperty& property :
             custom_properties_.span().subspan(style.first_custom, style.custom_count)) {
            if (property.name == name) {
                return &property;
            }
        }
        return nullptr;
    }

    [[nodiscard]] std::span<const Token> tokens(const CustomProperty& property) const noexcept {
        return tokens_.span().subspan(property.first_token, property.token_count);
    }

    // Writes the computed value of the property `name` of the node at
    // `index`, as a browser gives it. A custom property that the node does
    // not have gives an empty value. Gives Error::invalid_argument for a
    // property that the library does not support.
    template <class Writer>
    std::expected<void, Error> write_property(NodeIndex index, std::string_view name,
                                              Writer& writer) const noexcept {
        if (name.starts_with("--")) {
            if (const CustomProperty* property = find_custom(index, name); property != nullptr) {
                write_tokens(tokens(*property), writer);
            }
            return {};
        }
        // A shorthand has no computed value of its own.
        const std::expected<Property, ValueResult> property = find_property(name);
        if (!property || is_shorthand(*property)) {
            return std::unexpected(Error::invalid_argument);
        }
        write_value(*property, styles_[index], writer);
        return {};
    }

  private:
    Array<Style> styles_;
    Array<CustomProperty> custom_properties_;
    Array<Token> tokens_;
};

// Computes the style of each element from the style sheets (in cascade
// order) and the style attributes. The viewport gives vw and vh. Reports a
// warning for each declaration that does not give a value after var()
// substitution. Gives Error::out_of_memory when the host has no memory.
std::expected<ComputedStyles, Error>
compute_styles(const Dom& dom, const InlineStyles& inline_styles,
               std::span<const StyleSheetInput> sheets, const DiagnosticSink& inline_diagnostics,
               const Viewport& viewport, const HostAllocator& allocator) noexcept;

} // namespace rakit::ui
