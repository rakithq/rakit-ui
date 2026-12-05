// Unit tests of the CSS parser and cascade module: style sheets and a DOM
// in, computed styles and diagnostics out.
#include "core/cascade.hpp"
#include "core/css_parser.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/html_parser.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <expected>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using rakit::ui::ComputedStyles;
using rakit::ui::Diagnostic;
using rakit::ui::DiagnosticSink;
using rakit::ui::Dom;
using rakit::ui::Error;
using rakit::ui::HostAllocator;
using rakit::ui::InlineStyles;
using rakit::ui::NodeIndex;
using rakit::ui::Severity;
using rakit::ui::StyleSheet;
using rakit::ui::StyleSheetInput;

namespace {

// Records the diagnostics of one file as lines of text:
// "<severity> <file> <line>:<column> <message>".
struct FileRecorder {
    std::string file;
    std::string* out = nullptr;

    static void report(void* user_data, const Diagnostic& diagnostic) noexcept {
        const auto* self = static_cast<const FileRecorder*>(user_data);
        std::array<char, 32> position{};
        std::snprintf(position.data(), position.size(), " %u:%u ", diagnostic.position.line,
                      diagnostic.position.column);
        *self->out += diagnostic.severity == Severity::error ? "error " : "warning ";
        *self->out += self->file;
        *self->out += position.data();
        *self->out += diagnostic.message;
        *self->out += '\n';
    }
};

// Parses an HTML text and style sheets ("a.css", "b.css", ...), and
// computes the styles. The objects of the core live as long as this object.
class Cascade {
  public:
    Cascade(std::string_view html, std::initializer_list<std::string_view> sheets,
            std::optional<std::size_t> fail_after = std::nullopt) {
        html_recorder_ = FileRecorder{.file = "screen.html", .out = &diagnostics_};
        const HostAllocator allocator(counting_.interface());
        const DiagnosticSink html_sink(&FileRecorder::report, &html_recorder_);
        std::expected<Dom, Error> dom = rakit::ui::parse_html(html, allocator, html_sink);
        REQUIRE(dom.has_value());
        dom_.emplace(std::move(*dom));
        if (fail_after) {
            counting_.fail_after(*fail_after);
        }
        sheet_recorders_.reserve(sheets.size());
        for (const std::string_view text : sheets) {
            std::string name = "a.css";
            name[0] = static_cast<char>('a' + sheet_recorders_.size());
            sheet_recorders_.push_back(FileRecorder{.file = name, .out = &diagnostics_});
            const DiagnosticSink sink(&FileRecorder::report, &sheet_recorders_.back());
            const std::expected<StyleSheet*, Error> sheet =
                StyleSheet::create(text, allocator, sink);
            if (!sheet) {
                error_ = sheet.error();
                return;
            }
            sheets_.push_back(*sheet);
            inputs_.push_back(StyleSheetInput{.sheet = *sheet, .diagnostics = sink});
        }
        std::expected<InlineStyles, Error> inline_styles =
            InlineStyles::create(*dom_, allocator, html_sink);
        if (!inline_styles) {
            error_ = inline_styles.error();
            return;
        }
        inline_.emplace(std::move(*inline_styles));
        std::expected<ComputedStyles, Error> computed =
            rakit::ui::compute_styles(*dom_, *inline_, inputs_, html_sink, allocator);
        if (!computed) {
            error_ = computed.error();
            return;
        }
        computed_.emplace(std::move(*computed));
    }

    ~Cascade() {
        computed_.reset();
        inline_.reset();
        const HostAllocator allocator(counting_.interface());
        for (StyleSheet* sheet : sheets_) {
            allocator.destroy(sheet, RKUI_MEMORY_TAG_DOCUMENT);
        }
        dom_.reset();
        CHECK(counting_.live_allocations() == 0);
        CHECK(counting_.errors() == 0);
    }

    Cascade(const Cascade&) = delete;
    Cascade& operator=(const Cascade&) = delete;
    Cascade(Cascade&&) = delete;
    Cascade& operator=(Cascade&&) = delete;

    [[nodiscard]] bool ok() const noexcept { return computed_.has_value(); }
    [[nodiscard]] std::optional<Error> error() const noexcept { return error_; }
    [[nodiscard]] const std::string& diagnostics() const noexcept { return diagnostics_; }

    // The computed value of `property` of the element with the id
    // `element_id`, or "<no element>" or "<not supported>".
    [[nodiscard]] std::string value(std::string_view element_id, std::string_view property) const {
        if (!dom_.has_value() || !computed_.has_value()) {
            return "<no styles>";
        }
        const std::span<const rakit::ui::Node> nodes = dom_->nodes();
        for (NodeIndex index = 0; index < nodes.size(); ++index) {
            const rakit::ui::Attribute* attribute = dom_->find_attribute(nodes[index], "id");
            if (nodes[index].kind != rakit::ui::NodeKind::element || attribute == nullptr ||
                attribute->value != element_id) {
                continue;
            }
            Writer writer;
            if (!computed_->write_property(index, property, writer).has_value()) {
                return "<not supported>";
            }
            return writer.text;
        }
        return "<no element>";
    }

  private:
    struct Writer {
        std::string text;
        void append(std::string_view part) { text += part; }
    };

    rakit::test::CountingAllocator counting_;
    std::string diagnostics_;
    FileRecorder html_recorder_;
    std::vector<FileRecorder> sheet_recorders_;
    std::optional<Dom> dom_;
    std::vector<StyleSheet*> sheets_;
    std::vector<StyleSheetInput> inputs_;
    std::optional<InlineStyles> inline_;
    std::optional<ComputedStyles> computed_;
    std::optional<Error> error_;
};

} // namespace

TEST_CASE("cascade gives the declarations of a type selector to each element of that type") {
    const Cascade cascade(R"(<div id="a"></div><p id="b"></p>)", {"div { width: 10px }"});

    CHECK(cascade.value("a", "width") == "10px");
    CHECK(cascade.value("b", "width") == "auto");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade matches class, id, universal and compound selectors") {
    const Cascade cascade(
        "<div id=\"a\" class=\"menu big\"></div><div id=\"b\" class=\"menu\"></div>"
        "<p id=\"c\" class=\"big\"></p>",
        {"* { height: 1px } .big { width: 2px } #b { width: 3px } div.menu.big { height: 4px }"});

    CHECK(cascade.value("a", "width") == "2px");
    CHECK(cascade.value("a", "height") == "4px");
    CHECK(cascade.value("b", "width") == "3px");
    CHECK(cascade.value("b", "height") == "1px");
    CHECK(cascade.value("c", "width") == "2px");
    CHECK(cascade.value("c", "height") == "1px");
}

TEST_CASE("cascade matches a class only when the class list has the full name") {
    const Cascade cascade(R"(<div id="a" class="menubar  big"></div>)",
                          {".menu { width: 1px } .bar { width: 2px } .big { height: 3px }"});

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("a", "height") == "3px");
}

TEST_CASE("cascade compares type selectors in any ASCII case and classes and ids exactly") {
    const Cascade cascade(R"(<div id="a" class="Menu"></div>)",
                          {"DIV { width: 1px } .menu { height: 2px } #A { height: 3px }"});

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "auto");
}

TEST_CASE("cascade matches a descendant selector at any depth and a child selector one level up") {
    const Cascade cascade(R"(<section><div><p id="a"></p></div><p id="b"></p></section>)",
                          {"section p { width: 1px } section > p { height: 2px }"});

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "auto");
    CHECK(cascade.value("b", "width") == "1px");
    CHECK(cascade.value("b", "height") == "2px");
}

TEST_CASE("cascade tries a higher ancestor when a child combinator fails after a descendant") {
    // The nearest div has no section parent, but the div above it has one.
    const Cascade cascade("<section><div><div><span id=\"a\"></span></div></div></section>"
                          "<div><div><span id=\"b\"></span></div></div>",
                          {"section > div span { width: 1px }"});

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("b", "width") == "auto");
}

TEST_CASE("cascade orders declarations by specificity, then by place in the sheet") {
    const Cascade cascade(R"(<div id="a" class="c"></div>)",
                          {
                              "#a { width: 1px } .c { width: 2px } div { width: 3px }"
                              "div { height: 4px } div { height: 5px }",
                          });

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "5px");
}

TEST_CASE("cascade gives a selector list the specificity of its most specific matching selector") {
    const Cascade cascade(R"(<div id="a" class="c"></div>)",
                          {
                              "div, #a, p { width: 1px } .c { width: 2px }"
                              "p#a, .c { height: 3px } div { height: 4px }",
                          });

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "3px");
}

TEST_CASE("cascade uses later style sheets over earlier ones at the same specificity") {
    const Cascade cascade("<div id=\"a\"></div>",
                          {"div { width: 1px; height: 1px }", "div { width: 2px }"});

    CHECK(cascade.value("a", "width") == "2px");
    CHECK(cascade.value("a", "height") == "1px");
}

TEST_CASE("cascade puts a style attribute over each selector, and important over all normal") {
    const Cascade cascade("<div id=\"a\" style=\"width: 1px; height: 1px !important; "
                          "background-color: #111 !important\"></div>",
                          {
                              "#a { width: 2px; height: 2px !important; "
                              "background-color: #222 } div { background-color: #333 !IMPORTANT }",
                          });

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "1px");
    CHECK(cascade.value("a", "background-color") == "rgb(17, 17, 17)");
}

TEST_CASE("cascade puts an important declaration over a style attribute") {
    const Cascade cascade(R"(<div id="a" style="width: 1px"></div>)",
                          {"div { width: 2px ! important }"});

    CHECK(cascade.value("a", "width") == "2px");
}

TEST_CASE("cascade gives inherit the value of the parent, and initial and unset the initial "
          "value") {
    const Cascade cascade(
        "<div style=\"width: 5px; height: 6px\"><p id=\"a\"></p><p id=\"b\"></p>"
        "<p id=\"c\"></p></div><p id=\"d\"></p>",
        {
            "p { width: 9px; height: 9px } #a { width: inherit } #b { width: initial }"
            "#c { width: unset; height: INHERIT } #d { width: inherit }",
        });

    CHECK(cascade.value("a", "width") == "5px");
    CHECK(cascade.value("a", "height") == "9px");
    CHECK(cascade.value("b", "width") == "auto");
    CHECK(cascade.value("c", "width") == "auto");
    CHECK(cascade.value("c", "height") == "6px");
    CHECK(cascade.value("d", "width") == "auto");
}

TEST_CASE("cascade does not inherit a property that does not inherit") {
    const Cascade cascade(R"(<div style="width: 5px"><p id="a"></p></div>)", {});

    CHECK(cascade.value("a", "width") == "auto");
}

TEST_CASE("cascade reads comments, a byte order mark and a block that the file does not close") {
    const Cascade cascade(
        R"(<div id="a"></div><p id="b"></p>)",
        {"\xEF\xBB\xBF/* one */ div/**/{ /* two */ width: 1px } p { height: 2px"});

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("b", "height") == "2px");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade drops a rule with a selector that it does not support, with a warning") {
    const Cascade cascade("<div id=\"a\"></div>",
                          {
                              "div { width: 1px }\n"
                              "div, a:hover { width: 2px }\n"
                              "  [title] { width: 3px }\n"
                              "p + div, div ~ p { width: 4px }\n"
                              "> div { width: 5px } div > { width: 6px } div, { width: 7px }",
                          });

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 2:6 the selector 'a:hover' is not supported: the rule has no effect\n"
          "warning a.css 3:3 the selector '[title]' is not supported: the rule has no effect\n"
          "warning a.css 4:1 the selector 'p + div' is not supported: the rule has no effect\n"
          "warning a.css 5:1 the selector '> div' is not supported: the rule has no effect\n"
          "warning a.css 5:22 the selector 'div >' is not supported: the rule has no effect\n"
          "warning a.css 5:43 the selector 'div,' is not supported: the rule has no effect\n");
}

TEST_CASE("cascade gives a warning for a rule with no selector and for a rule with no block") {
    const Cascade cascade("<div id=\"a\"></div>", {"{ width: 1px }\ndiv { width: 2px }\ndiv"});

    CHECK(cascade.value("a", "width") == "2px");
    CHECK(cascade.diagnostics() == "warning a.css 1:1 expected a selector before '{'\n"
                                   "warning a.css 3:1 expected '{' after 'div'\n");
}

TEST_CASE("cascade gives a warning for each declaration that it does not support") {
    const Cascade cascade("<div id=\"a\"></div>", {
                                                      "div {\n"
                                                      "  width: 10em;\n"
                                                      "  colour: red;\n"
                                                      "  -rk-nine-slice: 4px;\n"
                                                      "  height 4px;\n"
                                                      "  background-color: #ff0000;\n"
                                                      "}",
                                                  });

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("a", "background-color") == "rgb(255, 0, 0)");
    CHECK(cascade.diagnostics() ==
          "warning a.css 2:10 the value '10em' of 'width' is not supported: use a length of 0 "
          "or more in px\n"
          "warning a.css 3:3 the property 'colour' is not supported\n"
          "warning a.css 4:3 the property '-rk-nine-slice' is not supported\n"
          "warning a.css 5:3 expected ':' after 'height 4px'\n");
}

TEST_CASE("cascade skips at-rules with a warning, and a charset rule with no warning") {
    const Cascade cascade("<div id=\"a\"></div>",
                          {
                              "@charset \"utf-8\";\n@import \"other.css\";\n"
                              "@media (min-width: 10px) { div { width: 1px } }\n"
                              "div { @apply --x; height: 2px }",
                          });

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("a", "height") == "2px");
    CHECK(cascade.diagnostics() == "warning a.css 2:1 the at-rule '@import' is not supported\n"
                                   "warning a.css 3:1 the at-rule '@media' is not supported\n"
                                   "warning a.css 4:7 the at-rule '@apply' is not supported\n");
}

TEST_CASE("cascade decodes CSS escapes in names, as a browser does") {
    const Cascade cascade(
        R"(<div id="123" class="x a:b"></div><p id="b" class="&#x1F600; &#xFFFD;"></p>)",
        {
            R"(.\78 { width: 1px } #\31 23 { height: 2px } .a\:b { background-color: #f00 } )"
            R"(.\1F600 { w\idth: 3px } .\0 { height: 4px } .\110000 { height: 5px } )"
            R"(#b { --s: "a\"b\
c"; --t: \0; })",
        });

    CHECK(cascade.value("123", "width") == "1px");
    CHECK(cascade.value("123", "height") == "2px");
    CHECK(cascade.value("123", "background-color") == "rgb(255, 0, 0)");
    CHECK(cascade.value("b", "width") == "3px");
    // A zero or a code point above U+10FFFF is the replacement character.
    CHECK(cascade.value("b", "height") == "5px");
    // A custom property keeps the text of its value as the author wrote it.
    CHECK(cascade.value("b", "--s") == "\"a\\\"b\\\nc\"");
    CHECK(cascade.value("b", "--t") == "\\0");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade gives an error for a style sheet that is not UTF-8") {
    const Cascade cascade("<div></div>", {"div {}\n  \xFF"});

    CHECK(cascade.error() == Error::parse);
    CHECK(cascade.diagnostics() == "error a.css 2:3 the file is not valid UTF-8\n");
}

TEST_CASE("cascade gives out_of_memory and keeps no memory when the host has no memory") {
    // Each allocation of the sheet, the style attributes and the cascade
    // fails in turn. The destructor of Cascade checks that no memory stays.
    std::size_t failures = 0;
    for (std::size_t count = 0; count < 200; ++count) {
        const Cascade cascade("<div id=\"a\" style=\"--y: var(--x)\"><p></p></div>",
                              {":root, div { --x: 1px } div p { width: var(--y) }"}, count);
        if (cascade.ok()) {
            break;
        }
        CHECK(cascade.error() == Error::out_of_memory);
        ++failures;
    }
    CHECK(failures > 5);
}

TEST_CASE("cascade puts the value of a custom property in each var() that names it") {
    const Cascade cascade("<div id=\"a\"></div>",
                          {
                              "div { --size: 12px; --Size: 13px; width: var(--size); "
                              "height: VAR( --Size ) }",
                          });

    CHECK(cascade.value("a", "width") == "12px");
    CHECK(cascade.value("a", "height") == "13px");
    CHECK(cascade.value("a", "--size") == "12px");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade gives custom properties to the children of an element") {
    const Cascade cascade(
        "<div id=\"a\" style=\"--accent: #f80; --gap: 2px\"><p id=\"b\"><span id=\"c\">"
        "</span></p></div><p id=\"d\"></p>",
        {"p { --gap: 3px } span, #d { background-color: var(--accent, #fff); width: var(--gap) }"});

    CHECK(cascade.value("c", "background-color") == "rgb(255, 136, 0)");
    CHECK(cascade.value("c", "width") == "3px");
    CHECK(cascade.value("b", "--accent") == "#f80");
    CHECK(cascade.value("d", "background-color") == "rgb(255, 255, 255)");
    CHECK(cascade.value("d", "--accent").empty());
}

TEST_CASE("cascade uses the fallback of a var() when the variable has no value") {
    const Cascade cascade("<div id=\"a\"></div>",
                          {
                              "div { --x: initial; width: var(--x, 4px); "
                              "height: var(--missing, var(--also-missing, 5px)) }",
                          });

    CHECK(cascade.value("a", "width") == "4px");
    CHECK(cascade.value("a", "height") == "5px");
    CHECK(cascade.value("a", "--x").empty());
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade makes a property unset when its var() has no value and no fallback") {
    const Cascade cascade(R"(<div style="width: 7px"><p id="a"></p><p id="b"></p></div>)",
                          {
                              "p { width: 1px; height: 1px }\n"
                              "#a { width: var(--missing) }\n"
                              "p { height: var(--size) }",
                          });

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("a", "height") == "auto");
    CHECK(cascade.value("b", "width") == "1px");
    // One warning for each declaration, not one for each element.
    CHECK(cascade.diagnostics() ==
          "warning a.css 2:13 the variable '--missing' in the value of 'width' has no value\n"
          "warning a.css 3:13 the variable '--size' in the value of 'height' has no value\n");
}

TEST_CASE("cascade checks the value of a property after var() substitution") {
    const Cascade cascade(
        "<div id=\"a\"></div>",
        {"div { --big: 99999999px; --two: 1px 2px; width: var(--big); height: var(--two) }"});

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("a", "height") == "auto");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:49 the value '99999999px' of 'width' is too large: the largest length "
          "is 16777216px\n"
          "warning a.css 1:69 the value '1px 2px' of 'height' is not supported: use a length of 0 "
          "or more in px\n");
}

TEST_CASE("cascade puts in the variables of a custom property that the element has") {
    const Cascade cascade(R"(<div id="a"><p id="b"></p></div>)",
                          {
                              "div { --c: var(--b); --b: var(--a); --a: 3px; width: var(--c) }"
                              "p { --a: 4px; height: var(--c) }",
                          });

    CHECK(cascade.value("a", "width") == "3px");
    CHECK(cascade.value("a", "--c") == "3px");
    // A custom property inherits its computed value, with the variables of
    // the parent already in it.
    CHECK(cascade.value("b", "height") == "3px");
}

TEST_CASE("cascade gives no value to custom properties in a cycle") {
    const Cascade cascade("<div id=\"a\"></div>",
                          {
                              "div { --a: var(--b); --b: var(--a); --c: var(--c, 1px); --d: 2px; "
                              "width: var(--a, var(--d)); --e: var(--b, 5px); --g: var(--h); "
                              "--h: 3px }",
                          });

    CHECK(cascade.value("a", "--a").empty());
    CHECK(cascade.value("a", "--b").empty());
    CHECK(cascade.value("a", "--c").empty());
    CHECK(cascade.value("a", "width") == "2px");
    // --e uses a property of the cycle, but it is not in the cycle.
    CHECK(cascade.value("a", "--e") == "5px");
    // A property after the cycle resolves as usual.
    CHECK(cascade.value("a", "--g") == "3px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:27 the value of '--b' depends on itself through var()\n"
          "warning a.css 1:12 the value of '--a' depends on itself through var()\n"
          "warning a.css 1:42 the value of '--c' depends on itself through var()\n");
}

TEST_CASE("cascade gives a warning for a var() that is not valid") {
    const Cascade cascade("<div id=\"a\"></div>",
                          {"div { width: var(size); height: var(--x 1px) }"});

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("a", "height") == "auto");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:14 the value of 'width' has a var() that is not valid: use "
          "var(--name) or var(--name, fallback)\n"
          "warning a.css 1:33 the value of 'height' has a var() that is not valid: use "
          "var(--name) or var(--name, fallback)\n");
}

TEST_CASE("cascade stops a var() substitution that makes a very large value") {
    // Each level doubles the value: 2^20 tokens at the end.
    std::string sheet = "div { --v0: 1px";
    for (int level = 1; level <= 20; ++level) {
        const std::string previous = "var(--v" + std::to_string(level - 1) + ")";
        sheet += "; --v";
        sheet += std::to_string(level);
        sheet += ": ";
        sheet += previous;
        sheet += ' ';
        sheet += previous;
    }
    sheet += "; width: var(--v20) }";
    const Cascade cascade("<div id=\"a\"></div>", {sheet});

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.diagnostics().contains("is too large after var() substitution"));
}

TEST_CASE("cascade stops a var() fallback chain that is too deep") {
    std::string value = "1px";
    for (int level = 0; level < 100; ++level) {
        value.insert(0, "var(--none, ");
        value += ')';
    }
    const Cascade cascade("<div id=\"a\"></div>", {"div { width: " + value + " }"});

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:14 the value of 'width' is too large after var() substitution\n");
}

TEST_CASE("cascade keeps the tokens of a custom property value as the author wrote them") {
    const Cascade cascade("<div id=\"a\"></div>",
                          {"div { --list:  a ,  b(  1 )  !important; --empty:; --s: 'x y' }"});

    CHECK(cascade.value("a", "--list") == "a , b( 1 )");
    CHECK(cascade.value("a", "--empty").empty());
    CHECK(cascade.value("a", "--s") == "'x y'");
}

TEST_CASE("cascade gives the -rk-nav properties an id or auto") {
    const Cascade cascade(R"(<div id="a"></div><div id="b"></div>)",
                          {
                              "#a { -rk-nav-up: #start; -RK-NAV-DOWN: auto; -rk-nav-left: #b; "
                              "-rk-nav-right: .x; -rk-nav-sideways: #a } #b { -rk-nav-up: #1x }",
                          });

    CHECK(cascade.value("a", "-rk-nav-up") == "#start");
    CHECK(cascade.value("a", "-rk-nav-down") == "auto");
    CHECK(cascade.value("a", "-rk-nav-left") == "#b");
    CHECK(cascade.value("a", "-rk-nav-right") == "auto");
    CHECK(cascade.value("b", "-rk-nav-up") == "auto");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:79 the value '.x' of '-rk-nav-right' is not supported: use auto or an "
          "id such as #start\n"
          "warning a.css 1:83 the property '-rk-nav-sideways' is not supported\n"
          "warning a.css 1:123 the value '#1x' of '-rk-nav-up' is not supported: use auto or an "
          "id such as #start\n");
}

TEST_CASE("cascade gives computed values in the form of a browser") {
    const Cascade cascade(
        R"(<div id="a"></div><div id="b"></div><div id="c"></div><div id="d"></div>)",
        {
            "#a { width: 10.5px; height: 0; background-color: #00000080 }"
            "#b { width: 0.333333333px; height: 123456.7px; background-color: #ff000001 }"
            "#c { width: 1e3px; height: .0001234567px; background-color: transparent }"
            "#d { width: 99.9999999px; background-color: #12345678 }",
        });

    CHECK(cascade.value("a", "width") == "10.5px");
    CHECK(cascade.value("a", "height") == "0px");
    CHECK(cascade.value("a", "background-color") == "rgba(0, 0, 0, 0.5)");
    CHECK(cascade.value("b", "width") == "0.333333px");
    CHECK(cascade.value("b", "height") == "123457px");
    CHECK(cascade.value("b", "background-color") == "rgba(255, 0, 0, 0.004)");
    CHECK(cascade.value("c", "width") == "1000px");
    CHECK(cascade.value("c", "height") == "0.000123457px");
    CHECK(cascade.value("c", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(cascade.value("d", "width") == "100px");
    CHECK(cascade.value("d", "background-color") == "rgba(18, 52, 86, 0.47)");
    CHECK(cascade.value("d", "color") == "<not supported>");
}

TEST_CASE("cascade accepts important only after a '!' and rejects a negative length") {
    const Cascade cascade(R"(<div id="a" style="width: 1px; height: 1px"></div>)",
                          {"div { width: 2px important; height: -0.5px !important }"});

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "1px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:14 the value '2px important' of 'width' is not supported: use a length "
          "of 0 or more in px\n"
          "warning a.css 1:37 the value '-0.5px' of 'height' is not supported: use a length of 0 "
          "or more in px\n");
}

TEST_CASE("cascade removes an inherited custom property for initial") {
    const Cascade cascade(R"(<div id="a" style="--x: 1px"><p id="b"></p></div>)",
                          {"p { --x: initial; width: var(--x, 2px) }"});

    CHECK(cascade.value("a", "--x") == "1px");
    CHECK(cascade.value("b", "--x").empty());
    CHECK(cascade.value("b", "width") == "2px");
}

TEST_CASE("cascade drops a rule with a type selector after another simple selector") {
    const Cascade cascade(R"(<div id="a"></div>)", {"*div { width: 1px } .x div { height: 2px }"});

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:1 the selector '*div' is not supported: the rule has no effect\n");
}

TEST_CASE("cascade ends a block only at the close of its own type") {
    const Cascade cascade(R"(<div id="a"></div>)",
                          {"#a { --x: [ ) }; width: 1px ]; height: 2px }"});

    CHECK(cascade.value("a", "--x") == "[ ) }; width: 1px ]");
    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("a", "height") == "2px");
}

TEST_CASE("cascade resolves a long var() chain in any order of the declarations") {
    std::string sheet = "#a { width: var(--v99)";
    for (int level = 99; level > 0; --level) {
        sheet += "; --v";
        sheet += std::to_string(level);
        sheet += ": var(--v";
        sheet += std::to_string(level - 1);
        sheet += ')';
    }
    sheet += "; --v0: 5px }";
    const Cascade cascade(R"(<div id="a"></div>)", {sheet});

    CHECK(cascade.value("a", "width") == "5px");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade stops a var() chain that is too long for the stack, with a warning") {
    std::string sheet = "#a { width: var(--v199, 1px)";
    for (int level = 199; level > 0; --level) {
        sheet += "; --v";
        sheet += std::to_string(level);
        sheet += ": var(--v";
        sheet += std::to_string(level - 1);
        sheet += ')';
    }
    sheet += "; --v0: 5px }";
    const Cascade cascade(R"(<div id="a"></div>)", {sheet});

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.diagnostics().contains(
        "the value of '--v71' has a var() chain of more than 128 variables\n"));
}

TEST_CASE("cascade keeps the custom property of the parent for inherit and unset") {
    const Cascade cascade(R"(<div style="--x: 1px; --y: 2px"><p id="b"></p></div>)",
                          {"p { --x: inherit; --y: unset; --z: inherit }"});

    CHECK(cascade.value("b", "--x") == "1px");
    CHECK(cascade.value("b", "--y") == "2px");
    CHECK(cascade.value("b", "--z").empty());
}

TEST_CASE("cascade orders declarations of the same custom property as other properties") {
    const Cascade cascade(R"(<div id="a"></div>)",
                          {
                              "#a { --x: 1px } div { --x: 2px !important } div { --y: 1px } "
                              "div { --y: 2px } div { --z: 1px } #a { --z: 3px } #a { --w: 4px } "
                              "div { --w: 5px }",
                          });

    CHECK(cascade.value("a", "--x") == "2px");
    CHECK(cascade.value("a", "--y") == "2px");
    CHECK(cascade.value("a", "--z") == "3px");
    CHECK(cascade.value("a", "--w") == "4px");
}

TEST_CASE("cascade stops var() values that are too large in total for a document") {
    // Each --w has about 8000 tokens, and each element has 20 of them.
    std::string sheet = "* { --v0: x x x x x x x x x x; --v1: ";
    for (int index = 0; index < 10; ++index) {
        sheet += "var(--v0) ";
    }
    sheet += "; --v2: ";
    for (int index = 0; index < 10; ++index) {
        sheet += "var(--v1) ";
    }
    for (int index = 0; index < 20; ++index) {
        sheet += "; --w";
        sheet += std::to_string(index);
        sheet += ": var(--v2) var(--v2) var(--v2) var(--v2)";
    }
    sheet += " }";
    const Cascade cascade(R"(<div id="a"></div><div id="b"></div><div id="c"></div>)", {sheet});

    CHECK(!cascade.value("a", "--w19").empty());
    CHECK(cascade.value("c", "--w19").empty());
    CHECK(cascade.diagnostics().contains("is too large after var() substitution"));
}
