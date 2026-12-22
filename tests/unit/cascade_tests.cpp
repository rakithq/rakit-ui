// Unit tests of the CSS parser and cascade module: style sheets and a DOM
// in, computed styles and diagnostics out.
#include "core/array.hpp"
#include "core/cascade.hpp"
#include "core/css_parser.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/html_parser.hpp"
#include "core/keyframes.hpp"
#include "core/length.hpp"
#include "core/length_formulas.hpp"
#include "core/style.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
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
using rakit::ui::Viewport;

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
            std::optional<std::size_t> fail_after = std::nullopt,
            Viewport viewport = Viewport{.width = 800.0F, .height = 600.0F, .pixel_ratio = 1.0F}) {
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
            inputs_.push_back(
                StyleSheetInput{.sheet = *sheet, .diagnostics = sink, .user_agent = false});
        }
        std::expected<InlineStyles, Error> inline_styles =
            InlineStyles::create(*dom_, allocator, html_sink);
        if (!inline_styles) {
            error_ = inline_styles.error();
            return;
        }
        inline_.emplace(std::move(*inline_styles));
        std::expected<ComputedStyles, Error> computed =
            rakit::ui::compute_styles(*dom_, *inline_, inputs_, html_sink, viewport, allocator,
                                      rakit::ui::ElementStates(), nullptr, {}, nullptr, &formulas_);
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

    // The node of the element with the id `element_id`.
    [[nodiscard]] NodeIndex node_of(std::string_view element_id) const {
        if (!dom_.has_value()) {
            return 0;
        }
        const std::span<const rakit::ui::Node> nodes = dom_->nodes();
        for (NodeIndex index = 0; index < nodes.size(); ++index) {
            const rakit::ui::Attribute* attribute = dom_->find_attribute(nodes[index], "id");
            if (nodes[index].kind == rakit::ui::NodeKind::element && attribute != nullptr &&
                attribute->value == element_id) {
                return index;
            }
        }
        const bool found = false;
        CHECK(found);
        return 0;
    }

    // The state bits that the selectors tested on the element.
    [[nodiscard]] unsigned tested(std::string_view element_id) const {
        return computed_.has_value() ? computed_->tested_states()[node_of(element_id)] : 0U;
    }

    // Gives the element the state bits `bits` for the next recompute().
    void set_state(std::string_view element_id, std::uint8_t bits) {
        if (!dom_.has_value()) {
            return;
        }
        states_.resize(dom_->nodes().size());
        states_[node_of(element_id)] = bits;
    }

    // Computes the styles of the subtrees of the elements again, with the
    // states of set_state(), and gives the nodes that it computed again.
    [[nodiscard]] std::vector<NodeIndex> recompute(std::initializer_list<std::string_view> ids) {
        if (!dom_.has_value() || !inline_.has_value() || !computed_.has_value()) {
            return {};
        }
        const HostAllocator allocator(counting_.interface());
        states_.resize(dom_->nodes().size());
        std::vector<std::uint8_t> roots(dom_->nodes().size());
        for (const std::string_view element_id : ids) {
            roots[node_of(element_id)] = 1;
        }
        rakit::ui::Array<NodeIndex> changed(allocator, RKUI_MEMORY_TAG_DOCUMENT);
        const std::expected<rakit::ui::KeyframeSet, Error> done = rakit::ui::recompute_styles(
            *computed_, *dom_, *inline_, inputs_,
            Viewport{.width = 800.0F, .height = 600.0F, .pixel_ratio = 1.0F}, allocator,
            rakit::ui::ElementStates{.bits = states_, .all = 0, .tested = {}}, roots, changed,
            &formulas_);
        CHECK(done.has_value());
        return {changed.span().begin(), changed.span().end()};
    }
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
    rakit::test::CountingAllocator formulas_counting_;
    // Has the columns and rows of the grids.
    rakit::ui::LengthFormulas formulas_{HostAllocator(formulas_counting_.interface())};
    std::string diagnostics_;
    FileRecorder html_recorder_;
    std::vector<FileRecorder> sheet_recorders_;
    std::optional<Dom> dom_;
    std::vector<StyleSheet*> sheets_;
    std::vector<StyleSheetInput> inputs_;
    std::optional<InlineStyles> inline_;
    std::optional<ComputedStyles> computed_;
    std::optional<Error> error_;
    std::vector<std::uint8_t> states_;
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

TEST_CASE("cascade matches attribute selectors with and without a value, as in a browser") {
    const Cascade cascade(R"(<input id="a" type="checkbox"><input id="b" type="Range">)"
                          R"(<div id="c" title=""></div><div id="d"></div>)"
                          R"(<div id="e" lang="Range"></div>)",
                          {
                              "[TITLE] { width: 1px } input[type=checkbox] { height: 2px }\n"
                              "[ lang = \"range\" i ] { height: 3px } [lang=range] { width: 4px }\n"
                              "[type=range] { width: 5px }",
                          });

    CHECK(cascade.value("a", "height") == "2px");
    CHECK(cascade.value("a", "width") == "auto");
    // HTML compares the values of type and lang in any case.
    CHECK(cascade.value("b", "width") == "5px");
    CHECK(cascade.value("e", "height") == "3px");
    CHECK(cascade.value("e", "width") == "4px");
    CHECK(cascade.value("c", "width") == "1px");
    CHECK(cascade.value("d", "width") == "auto");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade compares an attribute value with the i flag in any ASCII case on both sides") {
    const Cascade cascade(R"(<input id="a" type="rAnge"><input id="b" type="text">)",
                          {"[type=\"RANGE\" i] { width: 1px }"});

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("b", "width") == "auto");
}

TEST_CASE("cascade gives an attribute selector the specificity of a class") {
    const Cascade cascade(R"(<div id="a" title="x" class="c"></div>)",
                          {
                              "[title] { width: 1px } div { width: 2px }\n"
                              "[title] { height: 3px } .c { height: 4px }",
                          });

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "4px");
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

TEST_CASE("cascade matches :root with the root element only, also with an attribute") {
    const Cascade cascade(
        R"(<html id="r" data-theme="dark"><body id="b"><p id="p"></p></body></html>)",
        {
            ":root { --size: 1px; --theme: 1px; height: 5px } "
            ":ROOT[data-theme=dark] { --theme: 2px } :root[data-theme=light] { --theme: 3px } "
            "p { width: var(--size); height: var(--theme) } :root > body { width: 4px }",
        });

    CHECK(cascade.value("r", "height") == "5px");
    CHECK(cascade.value("b", "height") == "auto");
    CHECK(cascade.value("b", "width") == "4px");
    CHECK(cascade.value("p", "width") == "1px");
    CHECK(cascade.value("p", "height") == "2px");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade matches :root only with the html element when other elements are beside it") {
    const Cascade cascade(R"(<p id="a"></p><html id="r"></html><div id="b"></div>)",
                          {":root { width: 1px }"});

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("r", "width") == "1px");
    CHECK(cascade.value("b", "width") == "auto");
}

TEST_CASE("cascade gives the variables of :root to each element of a document with no html "
          "element") {
    const Cascade cascade(R"(<div id="a"></div><section><p id="b"></p></section>)",
                          {":root { --size: 1px } div, p { width: var(--size) }"});

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("b", "width") == "1px");
}

TEST_CASE("cascade gives :root the specificity of a class") {
    const Cascade cascade(R"(<html id="r" class="c"></html>)",
                          {
                              ":root { width: 1px } html { width: 2px }"
                              ".c { height: 1px } :root { height: 2px } .c { height: 3px }",
                          });

    CHECK(cascade.value("r", "width") == "1px");
    CHECK(cascade.value("r", "height") == "3px");
}

TEST_CASE("cascade keeps the other selectors of a list that has a pseudo-element") {
    const Cascade cascade(R"(<div id="a"></div><p id="b"></p>)", {"div, p::before { width: 1px }"});

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("b", "width") == "auto");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:7 the pseudo-element '::before' is not supported yet\n");
}

TEST_CASE("cascade reads the pseudo-elements that a browser reads, and drops a rule with "
          "another one") {
    // Chrome 159 gives the same results.
    for (const std::string_view valid : {
             "::before",
             "::AFTER",
             ":before",
             ":After",
             ":first-line",
             ":first-letter",
             "::first-line",
             "::first-letter",
             "::placeholder",
             "::selection",
             "::marker",
             "::backdrop",
             "::target-text",
             "::spelling-error",
             "::grammar-error",
             "::view-transition",
             "::cue",
             "::file-selector-button",
             "::details-content",
             "::-webkit-slider-thumb",
             "::-WEBKIT-any-name",
             "::file-selector-button:hover:active",
             "::-webkit-slider-thumb:focus",
             "::b\\65 fore",
             "div::before",
             "div ::before",
             "div > ::before",
             ":root::before",
         }) {
        const std::string sheet = std::string(valid) + ", p { width: 1px }";
        const Cascade cascade("<p id=\"a\"></p>", {sheet});
        CHECK(cascade.value("a", "width") == "1px");
        CHECK(cascade.diagnostics().contains("the pseudo-element '"));
    }
    for (const std::string_view invalid : {
             "::-moz-placeholder",
             "::-ms-expand",
             "::foo",
             ":placeholder",
             ":selection",
             ":: before",
             ": before",
             "::",
             "::*",
             "::before p",
             "::before > p",
             "::before.x",
             "::before:hover",
             "::before::after",
             "::before:host",
             "::-webkit-slider-thumb:checked",
             "::-webkit-slider-thumb:hover p",
             "::-webkit-slider-thumb::before",
         }) {
        const std::string sheet = std::string(invalid) + ", p { width: 1px }";
        const Cascade cascade("<p id=\"a\"></p>", {sheet});
        CHECK(cascade.value("a", "width") == "auto");
        CHECK(cascade.diagnostics() == "warning a.css 1:1 the selector '" + std::string(invalid) +
                                           "' is not supported: the rule has no effect\n");
    }
}

TEST_CASE("cascade matches :host with nothing and keeps the other selectors of its list") {
    for (const std::string_view host :
         {":host", ":HOST", "p:host", ":host p", ":host.x", "p > :host"}) {
        const std::string sheet = ":root, " + std::string(host) + " { --size: 1px } " +
                                  std::string(host) + " { --size: 2px } p { width: var(--size) }";
        const Cascade cascade(R"(<html><p id="a" class="x"></p></html>)", {sheet});
        CHECK(cascade.value("a", "width") == "1px");
        CHECK(cascade.diagnostics().empty());
    }
}

TEST_CASE("cascade gives a pseudo-element with :host a warning, and drops a rule with :host() for "
          "more than one compound") {
    const Cascade cascade(R"(<p id="a"></p>)",
                          {":host::before { width: 1px }\np, :host(.x .y) { width: 2px }"});

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:6 the pseudo-element '::before' is not supported yet\n"
          "warning a.css 2:4 the selector ':host(.x .y)' is not supported: the rule has no "
          "effect\n");
}

TEST_CASE("cascade gives one warning for a list, and no warnings for declarations that no "
          "element can use") {
    const Cascade cascade(R"(<p id="a"></p>)",
                          {
                              "p::before, p::after { content: ''; width: 1px }\n"
                              "p::after, p || p { width: 2px }\n"
                              "p, p:after { width: 3px }",
                          });

    CHECK(cascade.value("a", "width") == "3px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:2 the pseudo-element '::before' is not supported yet\n"
          "warning a.css 2:11 the selector 'p || p' is not supported: the rule has no effect\n"
          "warning a.css 3:5 the pseudo-element ':after' is not supported yet\n");
}

TEST_CASE("cascade drops a rule with a selector that it does not support, with a warning") {
    const Cascade cascade("<div id=\"a\"></div>",
                          {
                              "div { width: 1px }\n"
                              "div, a:has(p) { width: 2px }\n"
                              "  [title=x s] { width: 3px }\n"
                              "p + > div, div ~ p { width: 4px }\n"
                              "> div { width: 5px } div > { width: 6px } div, { width: 7px }",
                          });

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 2:6 the selector 'a:has(p)' is not supported: the rule has no effect\n"
          "warning a.css 3:3 the selector '[title=x s]' is not supported: the rule has no effect\n"
          "warning a.css 4:1 the selector 'p + > div' is not supported: the rule has no effect\n"
          "warning a.css 5:1 the selector '> div' is not supported: the rule has no effect\n"
          "warning a.css 5:22 the selector 'div >' is not supported: the rule has no effect\n"
          "warning a.css 5:43 the selector 'div,' is not supported: the rule has no effect\n");
}

TEST_CASE("cascade gives :is(), :not() and :host() the specificity of their most specific "
          "selector, and :where() none") {
    struct Case {
        std::string_view selector;
        // A selector with the same specificity, and one that is less
        // specific by the smallest step.
        std::string_view same;
        std::string_view less;
    };
    for (const Case& each : {
             Case{.selector = ":is(p, .x, #none)", .same = "#a", .less = "p.x.x.x"},
             Case{.selector = "p:not(.y, #none)", .same = "p#a", .less = "#a"},
             Case{.selector = ":not(.y .z b)", .same = "p.x.x", .less = ".x.x"},
             Case{.selector = "p:where(.x, #a)", .same = "p", .less = "*"},
             Case{.selector = "p:is(:where(#a), :not(b))", .same = "body p", .less = "p"},
             Case{.selector = "p:nth-child(1)", .same = "p.x", .less = ".x"},
             Case{.selector = "p:is(:foo, #none, .x)", .same = "p#a", .less = "#a"},
             Case{.selector = ":not(:host(b))", .same = "p.x", .less = ".x"},
         }) {
        const std::string selector(each.selector);
        const std::string same(each.same);
        const std::string less(each.less);
        // With the same specificity, the last rule wins.
        std::string sheet;
        sheet.append(selector).append(" { width: 1px } ").append(less).append(" { width: 2px } ");
        sheet.append(selector).append(" { height: 1px } ").append(same);
        sheet.append(" { height: 2px } ").append(same).append(" { margin-top: 2px } ");
        sheet.append(selector).append(" { margin-top: 1px }");
        const Cascade cascade(R"(<body><p id="a" class="x"></p></body>)", {sheet});
        CHECK(cascade.value("a", "width") == "1px");
        CHECK(cascade.value("a", "height") == "2px");
        CHECK(cascade.value("a", "margin-top") == "1px");
    }
}

TEST_CASE("cascade gives a warning for a selector that :is() skips, and keeps the others") {
    const Cascade cascade(R"(<p id="a"></p>)", {
                                                   ":is(:foo, p, :bar) { width: 1px }\n"
                                                   "p:where(b:has(i)) { width: 2px }\n"
                                                   "p:not(p::before) { width: 3px }\n"
                                                   "p:not(:is(:foo)) { height: 4px }",
                                               });

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "4px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:5 the selector ':foo' is not supported: it matches nothing\n"
          "warning a.css 2:9 the selector 'b:has(i)' is not supported: it matches nothing\n"
          "warning a.css 3:1 the selector 'p:not(p::before)' is not supported: the rule has no "
          "effect\n"
          "warning a.css 4:11 the selector ':foo' is not supported: it matches nothing\n");
}

TEST_CASE("cascade drops a rule with selector lists that are too deep in each other") {
    const auto nested = [](std::size_t depth) {
        std::string selector;
        for (std::size_t level = 0; level < depth; ++level) {
            selector += ":not(:not(";
        }
        selector += 'p';
        selector.append(2 * depth, ')');
        return selector;
    };
    std::string sheet = nested(8);
    sheet.append(" { width: 1px } ").append(nested(9)).append(" { width: 2px } ");
    sheet.append(nested(20000)).append(" { width: 3px }");
    const Cascade cascade(R"(<p id="a"></p>)", {sheet});

    CHECK(cascade.value("a", "width") == "1px");
}

TEST_CASE("cascade goes back to an older sibling or ancestor when the rest of a selector does not "
          "match") {
    const Cascade cascade(
        R"(<div class="a"></div><div class="b"></div><div class="x"></div><div class="b"></div>)"
        R"(<div id="end"></div>)"
        R"(<section class="t"><div class="s"></div><div class="u"><section><div class="u">)"
        R"(<p id="deep"></p></div></section></div></section>)",
        {
            ".a + .b ~ #end { width: 1px } .x + .x ~ #end { height: 1px }\n"
            ".s + .u p { width: 2px } .t > .s ~ .u p { height: 2px }\n"
            ".t > .u .u > p { margin-top: 3px } .s ~ .s + .u p { margin-left: 4px }",
        });

    CHECK(cascade.value("end", "width") == "1px");
    CHECK(cascade.value("end", "height") == "auto");
    CHECK(cascade.value("deep", "width") == "2px");
    CHECK(cascade.value("deep", "height") == "2px");
    CHECK(cascade.value("deep", "margin-top") == "3px");
    CHECK(cascade.value("deep", "margin-left") == "0px");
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
                                                      "  width: 10dpi;\n"
                                                      "  colour: red;\n"
                                                      "  -rk-glow: 4px;\n"
                                                      "  height 4px;\n"
                                                      "  background-color: #ff0000;\n"
                                                      "}",
                                                  });

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("a", "background-color") == "rgb(255, 0, 0)");
    CHECK(
        cascade.diagnostics() ==
        "warning a.css 2:10 the value '10dpi' of 'width' is not supported: use auto, min-content, "
        "max-content, fit-content, or a length or percentage of 0 or more\n"
        "warning a.css 3:3 the property 'colour' is not supported\n"
        "warning a.css 4:3 the property '-rk-glow' is not supported\n"
        "warning a.css 5:3 expected ':' after 'height 4px'\n");
}

TEST_CASE("cascade skips at-rules with a warning, and a charset rule with no warning") {
    const Cascade cascade("<div id=\"a\"></div>",
                          {
                              "@charset \"utf-8\";\n@import \"other.css\";\n"
                              "@container (width > 1px) { div { width: 1px } }\n"
                              "div { @apply --x; height: 2px }",
                          });

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("a", "height") == "2px");
    CHECK(cascade.diagnostics() == "warning a.css 2:1 the at-rule '@import' is not supported\n"
                                   "warning a.css 3:1 the at-rule '@container' is not supported\n"
                                   "warning a.css 4:7 the at-rule '@apply' is not supported\n");
}

TEST_CASE("cascade applies nested rules, and keeps the declarations around them") {
    const Cascade cascade(R"(<div id="a" class="on"><p id="b"><span id="c"></span></p></div>)",
                          {
                              "div {\n"
                              "  &.on { height: 20px; min-width: 1px }\n"
                              "  height: 10px;\n"
                              "  #b > span { height: 30px }\n"
                              "  width: 100px;\n"
                              "  span:not(p) { background-color: #0f0 }\n"
                              "  min-width: 2px;\n"
                              "  p { width: 2px }\n"
                              "}",
                          });

    CHECK(cascade.value("a", "height") == "20px");
    CHECK(cascade.value("a", "width") == "100px");
    CHECK(cascade.value("a", "min-width") == "1px");
    CHECK(cascade.value("b", "width") == "2px");
    CHECK(cascade.value("c", "height") == "30px");
    CHECK(cascade.value("c", "background-color") == "rgb(0, 255, 0)");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade reads a block in the value of a custom property, and not as a nested rule") {
    const Cascade cascade(
        "<div id=\"a\"></div>",
        {"div { --a: {x:y; z:1}; --b :b {x} width: 1px; --c c { x:y } height: 2px }"});

    CHECK(cascade.value("a", "--a") == "{x:y; z:1}");
    CHECK(cascade.value("a", "--b") == "b {x} width: 1px");
    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("a", "height") == "2px");
    // Chrome also reads "--c c" as a selector: an element "--c" with a "c" in it.
    CHECK(cascade.diagnostics() == "warning a.css 1:55 the property 'x' is not supported\n");
}

TEST_CASE("cascade reads a value that is only a block as a value, and not as a nested rule") {
    // The width with var() is valid until the cascade replaces the var(), so it wins over 5px.
    const Cascade cascade(
        R"(<div id="a"></div><p id="b"></p><b id="c"></b>)",
        {
            "div { width: 5px; width: {var(--x)}; }\n"
            "p { width: 5px; width: {var(--x)} height: 2px; width: var(--x) {}; }\n"
            "b { width: 5px; width: {var(--x)} }",
        });

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("c", "width") == "auto");
    CHECK(cascade.value("b", "width") == "5px");
    CHECK(cascade.value("b", "height") == "2px");
}

TEST_CASE("cascade reads a style attribute with no nested rules, as a browser does") {
    // A block in a style attribute ends at the next ';'.
    const Cascade cascade("<div id=\"a\" style=\"height: 1px; &:hover { height: 2px } width: 3px; "
                          "background-color: #f00\"></div>",
                          {});

    CHECK(cascade.value("a", "height") == "1px");
    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("a", "background-color") == "rgb(255, 0, 0)");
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

TEST_CASE("cascade keeps no memory when it runs out of it in a layer, a nested rule or @property") {
    std::size_t failures = 0;
    for (std::size_t count = 0; count < 200; ++count) {
        const Cascade cascade(
            R"(<div id="a"><p id="b"></p></div>)",
            {
                "@property --x { syntax: '*'; inherits: false; initial-value: 1px }"
                "@layer one, two.three; @layer one { div { width: 2px; & p { width: var(--x) } } }",
                "@supports (width: 1px) and selector(a) { @layer { p { height: var(--x);"
                " @media (min-width: 1px) { :is(div > &) { --x: 3px } } } } }",
            },
            count);
        if (cascade.ok()) {
            CHECK(cascade.value("b", "width") == "3px");
            break;
        }
        CHECK(cascade.error() == Error::out_of_memory);
        ++failures;
    }
    CHECK(failures > 15);
    CHECK(failures < 200);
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

    CHECK(cascade.value("a", "width") == "16777216px");
    CHECK(cascade.value("a", "height") == "auto");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:69 the value '1px 2px' of 'height' is not supported: use auto, "
          "min-content, "
          "max-content, fit-content, or a length or percentage of 0 or more\n");
}

TEST_CASE("cascade uses no part of a shorthand whose value is not valid after var()") {
    // The first parts of each value are valid, and the last one is not.
    const Cascade cascade(R"(<p id="a"></p><p id="b"></p>)",
                          {
                              "p { --no: nothing; padding: 1px; border-top-left-radius: 1px }\n"
                              "#a { padding: 5px 6px var(--no); border-radius: 5px 6px var(--no);\n"
                              "gap: 5px var(--no); grid-template: 5px / var(--no);\n"
                              "font: italic bold 5px/var(--no) x }",
                          });

    CHECK(cascade.value("a", "padding-top") == "0px");
    CHECK(cascade.value("a", "padding-right") == "0px");
    CHECK(cascade.value("a", "border-top-left-radius") == "0px");
    CHECK(cascade.value("a", "border-top-right-radius") == "0px");
    CHECK(cascade.value("a", "row-gap") == "normal");
    CHECK(cascade.value("a", "grid-template-rows") == "none");
    CHECK(cascade.value("a", "font-size") == "16px");
    CHECK(cascade.value("a", "font-style") == "normal");
    CHECK(cascade.value("a", "font-weight") == "400");
    CHECK(cascade.value("b", "padding-top") == "1px");
    CHECK(cascade.value("b", "border-top-left-radius") == "1px");
}

TEST_CASE("cascade finds the rules of an element between many rules with the same key") {
    std::string html;
    std::string css;
    for (int number = 0; number < 150; ++number) {
        const std::string name = std::to_string(number);
        html.append(R"(<section class="group)").append(name);
        html.append(R"("><div><p class="row" id="row)").append(name);
        html.append(R"("></p></div></section>)");
        css.append(".group").append(name).append(" .row { width: ").append(name).append("px }\n");
        css.append(".group").append(name).append(" > .row { height: 1px }\n");
    }
    const Cascade cascade(html, {css});

    for (int number = 0; number < 150; ++number) {
        const std::string name = std::to_string(number);
        CHECK(cascade.value("row" + name, "width") == name + "px");
        CHECK(cascade.value("row" + name, "height") == "auto");
    }
}

TEST_CASE("the copy of the inherited values is the same as a copy of each inherited property") {
    // A value that is not the initial one for each inherited property.
    rakit::ui::Style from;
    from.font_size = 7.0F;
    from.color = rakit::ui::Color{.red = 1, .green = 2, .blue = 3, .alpha = 4};
    from.font_families[0].word_count = 1;
    from.font_family_count = 1;
    from.font_weight = 700.0F;
    from.font_style = rakit::ui::FontStyle::italic;
    from.line_height =
        rakit::ui::LineHeight{.value = 2.0F, .type = rakit::ui::LineHeightType::number};
    from.letter_spacing = rakit::ui::pixels(3.0F);
    from.text_align = rakit::ui::TextAlign::center;
    from.white_space = rakit::ui::WhiteSpace::pre;
    from.text_shadows[0].x = 5.0F;
    from.text_shadow_count = 1;
    from.pointer_events = rakit::ui::PointerEvents::none;
    from.accent_color = rakit::ui::Color{.red = 5, .green = 6, .blue = 7, .alpha = 8};
    from.accent_mix = 9;
    from.accent_color_auto = false;
    // Values that do not inherit.
    from.width = rakit::ui::pixels(1.0F);
    from.color_mix = 1;

    rakit::ui::Style expected;
    for (std::size_t number = 0; number < rakit::ui::longhand_count; ++number) {
        const auto property = static_cast<rakit::ui::Property>(number);
        if (!rakit::ui::inherits(property)) {
            continue;
        }
        const rakit::ui::Style before = expected;
        rakit::ui::copy_value(property, from, expected);
        // A new inherited property needs its value above.
        CHECK(!(expected == before));
    }
    rakit::ui::Style copied;
    rakit::ui::copy_inherited_values(from, copied);
    CHECK(copied == expected);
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
    CHECK(cascade.value("d", "float") == "<not supported>");
}

// The expected colors in the color function tests are the computed values of
// Chrome 158 for the same declarations. The keyword none is different: Rakit
// computes it as 0, but Chrome keeps none in the computed value. Both draw 0.
TEST_CASE("cascade reads rgb() and rgba() with commas") {
    const Cascade cascade(
        R"(<p id="a"></p><p id="b"></p><p id="c"></p><p id="d"></p><p id="e"></p>)"
        R"(<p id="f"></p>)",
        {
            "#a { background-color: rgb(1, 2, 3) }"
            "#b { background-color: RGBA( 0 , 0 , 0 , .5 ) }"
            "#c { background-color: rgb(1,2,3,0.123) }"
            "#d { background-color: rgba(1, 2, 3) }"
            "#e { background-color: rgb(100%, 50%, 0%, 50.5%) }"
            "#f { background-color: rgb(1.5, 2.5, 3.4) }",
        });

    CHECK(cascade.value("a", "background-color") == "rgb(1, 2, 3)");
    CHECK(cascade.value("b", "background-color") == "rgba(0, 0, 0, 0.5)");
    CHECK(cascade.value("c", "background-color") == "rgba(1, 2, 3, 0.12)");
    CHECK(cascade.value("d", "background-color") == "rgb(1, 2, 3)");
    CHECK(cascade.value("e", "background-color") == "rgba(255, 128, 0, 0.506)");
    CHECK(cascade.value("f", "background-color") == "rgb(2, 3, 3)");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade reads rgb() with spaces and a '/' before the alpha value") {
    const Cascade cascade(
        R"(<p id="a"></p><p id="b"></p><p id="c"></p><p id="d"></p><p id="e"></p>)",
        {
            "#a { background-color: rgb(255 0 0 / 50%) }"
            "#b { background-color: rgb(100% 128 0) }"
            "#c { background-color: rgba(1 2 3/0.25) }"
            // none is a missing value, which is 0.
            "#d { background-color: rgb(none 2 3) }"
            "#e { background-color: rgb(1 2 3 / none) }",
        });

    CHECK(cascade.value("a", "background-color") == "rgba(255, 0, 0, 0.5)");
    CHECK(cascade.value("b", "background-color") == "rgb(255, 128, 0)");
    CHECK(cascade.value("c", "background-color") == "rgba(1, 2, 3, 0.25)");
    CHECK(cascade.value("d", "background-color") == "rgb(0, 2, 3)");
    CHECK(cascade.value("e", "background-color") == "rgba(1, 2, 3, 0)");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade limits the channels and the alpha value of rgb() to their range") {
    const Cascade cascade(R"(<p id="a"></p><p id="b"></p><p id="c"></p><p id="d"></p>)",
                          {
                              "#a { background-color: rgb(300, -5, 0) }"
                              "#b { background-color: rgb(-1e9 1e9 200% / 2) }"
                              "#c { background-color: rgba(0, 0, 0, -1) }"
                              "#d { background-color: rgb(0 0 0 / 150%) }",
                          });

    CHECK(cascade.value("a", "background-color") == "rgb(255, 0, 0)");
    CHECK(cascade.value("b", "background-color") == "rgb(0, 255, 255)");
    CHECK(cascade.value("c", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(cascade.value("d", "background-color") == "rgb(0, 0, 0)");
}

TEST_CASE("cascade reads hsl() and hsla() in both forms") {
    const Cascade cascade(
        R"(<p id="a"></p><p id="b"></p><p id="c"></p><p id="d"></p><p id="e"></p>)"
        R"(<p id="f"></p><p id="g"></p>)",
        {
            "#a { background-color: hsl(120, 100%, 50%) }"
            "#b { background-color: hsla(120, 100%, 50%, 0.3) }"
            "#c { background-color: hsl(210 40% 96.1%) }"
            "#d { background-color: hsl(30 50% 50%) }"
            "#e { background-color: hsl(60 100 37.6 / 30%) }"
            "#f { background-color: hsl(120deg, 100%, 25%, 20%) }"
            "#g { background-color: hsl(none 100% 50%) }",
        });

    CHECK(cascade.value("a", "background-color") == "rgb(0, 255, 0)");
    CHECK(cascade.value("b", "background-color") == "rgba(0, 255, 0, 0.3)");
    CHECK(cascade.value("c", "background-color") == "rgb(241, 245, 249)");
    CHECK(cascade.value("d", "background-color") == "rgb(191, 128, 64)");
    CHECK(cascade.value("e", "background-color") == "rgba(192, 192, 0, 0.3)");
    CHECK(cascade.value("f", "background-color") == "rgba(0, 128, 0, 0.2)");
    CHECK(cascade.value("g", "background-color") == "rgb(255, 0, 0)");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade reads the hue of a color as an angle and wraps it") {
    const Cascade cascade(
        R"(<p id="a"></p><p id="b"></p><p id="c"></p><p id="d"></p><p id="e"></p>)"
        R"(<p id="f"></p><p id="g"></p><p id="h"></p><p id="i"></p>)",
        {
            "#a { background-color: hsl(0.5turn 100% 25% / 0.25) }"
            "#b { background-color: hsl(3.14159rad 100% 50%) }"
            "#c { background-color: hsl(200GRAD 100% 50%) }"
            "#d { background-color: hsl(-120, 100%, 50%) }"
            "#e { background-color: hsl(480 100% 50%) }"
            "#f { background-color: hsl(1e3 50% 50%) }"
            // The rest after whole turns is exact also for large hues. Chrome
            // reads a hue above the largest float as 0.
            "#g { background-color: hsl(1e20 100% 50%) }"
            "#h { background-color: hsl(-1e20 100% 50%) }"
            "#i { background-color: hsl(1e39 100% 50%) }",
        });

    CHECK(cascade.value("a", "background-color") == "rgba(0, 128, 128, 0.25)");
    CHECK(cascade.value("b", "background-color") == "rgb(0, 255, 255)");
    CHECK(cascade.value("c", "background-color") == "rgb(0, 255, 255)");
    CHECK(cascade.value("d", "background-color") == "rgb(0, 0, 255)");
    CHECK(cascade.value("e", "background-color") == "rgb(0, 255, 0)");
    CHECK(cascade.value("f", "background-color") == "rgb(149, 64, 191)");
    CHECK(cascade.value("g", "background-color") == "rgb(170, 0, 255)");
    CHECK(cascade.value("h", "background-color") == "rgb(170, 255, 0)");
    CHECK(cascade.value("i", "background-color") == "rgb(255, 0, 0)");
}

TEST_CASE("cascade limits the saturation and the lightness of hsl() to their range") {
    const Cascade cascade(R"(<p id="a"></p><p id="b"></p><p id="c"></p><p id="d"></p>)",
                          {
                              "#a { background-color: hsl(120, 150%, 50%) }"
                              "#b { background-color: hsl(120, -10%, 50%) }"
                              "#c { background-color: hsl(120 100% 150%) }"
                              "#d { background-color: hsl(0 150% 30%) }",
                          });

    CHECK(cascade.value("a", "background-color") == "rgb(0, 255, 0)");
    CHECK(cascade.value("b", "background-color") == "rgb(128, 128, 128)");
    CHECK(cascade.value("c", "background-color") == "rgb(255, 255, 255)");
    CHECK(cascade.value("d", "background-color") == "rgb(153, 0, 0)");
}

TEST_CASE("cascade reads hwb() colors") {
    const Cascade cascade(R"(<p id="a"></p><p id="b"></p><p id="c"></p><p id="d"></p>)"
                          R"(<p id="e"></p><p id="f"></p><p id="g"></p>)",
                          {
                              "#a { background-color: hwb(200 20% 30%) }"
                              "#b { background-color: hwb(0 60% 60%) }"
                              "#c { background-color: hwb(90 10 20 / 0.5) }"
                              "#d { background-color: hwb(none 0% 0%) }"
                              // Chrome limits white and black to 0 or more
                              // only.
                              "#e { background-color: hwb(0 150% 50%) }"
                              "#f { background-color: hwb(0 -20% 50%) }"
                              "#g { background-color: hwb(30 0% -50%) }",
                          });

    CHECK(cascade.value("a", "background-color") == "rgb(51, 136, 179)");
    CHECK(cascade.value("b", "background-color") == "rgb(128, 128, 128)");
    CHECK(cascade.value("c", "background-color") == "rgba(115, 204, 26, 0.5)");
    CHECK(cascade.value("d", "background-color") == "rgb(255, 0, 0)");
    CHECK(cascade.value("e", "background-color") == "rgb(191, 191, 191)");
    CHECK(cascade.value("f", "background-color") == "rgb(128, 0, 0)");
    CHECK(cascade.value("g", "background-color") == "rgb(255, 128, 0)");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade gives a warning for a color function that Chrome rejects") {
    // Each declaration is not valid in Chrome, so the earlier one stays.
    const std::array<std::string_view, 26> values = {
        "rgb(100%, 128, 0)", "rgb(none, 0, 0)",       "rgb(none, none, none)",
        "rgb(1, 2, 3,)",     "rgb(1,, 2, 3)",         "rgb(1, 2, 3, 4, 5)",
        "rgb(1 2, 3)",       "rgb(10px 0 0)",         "rgb(1 2)",
        "rgb(1 2 3 4)",      "rgb(1 2 3 /)",          "rgb(/ 1 2 3)",
        "rgb(1 / 2 3)",      "rgb(1 2 3 / 4 5)",      "rgb(1 2 3 * 0.5)",
        "rgb(1 2 3 / 1deg)", "rgb(calc(1px) 2 3)",    "rgb(1 2 3) red",
        "hsl(120, 100, 50)", "hsl(none, 100%, 50%)",  "hsl(1px 2% 3%)",
        "hsl(10% 50% 50%)",  "hsl(0 50% 50% / 1deg)", "hwb(120, 0%, 0%)",
        "hwb(10% 0% 0%)",    "hwb(0 0% 0% / 1deg)",
    };
    for (const std::string_view value : values) {
        const std::string text(value);
        const Cascade cascade(R"(<p id="a"></p>)",
                              {"#a { background-color: red; background-color: " + text + " }"});

        const bool kept = cascade.value("a", "background-color") == "rgb(255, 0, 0)";
        const bool warned = cascade.diagnostics() ==
                            "warning a.css 1:47 the value '" + text +
                                "' of 'background-color' is not supported: use a color name, "
                                "#rgb, #rgba, #rrggbb, #rrggbbaa, rgb(), rgba(), hsl(), hsla(), "
                                "hwb(), lab(), lch(), oklab(), oklch(), color(), color-mix(), "
                                "transparent or currentcolor\n";
        if (!kept || !warned) {
            std::printf("value: %s\n%s", text.c_str(), cascade.diagnostics().c_str());
        }
        CHECK(kept);
        CHECK(warned);
    }
}

// A color, and the computed background-color that Rakit gives for it: the
// color that Chrome 158 draws, in bytes.
using ColorCase = std::pair<std::string_view, std::string_view>;

// Checks the computed background-color of each case, and that no case gives
// a warning. The color of the element is rgb(51, 102, 153).
static void check_colors(std::span<const ColorCase> cases) {
    for (const auto& [css, expected] : cases) {
        const Cascade cascade(R"(<p id="a"></p>)",
                              {"#a { color: #369; background-color: " + std::string(css) + " }"});

        const std::string computed = cascade.value("a", "background-color");
        const bool same = computed == expected && cascade.diagnostics().empty();
        if (!same) {
            std::printf("%.*s\n  expected %.*s\n  computed %s\n%s", static_cast<int>(css.size()),
                        css.data(), static_cast<int>(expected.size()), expected.data(),
                        computed.c_str(), cascade.diagnostics().c_str());
        }
        CHECK(same);
    }
}

// Checks that each value gives a warning, and that the declaration before it
// stays.
static void check_invalid_colors(std::span<const std::string_view> values) {
    for (const std::string_view value : values) {
        const std::string text(value);
        const Cascade cascade(R"(<p id="a"></p>)",
                              {"#a { background-color: red; background-color: " + text + " }"});

        const bool kept = cascade.value("a", "background-color") == "rgb(255, 0, 0)";
        const bool warned = cascade.diagnostics().starts_with("warning a.css 1:47 the value '" +
                                                              text + "' of 'background-color'");
        if (!kept || !warned) {
            std::printf("value: %s\n%s", text.c_str(), cascade.diagnostics().c_str());
        }
        CHECK(kept);
        CHECK(warned);
    }
}

TEST_CASE("cascade reads lab() and lch() colors") {
    constexpr std::array<ColorCase, 18> cases = {
        {
            {"lab(50 40 -20)", "rgb(171, 90, 154)"},
            {"lab(90 -10 60 / 0.5)", "rgba(235, 230, 106, 0.5)"},
            // Colors outside sRGB: each channel has its own limit.
            {"lab(50 150 0)", "rgb(255, 0, 128)"},
            {"lab(100% 100% -100%)", "rgb(255, 121, 255)"},
            // none is a missing value, which is 0.
            {"lab(none 20 20)", "rgb(39, 0, 0)"},
            {"lab(50 20 20 / none)", "rgba(158, 105, 86, 0)"},
            {"LAB(50% 20% -20%)", "rgb(145, 104, 162)"},
            // The lightness is from 0 to 100.
            {"lab(150 0 0)", "rgb(255, 255, 255)"},
            {"lab(-10 20 20)", "rgb(39, 0, 0)"},
            {"lch(60 50 120deg)", "rgb(118, 156, 62)"},
            {"lch(40 80 0.5turn / 50%)", "rgba(0, 120, 92, 0.5)"},
            {"lch(50 200 30)", "rgb(255, 0, 3)"},
            {"lch(50% 100% 0)", "rgb(255, 0, 128)"},
            {"lch(50 30 none)", "rgb(166, 98, 120)"},
            // The chroma is not below 0, and a hue is an angle on a circle.
            {"lch(50 -10 30)", "rgb(119, 119, 119)"},
            {"lch(50 10 -30)", "rgb(131, 114, 128)"},
            {"lch(50 10 330)", "rgb(131, 114, 128)"},
            {"lch(50 10 1e40)", "rgb(136, 113, 119)"},
        },
    };
    check_colors(cases);
}

TEST_CASE("cascade reads oklab() and oklch() colors") {
    constexpr std::array<ColorCase, 15> cases = {
        {
            {"oklab(0.6 0.1 -0.1)", "rgb(159, 99, 186)"},
            {"oklab(80% 40% 0%)", "rgb(255, 142, 185)"},
            {"oklab(0.5 none 0.1 / 0.25)", "rgba(121, 96, 6, 0.25)"},
            {"oklab(1.5 0 0)", "rgb(255, 255, 255)"},
            {"oklab(-0.5 0 0)", "rgb(0, 0, 0)"},
            {"oklch(0.628 0.2577 29.23)", "rgb(255, 0, 0)"},
            {"oklch(0.7 0.4 30)", "rgb(255, 0, 0)"},
            {"oklch(70% 0.1 200)", "rgb(64, 177, 183)"},
            {"oklch(0.637 0.237 25.331)", "rgb(251, 44, 54)"},
            {"oklch(0.985 0 0)", "rgb(250, 250, 250)"},
            {"oklch(0.5 0.1 none)", "rgb(144, 73, 97)"},
            {"oklch(0.5 0.1 0.25turn)", "rgb(121, 96, 6)"},
            {"oklch(0.5 0.1 1rad)", "rgb(141, 83, 34)"},
            {"oklch(0.5 -0.1 0)", "rgb(99, 99, 99)"},
            {"oklch(0.5 100% 0)", "rgb(240, 0, 90)"},
        },
    };
    check_colors(cases);
}

TEST_CASE("cascade reads color() in each color space") {
    constexpr std::array<ColorCase, 25> cases = {
        {
            {"color(srgb 0.2 0.4 0.6)", "rgb(51, 102, 153)"},
            {"color(srgb 50% 120% -10%)", "rgb(128, 255, 0)"},
            {"color(SRGB none none none / 50%)", "rgba(0, 0, 0, 0.5)"},
            {"color(srgb-linear 0.2 0.4 0.6)", "rgb(124, 170, 203)"},
            {"color(display-p3 1 0 0)", "rgb(255, 0, 0)"},
            {"color(display-p3 0.3 0.6 0.2 / 0.5)", "rgba(36, 155, 25, 0.5)"},
            {"color(a98-rgb 0.5 0.2 0.8)", "rgb(147, 48, 209)"},
            {"color(prophoto-rgb 0.4 0.4 0.4)", "rgb(121, 121, 121)"},
            // The curve of prophoto-rgb has no line near 0, as in Chrome.
            {"color(prophoto-rgb 0.02 0.03 0.04)", "rgb(0, 7, 11)"},
            {"color(rec2020 0 1 0)", "rgb(0, 255, 0)"},
            {"color(rec2020 0.5 0.5 0.5)", "rgb(139, 139, 139)"},
            {"color(rec2020 0.05 0.08 0.09)", "rgb(19, 37, 39)"},
            {"color(xyz 0.2 0.3 0.4)", "rgb(0, 167, 164)"},
            {"color(xyz-d50 0.2 0.3 0.4)", "rgb(0, 168, 189)"},
            {"color(xyz-d65 0.2 0.3 0.4)", "rgb(0, 167, 164)"},
            {"color(xyz 50% 50% 50%)", "rgb(204, 183, 180)"},
            // A channel below 0 has the curve of its positive value.
            {"color(srgb-linear -0.5 0.5 1.5)", "rgb(0, 188, 255)"},
            {"color(display-p3 -0.5 0.5 1.5)", "rgb(0, 132, 255)"},
            {"color(a98-rgb -0.5 0.5 1.5)", "rgb(0, 129, 255)"},
            {"color(prophoto-rgb -0.5 0.01 1.5)", "rgb(0, 69, 255)"},
            {"color(rec2020 -0.5 0.05 1.5)", "rgb(0, 45, 255)"},
            // Numbers past the range of a float.
            {"color(srgb 1e40 0 0)", "rgb(255, 0, 0)"},
            {"color(xyz 1e30 1e30 1e30)", "rgb(255, 255, 255)"},
            {"color(srgb 1 0 0 / 2)", "rgb(255, 0, 0)"},
            {"color(srgb 1 0 0 / -1)", "rgba(255, 0, 0, 0)"},
        },
    };
    check_colors(cases);
}

TEST_CASE("cascade gives a warning for a color space function that is not valid") {
    // Chrome does not accept these values, except the form with from, which
    // Rakit does not read.
    const std::array<std::string_view, 26> values = {
        "lab(50, 20, 20)",
        "lab(50 20)",
        "lab(50 20 20 20)",
        "lab(50deg 20 20)",
        "lab(50 20deg 20)",
        "lab(50 20 20 / 1deg)",
        "lab(50 20 20 /)",
        "lch(50 10 20%)",
        "lch(50 10deg 20)",
        "oklab(0.5, 0.1, 0.1)",
        "oklch(0.5 0.1 20%)",
        "oklch(0.5 0.1)",
        "oklch(calc(0.5px) 0.1 20)",
        "oklch(from red l c h)",
        "color()",
        "color(srgb)",
        "color(srgb 1 0)",
        "color(srgb 1 0 0 0)",
        "color(srgb 1, 0, 0)",
        "color(srgb 1 0deg 0)",
        "color(1 0 0)",
        "color(srgb/1 0 0)",
        "color(lab 50 20 20)",
        "color(--profile 1 0 0)",
        "color(srgb 1 0 0) red",
        "colour(srgb 1 0 0)",
    };
    check_invalid_colors(values);
}

TEST_CASE("cascade mixes two colors with color-mix() in each color space") {
    constexpr std::array<ColorCase, 22> cases = {
        {
            {"color-mix(in srgb, red, blue)", "rgb(128, 0, 128)"},
            {"color-mix(in srgb, red 25%, blue)", "rgb(64, 0, 191)"},
            {"color-mix(in srgb, red, blue 25%)", "rgb(191, 0, 64)"},
            {"color-mix(in srgb, 25% red, blue)", "rgb(64, 0, 191)"},
            {"color-mix(in srgb-linear, red, blue)", "rgb(188, 0, 188)"},
            {"color-mix(in display-p3, red, lime)", "rgb(180, 150, 26)"},
            // Green is 128 in Chrome, whose matrix for a98-rgb has fewer digits:
            // there, the green of red is -0.006 and not 0.
            {"color-mix(in a98-rgb, red, lime)", "rgb(200, 129, 0)"},
            {"color-mix(in prophoto-rgb, red, blue)", "rgb(186, 3, 157)"},
            {"color-mix(in rec2020, red, blue)", "rgb(162, 19, 147)"},
            {"color-mix(in lab, red, blue)", "rgb(193, 0, 136)"},
            {"color-mix(in lab, oklch(0.7 0.15 200), white)", "rgb(146, 221, 225)"},
            {"color-mix(in oklab, red, blue)", "rgb(140, 83, 162)"},
            {"color-mix(red, blue)", "rgb(140, 83, 162)"},
            {"color-mix(in xyz, red, blue)", "rgb(188, 0, 188)"},
            {"color-mix(in xyz-d50, red, blue)", "rgb(188, 0, 188)"},
            {"color-mix(in xyz-d65, red, blue)", "rgb(188, 0, 188)"},
            {"color-mix(in hsl, red, blue)", "rgb(255, 0, 255)"},
            {"color-mix(in hsl, red 30%, lime 30%)", "rgba(255, 255, 0, 0.6)"},
            {"color-mix(in hwb, red, blue)", "rgb(255, 0, 255)"},
            {"color-mix(in lch, red, blue)", "rgb(245, 0, 134)"},
            {"color-mix(in lch decreasing hue, red, blue)", "rgb(245, 0, 134)"},
            {"color-mix(in oklch, red, blue)", "rgb(186, 0, 194)"},
        },
    };
    check_colors(cases);
}

TEST_CASE("cascade mixes hues with the hue method of color-mix()") {
    constexpr std::array<ColorCase, 11> cases = {
        {
            {"color-mix(in oklch shorter hue, red, blue)", "rgb(186, 0, 194)"},
            {"color-mix(in oklch longer hue, red, blue)", "rgb(0, 147, 0)"},
            {"color-mix(in oklch increasing hue, red, blue)", "rgb(0, 147, 0)"},
            {"color-mix(in oklch decreasing hue, red, blue)", "rgb(186, 0, 194)"},
            {
                "color-mix(in oklch longer hue, oklch(0.6 0.1 40), oklch(0.6 0.1 40))",
                "rgb(35, 142, 169)",
            },
            {
                "color-mix(in oklch longer hue, oklch(0.6 0.1 200), oklch(0.6 0.1 40))",
                "rgb(137, 114, 179)",
            },
            {
                "color-mix(in oklch longer hue, oklch(0.6 0.1 300), oklch(0.6 0.1 40))",
                "rgb(51, 147, 119)",
            },
            {
                "color-mix(in hsl shorter hue, hsl(350 100% 50%), hsl(30 100% 50%))",
                "rgb(255, 43, 0)",
            },
            {
                "color-mix(in hsl increasing hue, hsl(350 100% 50%), hsl(30 100% 50%))",
                "rgb(255, 43, 0)",
            },
            {
                "color-mix(in hsl decreasing hue, hsl(30 100% 50%), hsl(30 100% 50%))",
                "rgb(255, 128, 0)",
            },
            {"COLOR-MIX(IN OKLCH LONGER HUE, RED, BLUE)", "rgb(0, 147, 0)"},
        },
    };
    check_colors(cases);
}

TEST_CASE("cascade reads the percentages and the alpha values of color-mix()") {
    // A sum above 100% has no effect on the alpha value, and a sum below 100%
    // makes the color more transparent.
    constexpr std::array<ColorCase, 9> cases = {
        {
            {"color-mix(in srgb, red 80%, blue 80%)", "rgb(128, 0, 128)"},
            {"color-mix(in srgb, red 20%, blue 20%)", "rgba(128, 0, 128, 0.4)"},
            {"color-mix(in srgb, red 0%, blue 0%)", "rgba(128, 0, 128, 0)"},
            {"color-mix(in srgb, red 100%, blue)", "rgb(255, 0, 0)"},
            {"color-mix(in srgb, red, blue 100%)", "rgb(0, 0, 255)"},
            {"color-mix(in oklab, #3b82f6 50%, transparent)", "rgba(59, 130, 246, 0.5)"},
            {"color-mix(in srgb, rgb(255 0 0 / 0.2), blue)", "rgba(43, 0, 213, 0.6)"},
            {"color-mix(in oklch, rgb(255 0 0 / 0.5) 30%, transparent)", "rgba(255, 0, 0, 0.15)"},
            {"color-mix(in srgb, transparent, transparent)", "rgba(0, 0, 0, 0)"},
        },
    };
    check_colors(cases);
}

TEST_CASE("cascade mixes nested colors, grays and colors outside sRGB with color-mix()") {
    // A gray has no hue, so the hue of the other color stays. The result of
    // an inner color-mix() keeps its full precision.
    constexpr std::array<ColorCase, 11> cases = {
        {
            // Red is 115.48 in Chrome, where white has a chroma of 0.00005 from
            // float rounding. The exact value is above 115.5.
            {"color-mix(in oklch, white, blue)", "rgb(116, 163, 255)"},
            {"color-mix(in lch, blue, gray)", "rgb(110, 79, 192)"},
            {"color-mix(in hsl, white, blue)", "rgb(159, 159, 223)"},
            {"color-mix(in hwb, black, rgb(0 128 255))", "rgb(0, 64, 128)"},
            {"color-mix(in oklab, color-mix(in srgb, red, blue), white 75%)", "rgb(226, 197, 223)"},
            {
                "color-mix(in srgb, color-mix(in srgb, color-mix(in srgb, white, black), black), "
                "white)",
                "rgb(159, 159, 159)",
            },
            {"color-mix(in oklch, oklch(0.7 0.4 30), oklch(0.7 0.4 90))", "rgb(255, 0, 0)"},
            {"color-mix(in hsl, hsl(120deg 10% 20%), hsl(30deg 30% 40%))", "rgb(84, 92, 61)"},
            {"color-mix(in hwb, hwb(120 80% 60%), hwb(30 10% 20%))", "rgb(143, 153, 115)"},
            {"color-mix(in hsl, color(display-p3 0 1 0), white 50%)", "rgb(16, 255, 54)"},
            {"color-mix(in srgb, rgb(10.4 20.6 30.5), rgb(11.4 21.6 31.5))", "rgb(11, 21, 31)"},
        },
    };
    check_colors(cases);
}

TEST_CASE("cascade fills a missing component of color-mix() from the other color") {
    // A missing component stays missing in a space with the same type of
    // component: red and x, lightness, chroma and saturation, hue, or a and b.
    constexpr std::array<ColorCase, 15> cases = {
        {
            {"color-mix(in oklch, oklch(none 0.1 30), oklch(0.7 0.2 90))", "rgb(225, 133, 40)"},
            {"color-mix(in oklch, oklch(0.5 none 30), oklch(0.7 0.2 90))", "rgb(209, 87, 0)"},
            {"color-mix(in oklch, oklch(0.5 0.1 none), oklch(0.7 0.2 90))", "rgb(163, 122, 0)"},
            {"color-mix(in oklch, oklch(0.5 0.1 none), oklch(0.7 0.2 none))", "rgb(197, 84, 124)"},
            {
                "color-mix(in srgb, rgb(255 0 0 / none), rgb(0 0 255 / 0.5))",
                "rgba(128, 0, 128, 0.5)",
            },
            {
                "color-mix(in srgb, rgb(255 0 0 / none), rgb(0 0 255 / none))",
                "rgba(128, 0, 128, 0)",
            },
            {"color-mix(in srgb, color(srgb none 0.5 0), color(srgb 1 0 0))", "rgb(255, 64, 0)"},
            {
                "color-mix(in display-p3, color(srgb none 0.5 0), color(display-p3 1 0 0))",
                "rgb(255, 24, 0)",
            },
            {"color-mix(in xyz, color(srgb none 0.5 0), color(xyz 1 0 0))", "rgb(255, 0, 65)"},
            {"color-mix(in oklch, lab(none 20 30), oklch(0.7 0.2 90))", "rgb(255, 0, 0)"},
            {"color-mix(in oklch, hsl(none 50% 50%), oklch(0.7 0.2 90))", "rgb(178, 127, 0)"},
            {"color-mix(in oklch, hsl(30 none 50%), oklch(0.7 0.2 90))", "rgb(190, 132, 0)"},
            {"color-mix(in oklab, lab(50 none 30), oklab(0.7 0.2 0.1))", "rgb(241, 59, 69)"},
            {"color-mix(in hsl, color(srgb none 0.5 0), hsl(200 50% 50%))", "rgb(24, 167, 120)"},
            {"color-mix(in lch, hwb(none 20% 20%), lch(50 40 200))", "rgb(0, 137, 146)"},
        },
    };
    check_colors(cases);
}

TEST_CASE("cascade fills a set of missing components of color-mix() from the other color") {
    // The color without lightness is a and b together, chroma and hue
    // together, or saturation and hue together. The color without hue is
    // whiteness and blackness together, or lightness and chroma or saturation
    // together. A color with no component at all adds nothing. A space with no
    // chroma or saturation gets no lightness from the other color.
    constexpr std::array<ColorCase, 17> cases = {
        {
            {"color-mix(in oklch, lab(50 none none), oklch(0.6 0.1 200))", "rgb(0, 141, 147)"},
            {"color-mix(in oklab, oklch(0.5 none none), oklab(0.6 0.1 0.2))", "rgb(196, 65, 0)"},
            {"color-mix(in lab, hsl(none none 50%), lab(60 20 20))", "rgb(177, 122, 102)"},
            {"color-mix(in hsl, lab(50 none none), hsl(200 50% 40%))", "rgb(55, 129, 166)"},
            {"color-mix(in oklab, oklch(0.5 none 20), oklab(0.6 0.1 0.2))", "rgb(158, 97, 30)"},
            {"color-mix(in oklab, oklch(0.5 0.1 none), oklab(0.6 0.1 0.2))", "rgb(178, 81, 28)"},
            {"color-mix(in lch, #369, hwb(100 none none))", "rgb(0, 112, 113)"},
            {"color-mix(in oklch, #369, hwb(100 none none))", "rgb(0, 116, 116)"},
            {"color-mix(in oklab, blue, hwb(100 none none))", "rgb(0, 170, 192)"},
            {"color-mix(in lab, blue, hwb(100 none none))", "rgb(129, 144, 168)"},
            {"color-mix(in hwb, #369, lch(none none 100))", "rgb(51, 102, 153)"},
            {"color-mix(in hwb, #369, hsl(100 none none))", "rgb(51, 102, 153)"},
            {"color-mix(in oklab, rgb(none none none), oklab(0.6 0.1 0.2))", "rgb(214, 82, 0)"},
            {"color-mix(in hwb, hsl(none none none), hwb(200 50% 40%))", "rgb(128, 145, 153)"},
            {
                "color-mix(in srgb, lab(none none none), color(srgb 0.6 0.4 0.2))",
                "rgb(153, 102, 51)",
            },
            {"color-mix(in srgb, lab(none none 20), color(srgb 0.6 0.4 0.2))", "rgb(85, 50, 9)"},
            {"color-mix(in xyz, rgb(none none 50), color(xyz 0.6 0.4 0.2))", "rgb(255, 116, 77)"},
        },
    };
    check_colors(cases);
}

TEST_CASE("cascade limits the lightness of a color-mix() result") {
    // The colors outside sRGB have a lightness below 0% or above 100%.
    constexpr std::array<ColorCase, 5> cases = {
        {
            {"color-mix(in lch, color(srgb-linear -0.1 -0.2 -0.3), white)", "rgb(58, 0, 0)"},
            {"color-mix(in lab, color(srgb-linear -0.1 -0.2 -0.3), white)", "rgb(58, 0, 0)"},
            {
                "color-mix(in oklab, color(srgb-linear -0.1 -0.2 -0.3), oklab(0.8 0 0))",
                "rgb(12, 3, 0)",
            },
            {"color-mix(in lab, color(srgb 2 2 2), color(srgb 2 1 2))", "rgb(255, 215, 255)"},
            {"color-mix(in lch, color(srgb 2 1 2), color(srgb 2 1 2))", "rgb(255, 147, 255)"},
        },
    };
    check_colors(cases);
}

TEST_CASE("cascade mixes currentcolor with color-mix()") {
    constexpr std::array<ColorCase, 8> cases = {
        {
            {"color-mix(in oklab, currentcolor, white)", "rgb(151, 177, 205)"},
            {"color-mix(in srgb, currentColor 20%, transparent)", "rgba(51, 102, 153, 0.2)"},
            {"color-mix(in oklab, currentcolor 20%, transparent)", "rgba(51, 102, 153, 0.2)"},
            {"color-mix(in srgb, currentcolor, currentcolor)", "rgb(51, 102, 153)"},
            {"color-mix(in hsl, currentcolor, lime)", "rgb(29, 201, 158)"},
            {
                "color-mix(in oklch, white 30%, color-mix(in srgb, currentcolor, red))",
                "rgb(188, 113, 126)",
            },
            {
                "color-mix(in oklch, color-mix(in srgb, currentcolor, red), white 30%)",
                "rgb(188, 113, 126)",
            },
            {
                "color-mix(in oklab, color-mix(in srgb, currentcolor, red), "
                "color-mix(in hsl, blue 20%, currentcolor 20%))",
                "rgba(125, 68, 114, 0.7)",
            },
        },
    };
    check_colors(cases);
}

TEST_CASE("cascade mixes currentcolor in each property that has a color") {
    const Cascade cascade(
        R"(<div id="a"><p id="b"></p></div>)",
        {
            "#a { color: #c08040; accent-color: color-mix(in srgb, currentcolor, black);\n"
            "  border: 1px solid color-mix(in srgb, currentcolor, black);\n"
            "  border-left-color: color-mix(in srgb, currentcolor 25%, black);\n"
            "  box-shadow: 1px 1px color-mix(in srgb, currentcolor, black);\n"
            "  background-image: linear-gradient(color-mix(in srgb, currentcolor, black), red) }\n"
            // The color property itself uses the color of the parent.
            "#b { color: color-mix(in srgb, currentcolor, black);\n"
            "  background-color: color-mix(in srgb, currentcolor, black) }",
        });

    CHECK(cascade.value("a", "accent-color") == "rgb(96, 64, 32)");
    CHECK(cascade.value("a", "border-top-color") == "rgb(96, 64, 32)");
    CHECK(cascade.value("a", "border-left-color") == "rgb(48, 32, 16)");
    CHECK(cascade.value("a", "box-shadow") == "rgb(96, 64, 32) 1px 1px 0px 0px");
    CHECK(cascade.value("a", "background-image") ==
          "linear-gradient(rgb(96, 64, 32), rgb(255, 0, 0))");
    CHECK(cascade.value("b", "color") == "rgb(96, 64, 32)");
    CHECK(cascade.value("b", "background-color") == "rgb(48, 32, 16)");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade gives a child a color-mix() with currentcolor that uses its own color") {
    // As in a browser, an inherited mix is not a color yet: each element
    // resolves it with its own color. A color property is a color.
    const Cascade cascade(
        R"(<div id="a"><p id="b"></p><p id="c"></p></div>)",
        {
            "#a { color: #369; text-shadow: 1px 1px color-mix(in srgb, currentcolor, black);\n"
            "  background-color: color-mix(in oklab, color-mix(in srgb, currentcolor, red),\n"
            "    color-mix(in hsl, blue 20%, currentcolor 20%));\n"
            "  border: 1px solid color-mix(in oklch, white 30%, color-mix(in srgb, currentcolor, "
            "red));\n"
            "  accent-color: color-mix(in oklab, currentcolor, white) }\n"
            "#b { color: #c08040; background-color: inherit; border: inherit }\n"
            "#c { color: inherit }",
        });

    CHECK(cascade.value("b", "text-shadow") == "rgb(96, 64, 32) 1px 1px 0px");
    CHECK(cascade.value("b", "background-color") == "rgba(223, 62, 88, 0.7)");
    CHECK(cascade.value("b", "border-top-color") == "rgb(240, 129, 106)");
    CHECK(cascade.value("b", "accent-color") == "rgb(225, 191, 161)");
    CHECK(cascade.value("c", "color") == "rgb(51, 102, 153)");
    CHECK(cascade.value("c", "text-shadow") == "rgb(26, 51, 77) 1px 1px 0px");
}

TEST_CASE("cascade reads 32 color-mix() functions one inside the other, and no more") {
    // Each function has currentcolor on its left side, so all of them are
    // open until the last one ends.
    const auto nested = [](int depth) {
        std::string text = "currentcolor";
        for (int level = 0; level < depth; ++level) {
            text.insert(0, "color-mix(in srgb, currentcolor, ").append(")");
        }
        return text;
    };

    const Cascade deepest(R"(<p id="a"></p>)",
                          {"#a { color: #369; background-color: " + nested(32) + " }"});
    const Cascade too_deep(R"(<p id="a"></p>)",
                           {"#a { color: #369; background-color: " + nested(33) + " }"});

    CHECK(deepest.value("a", "background-color") == "rgb(51, 102, 153)");
    CHECK(deepest.diagnostics().empty());
    CHECK(too_deep.value("a", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(too_deep.diagnostics().starts_with("warning a.css 1:37 the value 'color-mix("));
}

TEST_CASE("cascade gives an error when it has no memory for a color-mix() with currentcolor") {
    // Each count of allocations before the failure gives an error or the
    // full styles, never a style without its mix.
    const std::string mix = "color-mix(in srgb, currentcolor, black)";
    const std::array<std::pair<std::string_view, std::string>, 8> values = {
        {
            {"text-shadow", "1px 1px " + mix},
            {"box-shadow", mix + " 1px 1px"},
            {"color", mix},
            {"background-color", mix},
            {"border-color", mix},
            {"border", "1px solid " + mix},
            {"background-image", "linear-gradient(" + mix + ", red)"},
            {"background-image", "linear-gradient(red, " + mix + ")"},
        },
    };
    for (const auto& [property, value] : values) {
        const std::string sheet =
            "#a { color: #369 }\n#b { " + std::string(property) + ": " + value + " }";
        const std::string_view longhand =
            property.starts_with("border") ? std::string_view("border-top-color") : property;
        const Cascade full(R"(<div id="a"><p id="b"></p></div>)", {sheet});
        bool succeeded = false;
        for (std::size_t allowed = 0; allowed < 64 && !succeeded; ++allowed) {
            const Cascade cascade(R"(<div id="a"><p id="b"></p></div>)", {sheet}, allowed);

            if (cascade.error()) {
                CHECK(cascade.error() == Error::out_of_memory);
                continue;
            }
            succeeded = true;
            CHECK(cascade.value("b", longhand) == full.value("b", longhand));
            CHECK(cascade.diagnostics().empty());
        }
        CHECK(succeeded);
    }
}

TEST_CASE("cascade gives a warning for a color-mix() that is not valid") {
    const std::array<std::string_view, 28> values = {
        "color-mix()",
        "color-mix(in srgb)",
        "color-mix(in srgb, red)",
        "color-mix(in srgb, red, blue, lime)",
        "color-mix(in srgb, red, blue,)",
        "color-mix(in srgb red, blue)",
        "color-mix(in srgb,, red, blue)",
        "color-mix(srgb, red, blue)",
        "color-mix(in, red, blue)",
        "color-mix(in cmyk, red, blue)",
        "color-mix(in srgb shorter hue, red, blue)",
        "color-mix(in lch hue, red, blue)",
        "color-mix(in lch shorter, red, blue)",
        "color-mix(in lch hue shorter, red, blue)",
        "color-mix(in lch specified hue, red, blue)",
        "color-mix(in lch shorter hue hue, red, blue)",
        "color-mix(in srgb, red -10%, blue)",
        "color-mix(in srgb, red 110%, blue)",
        "color-mix(in srgb, red 20, blue)",
        "color-mix(in srgb, 20% red 20%, blue)",
        "color-mix(in srgb, 20%, blue)",
        "color-mix(in srgb, red none, blue)",
        "color-mix(in srgb, red blue, lime)",
        "color-mix(in srgb, rgb(1 2), blue)",
        "color-mix(in srgb, nocolor, blue)",
        "color-mix(in srgb, color-mix(in srgb, red), blue)",
        "color-mix(in srgb, red, blue) red",
        "color-mix(in srgb / red, blue)",
    };
    check_invalid_colors(values);
}

TEST_CASE("cascade reads a color function after the values of its var() calls") {
    const Cascade cascade(
        R"(<div style="--rgb: 13, 110, 253; --opacity: 0.5; --hue: 120deg">)"
        R"(<p id="a"></p><p id="b"></p></div>)",
        {
            "#a { background-color: rgba(var(--rgb), var(--opacity)) }"
            "#b { background-color: hsl(var(--hue) 100% 50% / var(--none, 25%)) }",
        });

    CHECK(cascade.value("a", "background-color") == "rgba(13, 110, 253, 0.5)");
    CHECK(cascade.value("b", "background-color") == "rgba(0, 255, 0, 0.25)");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade reads color functions in each property that takes a color") {
    const Cascade cascade(
        R"(<p id="a"></p><p id="b"></p><p id="c"></p><p id="d"></p>)",
        {
            "#a { color: rgba(0, 0, 255, .25); accent-color: rgb(10 20 30);"
            " border-top-color: hwb(0 0% 0%) }"
            "#b { border: 1px solid rgb(0, 128, 0); accent-color: red; accent-color: auto }"
            "#c { border-color: rgb(1,2,3) hsl(0 0% 50%);"
            " text-shadow: 1px 1px rgb(0 0 255), rgba(255,0,0,0.5) 1px 1px 2px }"
            "#d { box-shadow: hsl(0 100% 50%) 1px 2px, inset 0 0 0 1px rgb(1 2 3 / 25%);"
            " background-image: linear-gradient(rgb(255, 0, 0), hsl(240 100% 50%) 50%) }",
        });

    CHECK(cascade.value("a", "color") == "rgba(0, 0, 255, 0.25)");
    CHECK(cascade.value("a", "accent-color") == "rgb(10, 20, 30)");
    CHECK(cascade.value("b", "accent-color") == "auto");
    CHECK(cascade.value("a", "border-top-color") == "rgb(255, 0, 0)");
    CHECK(cascade.value("b", "border-left-color") == "rgb(0, 128, 0)");
    CHECK(cascade.value("b", "border-left-width") == "1px");
    CHECK(cascade.value("c", "border-top-color") == "rgb(1, 2, 3)");
    CHECK(cascade.value("c", "border-right-color") == "rgb(128, 128, 128)");
    CHECK(cascade.value("c", "border-bottom-color") == "rgb(1, 2, 3)");
    CHECK(cascade.value("c", "text-shadow") ==
          "rgb(0, 0, 255) 1px 1px 0px, rgba(255, 0, 0, 0.5) 1px 1px 2px");
    CHECK(cascade.value("d", "box-shadow") ==
          "rgb(255, 0, 0) 1px 2px 0px 0px, rgba(1, 2, 3, 0.25) 0px 0px 0px 1px inset");
    CHECK(cascade.value("d", "background-image") ==
          "linear-gradient(rgb(255, 0, 0), rgb(0, 0, 255) 50%)");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade accepts important only after a '!' and rejects a negative length") {
    const Cascade cascade(R"(<div id="a" style="width: 1px; height: 1px"></div>)",
                          {"div { width: 2px important; height: -0.5px !important }"});

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "1px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:14 the value '2px important' of 'width' is not supported: use auto, "
          "min-content, "
          "max-content, fit-content, or a length or percentage of 0 or more\n"
          "warning a.css 1:37 the value '-0.5px' of 'height' is not supported: use auto, "
          "min-content, "
          "max-content, fit-content, or a length or percentage of 0 or more\n");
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

TEST_CASE("cascade computes the box model properties in px, as a browser does") {
    const Cascade cascade(R"(<div id="a"></div>)",
                          {
                              "#a { box-sizing: border-box; min-width: 10px; max-width: 50%;"
                              " min-height: 2px; max-height: none; margin-top: -4px;"
                              " margin-right: auto; margin-bottom: 25%; margin-left: 1.5px;"
                              " padding-top: 3px; padding-right: 10%; border-left-width: thick;"
                              " border-left-style: solid; border-top-style: dashed;"
                              " border-top-width: thin }",
                          });

    CHECK(cascade.value("a", "box-sizing") == "border-box");
    CHECK(cascade.value("a", "min-width") == "10px");
    CHECK(cascade.value("a", "max-width") == "50%");
    CHECK(cascade.value("a", "min-height") == "2px");
    CHECK(cascade.value("a", "max-height") == "none");
    CHECK(cascade.value("a", "margin-top") == "-4px");
    CHECK(cascade.value("a", "margin-right") == "auto");
    CHECK(cascade.value("a", "margin-bottom") == "25%");
    CHECK(cascade.value("a", "margin-left") == "1.5px");
    CHECK(cascade.value("a", "padding-top") == "3px");
    CHECK(cascade.value("a", "padding-right") == "10%");
    CHECK(cascade.value("a", "padding-bottom") == "0px");
    CHECK(cascade.value("a", "border-left-width") == "5px");
    CHECK(cascade.value("a", "border-left-style") == "solid");
    CHECK(cascade.value("a", "border-top-width") == "1px");
    CHECK(cascade.value("a", "border-top-style") == "dashed");
    CHECK(cascade.diagnostics() == "warning a.css 1:284 the border style 'dashed' is not supported "
                                   "yet: the border is solid\n");
}

TEST_CASE("cascade gives the initial values of the box model properties") {
    const Cascade cascade(R"(<div><div id="a"></div></div>)", {});

    // With no user agent sheet, a div in another element has the initial
    // display of CSS.
    CHECK(cascade.value("a", "display") == "inline");
    CHECK(cascade.value("a", "box-sizing") == "content-box");
    CHECK(cascade.value("a", "min-width") == "0px");
    CHECK(cascade.value("a", "max-height") == "none");
    CHECK(cascade.value("a", "margin-left") == "0px");
    CHECK(cascade.value("a", "padding-left") == "0px");
    // The initial width is medium, but a border with no style has no width.
    CHECK(cascade.value("a", "border-right-width") == "0px");
    CHECK(cascade.value("a", "border-right-style") == "none");
    CHECK(cascade.value("a", "border-right-color") == "rgb(0, 0, 0)");
    CHECK(cascade.value("a", "font-size") == "16px");
}

TEST_CASE("cascade changes em, rem, vw, vh, vmin and vmax to px") {
    const Cascade cascade(R"(<html style="font-size: 20px"><body><div id="a"></div></body></html>)",
                          {
                              "div { font-size: 10px; width: 2em; height: 1.5rem; min-width: 10vw;"
                              " min-height: 10vh; max-width: 10vmin; max-height: 10vmax;"
                              " margin-top: 1em; padding-top: 0.5rem }",
                          },
                          std::nullopt,
                          Viewport{.width = 1000.0F, .height = 500.0F, .pixel_ratio = 1.0F});

    CHECK(cascade.value("a", "width") == "20px");
    CHECK(cascade.value("a", "height") == "30px");
    CHECK(cascade.value("a", "min-width") == "100px");
    CHECK(cascade.value("a", "min-height") == "50px");
    CHECK(cascade.value("a", "max-width") == "50px");
    CHECK(cascade.value("a", "max-height") == "100px");
    CHECK(cascade.value("a", "margin-top") == "10px");
    CHECK(cascade.value("a", "padding-top") == "10px");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade inherits font-size and resolves its em, percentages and keywords") {
    const Cascade cascade(
        "<div style=\"font-size: 20px\"><p id=\"a\"><span id=\"b\"></span></p>"
        "<p id=\"c\"></p><p id=\"d\"></p><p id=\"e\"></p><p id=\"f\"></p></div>",
        {
            "#a { font-size: 1.5em } #c { font-size: 50% } #d { font-size: small }"
            " #e { font-size: smaller } #f { font-size: 2rem }",
        });

    CHECK(cascade.value("a", "font-size") == "30px");
    CHECK(cascade.value("b", "font-size") == "30px");
    CHECK(cascade.value("c", "font-size") == "10px");
    CHECK(cascade.value("d", "font-size") == "13px");
    CHECK(cascade.value("e", "font-size") == "16.6667px");
    // The div is the root element here.
    CHECK(cascade.value("f", "font-size") == "40px");
}

TEST_CASE("cascade expands the margin and padding shorthands to their sides") {
    const Cascade cascade(R"(<div id="a"></div><div id="b"></div><div id="d"></div>)",
                          {
                              "#a { margin: 1px; padding: 1px 2px }"
                              "#b { margin: 1px 2px 3px; padding: 1px 2px 3px 4px }"
                              "#d { margin: 5px; margin-left: auto }",
                          });

    CHECK(cascade.value("a", "margin-top") == "1px");
    CHECK(cascade.value("a", "margin-left") == "1px");
    CHECK(cascade.value("a", "padding-top") == "1px");
    CHECK(cascade.value("a", "padding-right") == "2px");
    CHECK(cascade.value("a", "padding-bottom") == "1px");
    CHECK(cascade.value("a", "padding-left") == "2px");
    CHECK(cascade.value("b", "margin-right") == "2px");
    CHECK(cascade.value("b", "margin-bottom") == "3px");
    CHECK(cascade.value("b", "margin-left") == "2px");
    CHECK(cascade.value("b", "padding-left") == "4px");
    CHECK(cascade.value("d", "margin-top") == "5px");
    CHECK(cascade.value("d", "margin-left") == "auto");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade expands the border shorthands to the width, style and color of each side") {
    const Cascade cascade(
        R"(<div id="a"></div><div id="b"></div><div id="c"></div><div id="d"></div>)",
        {
            "#a { border: 2px solid red }"
            "#b { border-width: 1px 2px; border-style: solid dotted;"
            " border-color: #00f transparent currentcolor }"
            "#c { border: dashed; border-top: 4px double; border-left-color: rebeccapurple }"
            "#d { border: solid; border-width: 0 }",
        });

    CHECK(cascade.value("a", "border-bottom-width") == "2px");
    CHECK(cascade.value("a", "border-bottom-style") == "solid");
    CHECK(cascade.value("a", "border-bottom-color") == "rgb(255, 0, 0)");
    CHECK(cascade.value("b", "border-top-width") == "1px");
    CHECK(cascade.value("b", "border-left-width") == "2px");
    CHECK(cascade.value("b", "border-bottom-style") == "solid");
    CHECK(cascade.value("b", "border-left-style") == "dotted");
    CHECK(cascade.value("b", "border-top-color") == "rgb(0, 0, 255)");
    CHECK(cascade.value("b", "border-left-color") == "rgba(0, 0, 0, 0)");
    CHECK(cascade.value("b", "border-bottom-color") == "rgb(0, 0, 0)");
    CHECK(cascade.value("c", "border-top-width") == "4px");
    CHECK(cascade.value("c", "border-top-style") == "double");
    CHECK(cascade.value("c", "border-right-width") == "3px");
    CHECK(cascade.value("c", "border-right-style") == "dashed");
    CHECK(cascade.value("c", "border-left-color") == "rgb(102, 51, 153)");
    CHECK(cascade.value("d", "border-top-width") == "0px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:71 the border style 'dotted' is not supported yet: the border is solid\n"
          "warning a.css 1:143 the border style 'dashed' is not supported yet: the border is "
          "solid\n"
          "warning a.css 1:163 the border style 'double' is not supported yet: the border is "
          "solid\n");
}

TEST_CASE("cascade computes the display and flex longhands") {
    const Cascade cascade(
        R"(<div id="a"></div><div id="d"></div>)",
        {
            "#a { display: flex; flex-direction: column-reverse; flex-wrap: wrap;"
            " flex-grow: 0.5; flex-shrink: 2; flex-basis: 10%; row-gap: 4px; column-gap: 5%;"
            " justify-content: space-between; align-items: center; align-self: last baseline;"
            " align-content: flex-end }",
        });

    CHECK(cascade.value("a", "display") == "flex");
    CHECK(cascade.value("a", "flex-direction") == "column-reverse");
    CHECK(cascade.value("a", "flex-wrap") == "wrap");
    CHECK(cascade.value("a", "flex-grow") == "0.5");
    CHECK(cascade.value("a", "flex-shrink") == "2");
    CHECK(cascade.value("a", "flex-basis") == "10%");
    CHECK(cascade.value("a", "row-gap") == "4px");
    CHECK(cascade.value("a", "column-gap") == "5%");
    CHECK(cascade.value("a", "justify-content") == "space-between");
    CHECK(cascade.value("a", "align-items") == "center");
    CHECK(cascade.value("a", "align-self") == "last baseline");
    CHECK(cascade.value("a", "align-content") == "flex-end");
    CHECK(cascade.value("d", "justify-content") == "normal");
    CHECK(cascade.value("d", "align-self") == "auto");
    CHECK(cascade.value("d", "row-gap") == "normal");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade expands the flex, flex-flow and gap shorthands") {
    const Cascade cascade(R"(<div id="b"></div><div id="c"></div><div id="d"></div>)",
                          {
                              "#b { display: none; flex: 1; flex-flow: wrap-reverse row; gap: 3px;"
                              " align-items: first baseline }"
                              "#c { flex: none; gap: 1px 2px } #d { flex: 2 3 4px }",
                          });

    CHECK(cascade.value("b", "display") == "none");
    CHECK(cascade.value("b", "flex-grow") == "1");
    CHECK(cascade.value("b", "flex-shrink") == "1");
    CHECK(cascade.value("b", "flex-basis") == "0%");
    CHECK(cascade.value("b", "flex-direction") == "row");
    CHECK(cascade.value("b", "flex-wrap") == "wrap-reverse");
    CHECK(cascade.value("b", "row-gap") == "3px");
    CHECK(cascade.value("b", "column-gap") == "3px");
    CHECK(cascade.value("b", "align-items") == "baseline");
    CHECK(cascade.value("c", "flex-grow") == "0");
    CHECK(cascade.value("c", "flex-shrink") == "0");
    CHECK(cascade.value("c", "flex-basis") == "auto");
    CHECK(cascade.value("c", "row-gap") == "1px");
    CHECK(cascade.value("c", "column-gap") == "2px");
    CHECK(cascade.value("d", "flex-grow") == "2");
    CHECK(cascade.value("d", "flex-shrink") == "3");
    CHECK(cascade.value("d", "flex-basis") == "4px");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade gives a warning for a display value that it does not support, and uses "
          "block") {
    const Cascade cascade(R"(<div id="a"></div><div id="b"></div>)",
                          {"#a { display: list-item } #b { display: table; display: flex }"});

    CHECK(cascade.value("a", "display") == "block");
    CHECK(cascade.value("b", "display") == "flex");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:15 the display value 'list-item' is not supported yet: the "
          "element is a block\n"
          "warning a.css 1:41 the display value 'table' is not supported yet: the element is a "
          "block\n");
}

TEST_CASE("cascade reads inline-flex, and makes it flex for a flex item or an absolute box") {
    const Cascade cascade(
        R"(<body><i id="a"></i><i id="b"><b id="c"></b></i><i id="d"></i></body>)",
        {"#a, #b, #c, #d { display: inline-flex } #d { position: absolute }"});

    CHECK(cascade.value("a", "display") == "inline-flex");
    CHECK(cascade.value("b", "display") == "inline-flex");
    CHECK(cascade.value("c", "display") == "flex");
    CHECK(cascade.value("d", "display") == "flex");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade reads the sizes of the content for widths, heights and their limits") {
    const Cascade cascade(R"(<div id="a"></div><div id="b"></div>)",
                          {
                              "#a { width: fit-content; min-width: MIN-CONTENT; max-width: "
                              "max-content; height: -webkit-fit-content; min-height: "
                              "-webkit-max-content; max-height: -webkit-min-content }"
                              "#b { inline-size: min-content; max-block-size: fit-content }",
                          });

    CHECK(cascade.value("a", "width") == "fit-content");
    CHECK(cascade.value("a", "min-width") == "min-content");
    CHECK(cascade.value("a", "max-width") == "max-content");
    CHECK(cascade.value("a", "height") == "fit-content");
    CHECK(cascade.value("a", "min-height") == "max-content");
    CHECK(cascade.value("a", "max-height") == "min-content");
    CHECK(cascade.value("b", "width") == "min-content");
    CHECK(cascade.value("b", "max-height") == "fit-content");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade rejects a size of the content where a property has none, with a warning") {
    const Cascade cascade(R"(<div id="a"></div>)",
                          {"#a { margin-left: fit-content; max-width: fit-content(10px) }"});

    CHECK(cascade.value("a", "margin-left") == "0px");
    CHECK(cascade.value("a", "max-width") == "none");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:19 the value 'fit-content' of 'margin-left' is not supported: use "
          "a length, a percentage or auto\n"
          "warning a.css 1:43 the value 'fit-content(10px)' of 'max-width' is not supported: "
          "use none, min-content, max-content, fit-content, or a length or percentage of 0 or "
          "more\n");
}

TEST_CASE("cascade reads aspect-ratio and writes it as Chrome does") {
    struct Case {
        const char* text;
        const char* computed;
    };
    constexpr std::array cases = {
        Case{.text = "auto", .computed = "auto"},
        Case{.text = "1", .computed = "1 / 1"},
        Case{.text = "16/9", .computed = "16 / 9"},
        Case{.text = "1.5", .computed = "1.5 / 1"},
        Case{.text = "auto 16 / 9", .computed = "auto 16 / 9"},
        Case{.text = "16 / 9 AUTO", .computed = "auto 16 / 9"},
        Case{.text = "0", .computed = "0 / 1"},
        Case{.text = "1 / 0", .computed = "1 / 0"},
        Case{.text = "calc(-3)", .computed = "0 / 1"},
        Case{.text = "calc(8 * 2) / 9", .computed = "16 / 9"},
        // A value that is not valid keeps the earlier one.
        Case{.text = "-1", .computed = "3 / 1"},
        Case{.text = "1 1", .computed = "3 / 1"},
        Case{.text = "1 / 2 / 3", .computed = "3 / 1"},
        Case{.text = "1 /", .computed = "3 / 1"},
        Case{.text = "auto auto", .computed = "3 / 1"},
        Case{.text = "auto 1 auto", .computed = "3 / 1"},
        Case{.text = "auto / 2", .computed = "3 / 1"},
        Case{.text = "1px", .computed = "3 / 1"},
        Case{.text = "none", .computed = "3 / 1"},
    };
    for (const Case& test : cases) {
        const Cascade cascade(
            R"(<div id="a"></div>)",
            {std::string("#a { aspect-ratio: 3; aspect-ratio: ") + test.text + " }"});

        CHECK(cascade.value("a", "aspect-ratio") == test.computed);
        CHECK(cascade.diagnostics().empty() == (std::string_view(test.computed) != "3 / 1"));
    }
}

TEST_CASE("cascade gives a warning for an aspect-ratio that is not valid") {
    const Cascade cascade(R"(<div id="a"></div>)", {"#a { aspect-ratio: 16px }"});

    CHECK(cascade.diagnostics() ==
          "warning a.css 1:20 the value '16px' of 'aspect-ratio' is not supported: use auto, a "
          "ratio such as 16 / 9, or both\n");
}

TEST_CASE("cascade rejects shorthand and box model values that are not valid, with a warning") {
    const Cascade cascade(R"(<div id="a"></div>)",
                          {
                              "#a { margin: 1px 2px 3px 4px 5px; padding: -1px; border: 1px 2px;"
                              " flex: 1 2 3 4; flex-grow: -1; gap: auto; width: 10% 10% }",
                          });

    CHECK(cascade.value("a", "margin-top") == "0px");
    CHECK(cascade.value("a", "padding-top") == "0px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:14 the value '1px 2px 3px 4px 5px' of 'margin' is not supported: use "
          "1 to 4 lengths, percentages or auto\n"
          "warning a.css 1:44 the value '-1px' of 'padding' is not supported: use 1 to 4 lengths "
          "or percentages of 0 or more\n"
          "warning a.css 1:58 the value '1px 2px' of 'border' is not supported: use a width, a "
          "style and a color, each one at most once\n"
          "warning a.css 1:73 the value '1 2 3 4' of 'flex' is not supported: use none, auto, or "
          "a grow factor, a shrink factor and a basis\n"
          "warning a.css 1:93 the value '-1' of 'flex-grow' is not supported: use a number of 0 "
          "or more\n"
          "warning a.css 1:102 the value 'auto' of 'gap' is not supported: use normal, or 1 or 2 "
          "lengths or percentages of 0 or more\n"
          "warning a.css 1:115 the value '10% 10%' of 'width' is not supported: use auto, "
          "min-content, "
          "max-content, fit-content, or a length or percentage of 0 or more\n");
}

TEST_CASE("cascade uses a shorthand and a longhand in the order of the cascade") {
    const Cascade cascade(R"(<div id="a" class="c"></div>)",
                          {
                              "#a { margin-left: 3px } .c { margin: 1px } div { padding: 1px }"
                              " div { padding-top: 2px }",
                          });

    CHECK(cascade.value("a", "margin-left") == "3px");
    CHECK(cascade.value("a", "margin-top") == "1px");
    CHECK(cascade.value("a", "padding-top") == "2px");
    CHECK(cascade.value("a", "padding-left") == "1px");
}

TEST_CASE("cascade gives each logical side of margin, padding and inset to its physical side") {
    const Cascade cascade(
        R"(<div id="a"></div><div id="b"></div>)",
        {
            "#a { margin-inline-start: 1px; margin-inline-end: auto; margin-block-start: -3px;"
            " margin-block-end: 4%; padding-inline-start: 5px; padding-inline-end: 6px;"
            " padding-block-start: 7px; padding-block-end: 8px; inset-inline-start: 9px;"
            " inset-inline-end: 10px; inset-block-start: 11px; inset-block-end: 12px }"
            "#b { margin-inline: 1px 2px; margin-block: 3px; padding-inline: 5px;"
            " padding-block: 7px 8px; inset-inline: auto 10px; inset-block: 5% 6px }",
        });

    CHECK(cascade.value("a", "margin-left") == "1px");
    CHECK(cascade.value("a", "margin-right") == "auto");
    CHECK(cascade.value("a", "margin-top") == "-3px");
    CHECK(cascade.value("a", "margin-bottom") == "4%");
    CHECK(cascade.value("a", "padding-left") == "5px");
    CHECK(cascade.value("a", "padding-right") == "6px");
    CHECK(cascade.value("a", "padding-top") == "7px");
    CHECK(cascade.value("a", "padding-bottom") == "8px");
    CHECK(cascade.value("a", "left") == "9px");
    CHECK(cascade.value("a", "right") == "10px");
    CHECK(cascade.value("a", "top") == "11px");
    CHECK(cascade.value("a", "bottom") == "12px");
    CHECK(cascade.value("b", "margin-left") == "1px");
    CHECK(cascade.value("b", "margin-right") == "2px");
    CHECK(cascade.value("b", "margin-top") == "3px");
    CHECK(cascade.value("b", "margin-bottom") == "3px");
    CHECK(cascade.value("b", "padding-left") == "5px");
    CHECK(cascade.value("b", "padding-right") == "5px");
    CHECK(cascade.value("b", "padding-top") == "7px");
    CHECK(cascade.value("b", "padding-bottom") == "8px");
    CHECK(cascade.value("b", "left") == "auto");
    CHECK(cascade.value("b", "right") == "10px");
    CHECK(cascade.value("b", "top") == "5%");
    CHECK(cascade.value("b", "bottom") == "6px");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade gives the borders of the logical sides to the physical sides") {
    const Cascade cascade(
        R"(<div id="a"></div><div id="b"></div>)",
        {
            "#a { border-inline-start: 1px solid red; border-inline-end: 2px solid lime;"
            " border-block-start: 3px solid blue; border-block-end: solid }"
            "#b { border-inline: 1px solid red; border-block: 2px solid blue }",
        });

    CHECK(cascade.value("a", "border-left-width") == "1px");
    CHECK(cascade.value("a", "border-left-style") == "solid");
    CHECK(cascade.value("a", "border-left-color") == "rgb(255, 0, 0)");
    CHECK(cascade.value("a", "border-right-width") == "2px");
    CHECK(cascade.value("a", "border-right-color") == "rgb(0, 255, 0)");
    CHECK(cascade.value("a", "border-top-width") == "3px");
    CHECK(cascade.value("a", "border-top-color") == "rgb(0, 0, 255)");
    CHECK(cascade.value("a", "border-bottom-width") == "3px");
    CHECK(cascade.value("a", "border-bottom-style") == "solid");
    CHECK(cascade.value("a", "border-bottom-color") == "rgb(0, 0, 0)");
    CHECK(cascade.value("b", "border-left-width") == "1px");
    CHECK(cascade.value("b", "border-right-width") == "1px");
    CHECK(cascade.value("b", "border-right-style") == "solid");
    CHECK(cascade.value("b", "border-right-color") == "rgb(255, 0, 0)");
    CHECK(cascade.value("b", "border-top-width") == "2px");
    CHECK(cascade.value("b", "border-bottom-width") == "2px");
    CHECK(cascade.value("b", "border-bottom-color") == "rgb(0, 0, 255)");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade expands the width, style and color of two logical borders") {
    const Cascade cascade(
        R"(<div id="c"></div>)",
        {
            "#c { border-inline-width: 1px thick; border-inline-style: solid;"
            " border-inline-color: red rgb(0 0 255 / 50%); border-block-width: 2px;"
            " border-block-style: none solid; border-block-color: lime blue }",
        });

    CHECK(cascade.value("c", "border-left-width") == "1px");
    CHECK(cascade.value("c", "border-right-width") == "5px");
    CHECK(cascade.value("c", "border-left-style") == "solid");
    CHECK(cascade.value("c", "border-right-style") == "solid");
    CHECK(cascade.value("c", "border-left-color") == "rgb(255, 0, 0)");
    CHECK(cascade.value("c", "border-right-color") == "rgba(0, 0, 255, 0.5)");
    // A border with no line has no width.
    CHECK(cascade.value("c", "border-top-width") == "0px");
    CHECK(cascade.value("c", "border-bottom-width") == "2px");
    CHECK(cascade.value("c", "border-top-style") == "none");
    CHECK(cascade.value("c", "border-bottom-style") == "solid");
    CHECK(cascade.value("c", "border-top-color") == "rgb(0, 255, 0)");
    CHECK(cascade.value("c", "border-bottom-color") == "rgb(0, 0, 255)");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade gives each logical border width, style and color to its physical side") {
    const Cascade cascade(R"(<div id="d"></div><div id="e"></div><div id="f"></div>)",
                          {
                              "#d { border: 9px solid black; border-inline-start-width: 1px;"
                              " border-inline-end-width: 2px; border-block-start-width: 3px;"
                              " border-block-end-width: 4px; border-inline-start-color: red;"
                              " border-inline-end-color: lime; border-block-start-color: blue;"
                              " border-block-end-color: white }"
                              "#e { border-style: solid; border-inline-start-style: none;"
                              " border-block-start-style: hidden }"
                              "#f { border-style: solid; border-inline-end-style: none;"
                              " border-block-end-style: hidden }",
                          });

    CHECK(cascade.value("d", "border-left-width") == "1px");
    CHECK(cascade.value("d", "border-right-width") == "2px");
    CHECK(cascade.value("d", "border-top-width") == "3px");
    CHECK(cascade.value("d", "border-bottom-width") == "4px");
    CHECK(cascade.value("d", "border-left-color") == "rgb(255, 0, 0)");
    CHECK(cascade.value("d", "border-right-color") == "rgb(0, 255, 0)");
    CHECK(cascade.value("d", "border-top-color") == "rgb(0, 0, 255)");
    CHECK(cascade.value("d", "border-bottom-color") == "rgb(255, 255, 255)");
    CHECK(cascade.value("e", "border-left-style") == "none");
    CHECK(cascade.value("e", "border-right-style") == "solid");
    CHECK(cascade.value("e", "border-top-style") == "hidden");
    CHECK(cascade.value("e", "border-bottom-style") == "solid");
    CHECK(cascade.value("f", "border-left-style") == "solid");
    CHECK(cascade.value("f", "border-right-style") == "none");
    CHECK(cascade.value("f", "border-top-style") == "solid");
    CHECK(cascade.value("f", "border-bottom-style") == "hidden");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade gives the logical corners and sizes to the physical ones") {
    const Cascade cascade(
        R"(<div id="a"></div>)",
        {
            "#a { border-start-start-radius: 1px 5px; border-start-end-radius: 2px;"
            " border-end-start-radius: 3px; border-end-end-radius: 4px; inline-size: 50%;"
            " block-size: 20px; min-inline-size: 1px; min-block-size: 2px;"
            " max-inline-size: 300px; max-block-size: 4em }",
        });

    CHECK(cascade.value("a", "border-top-left-radius") == "1px 5px");
    CHECK(cascade.value("a", "border-top-right-radius") == "2px");
    CHECK(cascade.value("a", "border-bottom-left-radius") == "3px");
    CHECK(cascade.value("a", "border-bottom-right-radius") == "4px");
    CHECK(cascade.value("a", "width") == "50%");
    CHECK(cascade.value("a", "height") == "20px");
    CHECK(cascade.value("a", "min-width") == "1px");
    CHECK(cascade.value("a", "min-height") == "2px");
    CHECK(cascade.value("a", "max-width") == "300px");
    CHECK(cascade.value("a", "max-height") == "64px");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade uses logical and physical sides in the order of the cascade") {
    const Cascade cascade(
        R"(<div id="a" class="c"></div><div id="b" style="margin-inline-end: 8px"></div>)",
        {
            "#a { margin-left: 1px; margin-inline-start: 2px; margin-inline-end: 3px;"
            " margin-right: 4px; margin: 5px 6px; margin-inline-start: 7px;"
            " padding-inline: 1px; padding-left: 2px; width: 10px; inline-size: 20px;"
            " height: 30px !important; block-size: 40px; border: 1px solid red;"
            " border-inline-start: 0 }"
            " .c { padding-inline: 9px; top: 1px } div { inset-block-start: 2px }"
            "#b { margin-right: 6px; margin-inline-start: 5px !important; margin-left: 9px }",
        });

    CHECK(cascade.value("a", "margin-left") == "7px");
    CHECK(cascade.value("a", "margin-right") == "6px");
    CHECK(cascade.value("a", "margin-top") == "5px");
    CHECK(cascade.value("a", "padding-left") == "2px");
    CHECK(cascade.value("a", "padding-right") == "1px");
    CHECK(cascade.value("a", "width") == "20px");
    CHECK(cascade.value("a", "height") == "30px");
    CHECK(cascade.value("a", "top") == "1px");
    CHECK(cascade.value("a", "border-left-style") == "none");
    CHECK(cascade.value("a", "border-right-style") == "solid");
    CHECK(cascade.value("b", "margin-left") == "5px");
    CHECK(cascade.value("b", "margin-right") == "8px");
}

TEST_CASE("cascade reads var(), math functions and CSS-wide keywords in logical sides") {
    const Cascade cascade(
        R"(<div id="p"><div id="a"></div></div>)",
        {
            "#p { --gap: 2px 4px; --one: 3px; margin-left: 11px; padding: 12px }"
            "#a { margin-inline: inherit; margin-block: calc(1px + 2px) max(4px, 5px);"
            " padding: 1px; padding-block: inherit; padding-inline: var(--gap);"
            " padding-inline-end: var(--one); inset-inline: 1px; inset-inline-start: initial;"
            " border-inline: 1px solid; border-inline-width: var(--missing) }",
        });

    CHECK(cascade.value("a", "margin-left") == "11px");
    CHECK(cascade.value("a", "margin-right") == "0px");
    CHECK(cascade.value("a", "margin-top") == "3px");
    CHECK(cascade.value("a", "margin-bottom") == "5px");
    CHECK(cascade.value("a", "padding-top") == "12px");
    CHECK(cascade.value("a", "padding-bottom") == "12px");
    CHECK(cascade.value("a", "padding-left") == "2px");
    CHECK(cascade.value("a", "padding-right") == "3px");
    CHECK(cascade.value("a", "left") == "auto");
    CHECK(cascade.value("a", "right") == "1px");
    // A variable with no value unsets the property.
    CHECK(cascade.value("a", "border-left-width") == "3px");
    CHECK(cascade.diagnostics() == "warning a.css 1:335 the variable '--missing' in the value of "
                                   "'border-inline-width' has no value\n");
}

TEST_CASE("cascade gives the computed value of a logical longhand by its name") {
    const Cascade cascade(
        R"(<div id="a"></div>)",
        {
            "#a { margin-left: 1px; padding-bottom: 2px; right: 3px; border-top: 4px solid red;"
            " border-bottom-left-radius: 5px; width: 6px; max-height: 7px }",
        });

    CHECK(cascade.value("a", "margin-inline-start") == "1px");
    CHECK(cascade.value("a", "padding-block-end") == "2px");
    CHECK(cascade.value("a", "inset-inline-end") == "3px");
    CHECK(cascade.value("a", "border-block-start-width") == "4px");
    CHECK(cascade.value("a", "border-block-start-style") == "solid");
    CHECK(cascade.value("a", "border-block-start-color") == "rgb(255, 0, 0)");
    CHECK(cascade.value("a", "border-end-start-radius") == "5px");
    CHECK(cascade.value("a", "inline-size") == "6px");
    CHECK(cascade.value("a", "max-block-size") == "7px");
    // A browser gives a min size of auto as 0px.
    CHECK(cascade.value("a", "min-inline-size") == "0px");
}

TEST_CASE("cascade rejects logical values that are not valid, with a warning") {
    const Cascade cascade(
        R"(<div id="a"></div>)",
        {
            "#a { margin-inline: 1px 2px 3px; padding-inline: -1px;"
            " padding-inline-start: auto; inset-block: 1px / 2px;"
            " border: 7px solid black; border-inline: 1px 2px; border-block-color: red 1px;"
            " border-inline-style: 1px; border-block-width: 1px solid;"
            " border-start-start-radius: 1px / 2px; inline-size: none }",
        });

    CHECK(cascade.value("a", "margin-left") == "0px");
    CHECK(cascade.value("a", "padding-left") == "0px");
    CHECK(cascade.value("a", "top") == "auto");
    CHECK(cascade.value("a", "border-left-width") == "7px");
    CHECK(cascade.value("a", "border-top-color") == "rgb(0, 0, 0)");
    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:21 the value '1px 2px 3px' of 'margin-inline' is not supported: use 1 "
          "or 2 lengths, percentages or auto\n"
          "warning a.css 1:50 the value '-1px' of 'padding-inline' is not supported: use 1 or 2 "
          "lengths or percentages of 0 or more\n"
          "warning a.css 1:78 the value 'auto' of 'padding-inline-start' is not supported: use a "
          "length or percentage of 0 or more\n"
          "warning a.css 1:97 the value '1px / 2px' of 'inset-block' is not supported: use 1 or 2 "
          "lengths, percentages or auto\n"
          "warning a.css 1:148 the value '1px 2px' of 'border-inline' is not supported: use a "
          "width, a style and a color, each one at most once\n"
          "warning a.css 1:177 the value 'red 1px' of 'border-block-color' is not supported: use 1 "
          "or 2 colors\n"
          "warning a.css 1:207 the value '1px' of 'border-inline-style' is not supported: use 1 or "
          "2 border styles\n"
          "warning a.css 1:232 the value '1px solid' of 'border-block-width' is not supported: use "
          "1 or 2 border widths\n"
          "warning a.css 1:270 the value '1px / 2px' of 'border-start-start-radius' is not "
          "supported: use 1 or 2 lengths or percentages of 0 or more\n"
          "warning a.css 1:294 the value 'none' of 'inline-size' is not supported: use auto, "
          "min-content, "
          "max-content, fit-content, or a length or percentage of 0 or more\n");
}

TEST_CASE("cascade puts var() values into a shorthand before it reads the parts") {
    const Cascade cascade(
        R"(<div id="a"></div><div id="b"></div>)",
        {
            "div { --space: 2px 4px }"
            " #a { padding: var(--space) } #b { margin: var(--space) 1px 1px 1px }",
        });

    CHECK(cascade.value("a", "padding-top") == "2px");
    CHECK(cascade.value("a", "padding-right") == "4px");
    CHECK(cascade.value("b", "margin-top") == "0px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:68 the value '2px 4px 1px 1px 1px' of 'margin' is not supported: use "
          "1 to 4 lengths, percentages or auto\n");
}

TEST_CASE("cascade puts user agent declarations below all author declarations") {
    rakit::test::CountingAllocator counting;
    const HostAllocator allocator(counting.interface());
    std::string diagnostics;
    FileRecorder recorder{.file = "screen.html", .out = &diagnostics};
    const DiagnosticSink sink(&FileRecorder::report, &recorder);
    {
        std::expected<Dom, Error> dom =
            rakit::ui::parse_html(R"(<p id="a" class="c"></p>)", allocator, sink);
        REQUIRE(dom.has_value());
        const std::expected<StyleSheet*, Error> user_agent = StyleSheet::create(
            "#a { margin-top: 1px; padding-top: 1px !important }", allocator, sink);
        const std::expected<StyleSheet*, Error> author = StyleSheet::create(
            "p { margin-top: 2px; padding-top: 2px !important }", allocator, sink);
        REQUIRE(user_agent.has_value());
        REQUIRE(author.has_value());
        const std::array<StyleSheetInput, 2> inputs = {
            StyleSheetInput{.sheet = *author, .diagnostics = sink, .user_agent = false},
            StyleSheetInput{.sheet = *user_agent, .diagnostics = sink, .user_agent = true},
        };
        std::expected<InlineStyles, Error> inline_styles =
            InlineStyles::create(*dom, allocator, sink);
        REQUIRE(inline_styles.has_value());
        const std::expected<ComputedStyles, Error> computed = rakit::ui::compute_styles(
            *dom, *inline_styles, inputs, sink,
            Viewport{.width = 800.0F, .height = 600.0F, .pixel_ratio = 1.0F}, allocator);
        REQUIRE(computed.has_value());
        struct Writer {
            std::string text;
            void append(std::string_view part) { text += part; }
        };
        Writer margin;
        Writer padding;
        CHECK(computed->write_property(0, "margin-top", margin).has_value());
        CHECK(computed->write_property(0, "padding-top", padding).has_value());
        // A user agent declaration wins over an author one only when both are
        // important.
        CHECK(margin.text == "2px");
        CHECK(padding.text == "1px");
        allocator.destroy(*user_agent, RKUI_MEMORY_TAG_DOCUMENT);
        allocator.destroy(*author, RKUI_MEMORY_TAG_DOCUMENT);
    }
    CHECK(counting.live_allocations() == 0);
    CHECK(diagnostics.empty());
}

namespace {

// The value of `property` of the element "a" in a viewport of `width` x
// `height` px, for one style sheet.
std::string value_at(std::string_view sheet, float width, float height,
                     std::string_view property = "width", float pixel_ratio = 1.0F) {
    const Cascade cascade(R"(<div id="a"></div>)", {sheet}, std::nullopt,
                          Viewport{.width = width, .height = height, .pixel_ratio = pixel_ratio});
    return cascade.value("a", property);
}

} // namespace

TEST_CASE("cascade applies the rules of @media when the viewport matches the query") {
    constexpr std::string_view sheet = "div { width: 1px }"
                                       "@media (min-width: 600px) { div { width: 2px } }"
                                       "@media screen and (max-width: 300px) { div { width: 3px } }"
                                       "@media print { div { width: 4px } }";

    CHECK(value_at(sheet, 800.0F, 600.0F) == "2px");
    CHECK(value_at(sheet, 600.0F, 600.0F) == "2px");
    CHECK(value_at(sheet, 599.0F, 600.0F) == "1px");
    CHECK(value_at(sheet, 300.0F, 600.0F) == "3px");
}

TEST_CASE("cascade reads the range form, and, or, not, only and comma lists in @media") {
    CHECK(value_at("@media (width >= 500px) { div { width: 1px } }", 500.0F, 10.0F) == "1px");
    CHECK(value_at("@media (width > 500px) { div { width: 1px } }", 500.0F, 10.0F) == "auto");
    CHECK(value_at("@media (400px < width <= 500px) { div { width: 1px } }", 500.0F, 10.0F) ==
          "1px");
    CHECK(value_at("@media (400px < width <= 500px) { div { width: 1px } }", 400.0F, 10.0F) ==
          "auto");
    CHECK(value_at("@media (500px = width) { div { width: 1px } }", 500.0F, 10.0F) == "1px");
    CHECK(value_at("@media (height < 50px) or (width < 50px) { div { width: 1px } }", 10.0F,
                   100.0F) == "1px");
    CHECK(value_at("@media not (width < 50px) { div { width: 1px } }", 10.0F, 10.0F) == "auto");
    CHECK(value_at("@media not print { div { width: 1px } }", 10.0F, 10.0F) == "1px");
    CHECK(value_at("@media not screen and (width < 50px) { div { width: 1px } }", 10.0F, 10.0F) ==
          "auto");
    CHECK(value_at("@media only screen and (width: 10px) { div { width: 1px } }", 10.0F, 10.0F) ==
          "1px");
    CHECK(value_at("@media print, (max-height: 20px) { div { width: 1px } }", 10.0F, 10.0F) ==
          "1px");
    CHECK(value_at("@media ((width) and (not (height > 5em))) { div { width: 1px } }", 10.0F,
                   80.0F) == "1px");
    CHECK(value_at("@media (min-width: 50vh) { div { width: 1px } }", 50.0F, 100.0F) == "1px");
}

TEST_CASE("cascade compares the aspect ratio and the resolution in @media") {
    constexpr std::string_view sheet = "@media (min-aspect-ratio: 16/9) { div { width: 1px } }"
                                       "@media (resolution >= 2dppx) { div { height: 2px } }"
                                       "@media (max-resolution: 96dpi) { div { height: 3px } }";

    CHECK(value_at(sheet, 1920.0F, 1080.0F) == "1px");
    CHECK(value_at(sheet, 1919.0F, 1080.0F) == "auto");
    CHECK(value_at(sheet, 10.0F, 10.0F, "height", 2.0F) == "2px");
    CHECK(value_at(sheet, 10.0F, 10.0F, "height", 1.0F) == "3px");
    CHECK(value_at("@media (aspect-ratio: 2) { div { width: 1px } }", 20.0F, 10.0F) == "1px");
}

TEST_CASE("cascade applies @media inside @media only when both queries match") {
    constexpr std::string_view sheet = "@media (min-width: 100px) { div { width: 1px }"
                                       " @media (min-height: 100px) { div { width: 2px } } }";

    CHECK(value_at(sheet, 200.0F, 200.0F) == "2px");
    CHECK(value_at(sheet, 200.0F, 50.0F) == "1px");
    CHECK(value_at(sheet, 50.0F, 200.0F) == "auto");
}

TEST_CASE("cascade makes a media query with an unknown feature or a bad syntax false, with a "
          "warning") {
    const Cascade cascade(R"(<div id="a"></div>)",
                          {
                              "@media (orientation: landscape) { div { width: 1px } }\n"
                              "@media screen and and (width) { div { width: 2px } }\n"
                              "@media (width: red), (width > 1px) { div { height: 3px } }\n"
                              "@media (width) { @page { margin: 0 } div { min-width: 4px } }",
                          });

    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.value("a", "height") == "3px");
    CHECK(cascade.value("a", "min-width") == "4px");
    CHECK(
        cascade.diagnostics() ==
        "warning a.css 1:8 the media feature 'orientation' is not supported: it never matches\n"
        "warning a.css 2:8 the media query 'screen and and (width)' is not valid: it never "
        "matches\n"
        "warning a.css 3:8 the value of the media feature 'width' is not valid: it never matches\n"
        "warning a.css 4:18 the at-rule '@page' is not supported\n");
}

TEST_CASE("cascade gives a warning for an empty query in a media query list") {
    const Cascade cascade(R"(<div id="a"></div>)",
                          {
                              "@media screen, { div { width: 1px } }\n"
                              "@media , print { div { height: 2px } }\n"
                              "@media print , , { div { min-width: 3px } }",
                          });

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "auto");
    CHECK(cascade.value("a", "min-width") == "0px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:14 the media query list has an empty query: it never matches\n"
          "warning a.css 2:8 the media query list has an empty query: it never matches\n"
          "warning a.css 3:14 the media query list has an empty query: it never matches\n"
          "warning a.css 3:16 the media query list has an empty query: it never matches\n");
}

TEST_CASE("cascade makes a boolean media feature false when its value is zero") {
    constexpr std::string_view sheet = "@media (width) { div { width: 1px } }";

    CHECK(value_at(sheet, 0.0F, 10.0F) == "auto");
    CHECK(value_at(sheet, 1.0F, 10.0F) == "1px");
}

TEST_CASE("cascade gives flex with only a basis a grow factor of 1") {
    const Cascade cascade(R"(<div id="a"></div>)", {"#a { flex: 10px }"});

    CHECK(cascade.value("a", "flex-grow") == "1");
    CHECK(cascade.value("a", "flex-shrink") == "1");
    CHECK(cascade.value("a", "flex-basis") == "10px");
}

TEST_CASE("cascade gives font-size the value of the parent for inherit, unset and a var() with "
          "no value") {
    const Cascade cascade(
        "<div style=\"font-size: 20px\"><p id=\"a\"></p><p id=\"b\"></p><p id=\"c\"></p>"
        "<p id=\"d\"></p></div>",
        {
            "p { font-size: 30px } #a { font-size: inherit } #b { font-size: unset }"
            " #c { font-size: var(--missing) } #d { font-size: initial }",
        });

    CHECK(cascade.value("a", "font-size") == "20px");
    CHECK(cascade.value("b", "font-size") == "20px");
    CHECK(cascade.value("c", "font-size") == "20px");
    CHECK(cascade.value("d", "font-size") == "16px");
}

TEST_CASE("cascade skips an @media rule with no block and one that is nested too deep, with a "
          "warning") {
    std::string deep;
    for (int level = 0; level < 17; ++level) {
        deep += "@media all { ";
    }
    deep += "div { height: 1px }";
    for (int level = 0; level < 17; ++level) {
        deep += " }";
    }
    const Cascade cascade(R"(<div id="a"></div>)", {"@media screen;\ndiv { width: 1px }\n", deep});

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "auto");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:1 the @media rule has no block: it has no effect\n"
          "warning b.css 1:209 the @media rule is nested too deep: it has no effect\n");
}

TEST_CASE("cascade gives the initial values of the text properties") {
    const Cascade cascade(R"(<div id="a"></div>)", {});

    CHECK(cascade.value("a", "color") == "rgb(0, 0, 0)");
    CHECK(cascade.value("a", "font-family").empty());
    CHECK(cascade.value("a", "font-weight") == "400");
    CHECK(cascade.value("a", "font-style") == "normal");
    CHECK(cascade.value("a", "line-height") == "normal");
    CHECK(cascade.value("a", "letter-spacing") == "normal");
    CHECK(cascade.value("a", "text-align") == "start");
    CHECK(cascade.value("a", "white-space") == "normal");
    CHECK(cascade.value("a", "text-overflow") == "clip");
    CHECK(cascade.value("a", "text-shadow") == "none");
    CHECK(cascade.value("a", "overflow-x") == "visible");
    CHECK(cascade.value("a", "overflow-y") == "visible");
}

TEST_CASE("cascade computes the text properties and children inherit them") {
    const Cascade cascade(R"(<div id="a"><div id="b"></div></div><div id="c"></div>)",
                          {
                              "#a { color: #f80; font-family: 'Noto Sans',  Fancy   Serif , serif;"
                              "  font-weight: bold; font-style: oblique 10deg; line-height: 1.5;"
                              "  letter-spacing: 0.5em; text-align: center; white-space: pre-wrap;"
                              "  text-overflow: ellipsis; overflow: hidden;"
                              "  text-shadow: 1px 2px red, #00f -1px 0 }"
                              "#b { font-size: 20px }",
                          });

    CHECK(cascade.value("a", "color") == "rgb(255, 136, 0)");
    CHECK(cascade.value("a", "font-family") == "\"Noto Sans\", \"Fancy Serif\", serif");
    CHECK(cascade.value("a", "font-weight") == "700");
    CHECK(cascade.value("a", "font-style") == "oblique");
    CHECK(cascade.value("a", "line-height") == "24px");
    CHECK(cascade.value("a", "letter-spacing") == "8px");
    CHECK(cascade.value("a", "text-align") == "center");
    CHECK(cascade.value("a", "white-space") == "pre-wrap");
    CHECK(cascade.value("a", "text-overflow") == "ellipsis");
    CHECK(cascade.value("a", "overflow-x") == "hidden");
    CHECK(cascade.value("a", "text-shadow") ==
          "rgb(255, 0, 0) 1px 2px 0px, rgb(0, 0, 255) -1px 0px 0px");
    // A factor inherits as a factor; a length in em inherits in px.
    CHECK(cascade.value("b", "color") == "rgb(255, 136, 0)");
    CHECK(cascade.value("b", "font-family") == "\"Noto Sans\", \"Fancy Serif\", serif");
    CHECK(cascade.value("b", "line-height") == "30px");
    CHECK(cascade.value("b", "letter-spacing") == "8px");
    CHECK(cascade.value("b", "text-shadow") ==
          "rgb(255, 0, 0) 1px 2px 0px, rgb(0, 0, 255) -1px 0px 0px");
    CHECK(cascade.value("b", "text-overflow") == "clip");
    CHECK(cascade.value("b", "overflow-x") == "visible");
    CHECK(cascade.value("c", "color") == "rgb(0, 0, 0)");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade resolves currentcolor to the color of the element") {
    const Cascade cascade(
        R"(<div id="a"><div id="b"></div></div>)",
        {
            "#a { color: red; border-top-style: solid; background-color: currentcolor }"
            "#b { color: currentcolor; text-shadow: 1px 1px; border-left-color: blue; color: lime "
            "}",
        });

    CHECK(cascade.value("a", "background-color") == "rgb(255, 0, 0)");
    CHECK(cascade.value("a", "border-top-color") == "rgb(255, 0, 0)");
    CHECK(cascade.value("b", "color") == "rgb(0, 255, 0)");
    CHECK(cascade.value("b", "text-shadow") == "rgb(0, 255, 0) 1px 1px 0px");
    CHECK(cascade.value("b", "border-left-color") == "rgb(0, 0, 255)");
}

TEST_CASE("cascade gives bolder and lighter weights from the weight of the parent") {
    const Cascade cascade(R"(<div id="a"><div id="b"><div id="c"></div></div></div>)"
                          R"(<div id="d"><div id="e"></div></div>)",
                          {
                              "#a { font-weight: 300 } #b, #c { font-weight: bolder }"
                              "#d { font-weight: 600 } #e { font-weight: lighter }",
                          });

    CHECK(cascade.value("b", "font-weight") == "400");
    CHECK(cascade.value("c", "font-weight") == "700");
    CHECK(cascade.value("e", "font-weight") == "400");
}

TEST_CASE("cascade sets the font longhands from the font shorthand") {
    const Cascade cascade(R"(<div id="a"></div><div id="b"></div><div id="c"></div>)",
                          {
                              "#a { font: italic bold 20px/1.25 Noto Sans, sans-serif }"
                              "#b { font-weight: 900; line-height: 3; font: 12px serif }"
                              "#c { font-style: italic; font: 12px }",
                          });

    CHECK(cascade.value("a", "font-style") == "italic");
    CHECK(cascade.value("a", "font-weight") == "700");
    CHECK(cascade.value("a", "font-size") == "20px");
    CHECK(cascade.value("a", "line-height") == "25px");
    CHECK(cascade.value("a", "font-family") == "\"Noto Sans\", sans-serif");
    // The shorthand resets the longhands that it does not give.
    CHECK(cascade.value("b", "font-weight") == "400");
    CHECK(cascade.value("b", "line-height") == "normal");
    CHECK(cascade.value("b", "font-size") == "12px");
    // A font with no family is not valid, so the longhands stay.
    CHECK(cascade.value("c", "font-style") == "italic");
    CHECK(cascade.value("c", "font-size") == "16px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:145 the value '12px' of 'font' is not supported: use a style and a "
          "weight, a size, '/' and a line height, and font families\n");
}

TEST_CASE("cascade writes font family names as Chrome does") {
    const Cascade cascade(R"(<div id="a"></div>)",
                          {
                              "#a { font-family: 'Arial', 'serif', My  Font, x_1 }",
                          });

    CHECK(cascade.value("a", "font-family") == "Arial, \"serif\", \"My Font\", x_1");
}

TEST_CASE("cascade reads a family name from its identifiers, not from the source text") {
    // The identifiers of the name in #b come from two style sheets.
    const Cascade cascade(R"(<div id="a"></div><div id="b"></div><div id="c"></div>)",
                          {
                              "#b { --first: Noto }",
                              "#b { --second: Sans }\n"
                              "#a { font-family: Noto /* a comment */ Sans, Big\\ Font }\n"
                              "#b { font-family: var(--second) var(--first) }\n"
                              "#c { font-family: \"inherit\", \"My\\ Font\", A B C D E F G }",
                          });

    CHECK(cascade.value("a", "font-family") == "\"Noto Sans\", \"Big Font\"");
    CHECK(cascade.value("b", "font-family") == "\"Sans Noto\"");
    CHECK(cascade.value("c", "font-family").empty());
    CHECK(cascade.diagnostics() ==
          "warning b.css 4:19 the value '\"inherit\", \"My\\ Font\", A B C D E F G' of "
          "'font-family' is not supported: use font family names, as strings or up to 6 "
          "identifiers, separated by commas\n");
}

TEST_CASE("cascade writes a family name in quotes that is a CSS-wide keyword with its quotes") {
    const Cascade cascade(R"(<div id="a"></div>)", {"#a { font-family: \"inherit\", 'unset' }"});

    CHECK(cascade.value("a", "font-family") == "\"inherit\", \"unset\"");
}

TEST_CASE("cascade keeps the first font families and shadows of a long list, with a warning") {
    const Cascade cascade(R"(<div id="a"></div>)",
                          {
                              "#a { font-family: a, b, c, d, e; text-shadow: 1px 1px, 2px 2px, "
                              "3px 3px, 4px 4px, 5px 5px }",
                          });

    CHECK(cascade.value("a", "font-family") == "a, b, c, d");
    CHECK(cascade.value("a", "text-shadow") ==
          "rgb(0, 0, 0) 1px 1px 0px, rgb(0, 0, 0) 2px 2px 0px, rgb(0, 0, 0) 3px 3px 0px, "
          "rgb(0, 0, 0) 4px 4px 0px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:19 the value of 'font-family' has more than 4 font families: the "
          "library uses only the first ones\n"
          "warning a.css 1:47 the value of 'text-shadow' has more than 4 shadows: the library "
          "uses only the first ones\n");
}

TEST_CASE("cascade keeps the blur of a text shadow, with no warning") {
    const Cascade cascade(R"(<div id="a"></div>)", {
                                                       "#a { text-shadow: 1px 1px 3px red }",
                                                   });

    CHECK(cascade.value("a", "text-shadow") == "rgb(255, 0, 0) 1px 1px 3px");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade rejects text property values that are not valid, with a warning") {
    const Cascade cascade(R"(<div id="a"></div>)",
                          {
                              "#a { font-weight: 1001; font-weight: 0; font-family: inherit, a;"
                              " font-family: a,, b; line-height: -1; text-align: middle;"
                              " text-shadow: 1px; text-shadow: red 1px 1px blue;"
                              " text-shadow: 1px 1px -2px; overflow: hidden scroll auto }",
                          });

    CHECK(cascade.value("a", "font-weight") == "400");
    CHECK(cascade.value("a", "font-family").empty());
    CHECK(cascade.value("a", "line-height") == "normal");
    CHECK(cascade.value("a", "text-shadow") == "none");
    CHECK(cascade.value("a", "overflow-x") == "visible");
    // One warning for each declaration.
    std::size_t count = 0;
    for (const char letter : cascade.diagnostics()) {
        count += letter == '\n' ? 1 : 0;
    }
    CHECK(count == 10);
}

TEST_CASE("cascade gives auto for visible overflow next to a scrolling axis") {
    const Cascade cascade(R"(<div id="a"></div><div id="b"></div>)",
                          {
                              "#a { overflow-x: scroll } #b { overflow: clip visible }",
                          });

    CHECK(cascade.value("a", "overflow-x") == "scroll");
    CHECK(cascade.value("a", "overflow-y") == "auto");
    CHECK(cascade.value("b", "overflow-x") == "clip");
    CHECK(cascade.value("b", "overflow-y") == "visible");
}

TEST_CASE("cascade accepts inline and inline-block display values") {
    const Cascade cascade(R"(<div><div id="a"></div><div id="b"></div></div>)",
                          {
                              "#a { display: inline-block } #b { display: block; display: inline }",
                          });

    CHECK(cascade.value("a", "display") == "inline-block");
    CHECK(cascade.value("b", "display") == "inline");
    CHECK(cascade.diagnostics().empty());
}

namespace {

// Parses one style sheet and records its warnings.
struct ParsedSheet {
    explicit ParsedSheet(std::string_view text) {
        recorder = FileRecorder{.file = "a.css", .out = &diagnostics};
        const HostAllocator allocator(counting.interface());
        const DiagnosticSink sink(&FileRecorder::report, &recorder);
        const std::expected<StyleSheet*, Error> created = StyleSheet::create(text, allocator, sink);
        REQUIRE(created.has_value());
        sheet = *created;
    }
    ~ParsedSheet() {
        if (sheet != nullptr) {
            HostAllocator(counting.interface()).destroy(sheet, RKUI_MEMORY_TAG_DOCUMENT);
        }
    }
    ParsedSheet(const ParsedSheet&) = delete;
    ParsedSheet& operator=(const ParsedSheet&) = delete;
    ParsedSheet(ParsedSheet&&) = delete;
    ParsedSheet& operator=(ParsedSheet&&) = delete;

    rakit::test::CountingAllocator counting;
    std::string diagnostics;
    FileRecorder recorder;
    StyleSheet* sheet = nullptr;
};

} // namespace

TEST_CASE("the CSS parser reads the descriptors of @font-face rules") {
    const ParsedSheet parsed(
        "@font-face { font-family: 'Noto Sans'; src: url(fonts/a.woff2) format('woff2'),"
        "  local(Arial), url(\"fonts/a.ttf\") format(truetype), url(b.otf);"
        "  font-weight: 300 700; font-style: italic; font-display: swap }\n"
        "@font-face { font-family: Menu Font; src: url(c.ttf) }");

    REQUIRE(parsed.sheet->font_faces().size() == 2);
    const rakit::ui::FontFaceRule& first = parsed.sheet->font_faces()[0];
    CHECK(rakit::ui::same_family_name(first.family, "noto sans"));
    CHECK(first.min_weight == 300.0F);
    CHECK(first.max_weight == 700.0F);
    CHECK(first.style == rakit::ui::FontStyle::italic);
    const std::span<const rakit::ui::FontSource> sources = parsed.sheet->sources(first);
    REQUIRE(sources.size() == 2);
    CHECK(sources[0].url == "fonts/a.ttf");
    CHECK(sources[1].url == "b.otf");
    const rakit::ui::FontFaceRule& second = parsed.sheet->font_faces()[1];
    CHECK(rakit::ui::same_family_name(second.family, "Menu  Font") == false);
    CHECK(rakit::ui::same_family_name(second.family, "menu font"));
    CHECK(second.min_weight == 400.0F);
    CHECK(second.style == rakit::ui::FontStyle::normal);
    CHECK(parsed.diagnostics.empty());
}

TEST_CASE("the CSS parser warns about @font-face rules that it cannot use") {
    const ParsedSheet parsed(
        "@font-face { src: url(a.ttf) }\n"
        "@font-face { font-family: a, b; unicode-range: U+0-7F; font-weight: heavy; src: x }\n"
        "@media (width) { @font-face { font-family: c; src: url(c.ttf) } }\n"
        "@font-face;\n");

    CHECK(parsed.sheet->font_faces().empty());
    CHECK(parsed.diagnostics ==
          "warning a.css 1:1 the @font-face rule has no font-family: it has no effect\n"
          "warning a.css 2:27 the value 'a, b' of the @font-face descriptor 'font-family' is not "
          "valid\n"
          "warning a.css 2:33 the @font-face descriptor 'unicode-range' is not supported\n"
          "warning a.css 2:69 the value 'heavy' of the @font-face descriptor 'font-weight' is not "
          "valid\n"
          "warning a.css 2:81 an src entry of the @font-face rule must start with url()\n"
          "warning a.css 2:1 the @font-face rule has no font-family: it has no effect\n"
          "warning a.css 3:18 an @font-face rule in an @media rule is not supported: put it at "
          "the top of the style sheet\n"
          "warning a.css 4:1 the @font-face rule has no block: it has no effect\n");
}

TEST_CASE("cascade makes top-level elements and flex items block-level") {
    const Cascade cascade(
        R"(<span id="a"><span id="b"></span></span><div id="c"><span id="d"></span>)"
        R"(<span id="e"></span><span id="f"></span></div>)",
        {
            "#c { display: flex } #e { display: inline-block } #f { display: none }",
        });

    CHECK(cascade.value("a", "display") == "block");
    CHECK(cascade.value("b", "display") == "inline");
    CHECK(cascade.value("d", "display") == "block");
    CHECK(cascade.value("e", "display") == "block");
    CHECK(cascade.value("f", "display") == "none");
}

TEST_CASE("cascade keeps the states that the selectors test on each element") {
    const Cascade cascade(
        R"(<div id="list"><p id="a" class="item"><span id="a1">x</span></p><p id="b">y</p></div>)",
        {".item:hover span { color: #ff0000 } #b:focus { color: #00ff00 }"});
    REQUIRE(cascade.ok());
    // .item:hover is tested only on the elements with the class item, as the
    // class comes first in the compound.
    CHECK(cascade.tested("a") == rakit::ui::element_state_hover);
    CHECK(cascade.tested("list") == 0);
    CHECK(cascade.tested("a1") == 0);
    CHECK(cascade.tested("b") == rakit::ui::element_state_focus);
}

TEST_CASE("cascade notes when a selector tests a state for an element after it") {
    const Cascade cascade(
        R"(<div id="list"><p id="a"><b id="a1"></b></p><p id="b"></p><p id="c"><b id="c1"></b></p>)"
        R"(</div>)",
        {
            "#a:hover ~ #c b { width: 1px } #b:focus { width: 2px } #list:hover > p + #b "
            "{ width: 3px } #c:is(#b:active + p) { width: 4px }",
        });
    REQUIRE(cascade.ok());
    using namespace rakit::ui;
    CHECK(cascade.tested("a") == (element_state_hover | tested_for_later_siblings));
    CHECK(cascade.tested("b") ==
          (unsigned{element_state_focus} | element_state_active | tested_for_later_siblings));
    // The p is in the list, so it is not after it.
    CHECK(cascade.tested("list") == element_state_hover);
    CHECK(cascade.tested("c") == 0);
}

TEST_CASE("cascade keeps the tested states of an element for a later sibling that it does not "
          "compute again") {
    Cascade cascade(R"(<p id="a"></p><p id="b"></p>)", {"#a:hover + #b { width: 1px }"});
    REQUIRE(cascade.ok());
    const unsigned before = cascade.tested("a");
    (void)cascade.recompute({"a"});
    CHECK(cascade.tested("a") == before);
}

TEST_CASE("cascade computes again the styles of the subtrees of the roots with the new states, "
          "and keeps the other styles") {
    Cascade cascade(
        R"(<div id="list"><p id="a" class="item"><span id="a1">x</span></p><p id="b">y</p></div>)",
        {".item:hover span { color: #ff0000 } #list:hover { color: #0000ff }"});
    REQUIRE(cascade.ok());
    cascade.set_state("a", rakit::ui::element_state_hover);
    cascade.set_state("list", rakit::ui::element_state_hover);
    const std::vector<NodeIndex> changed = cascade.recompute({"a"});
    CHECK(cascade.value("a1", "color") == "rgb(255, 0, 0)");
    // The list is not a root, so it keeps its style.
    CHECK(cascade.value("list", "color") == "rgb(0, 0, 0)");
    CHECK(cascade.value("b", "color") == "rgb(0, 0, 0)");
    // The p, the span and the text.
    CHECK(changed.size() == 3);
    CHECK(changed.front() == cascade.node_of("a"));
}

TEST_CASE("cascade computes rem with the font size of the root also when the root stays") {
    Cascade cascade(R"(<html><body><p id="a" class="item">x</p></body></html>)",
                    {"html { font-size: 20px } .item:hover { width: 2rem }"});
    REQUIRE(cascade.ok());
    cascade.set_state("a", rakit::ui::element_state_hover);
    (void)cascade.recompute({"a"});
    CHECK(cascade.value("a", "width") == "40px");
}

TEST_CASE("cascade matches ancestor compounds by element name in any ASCII case, and by id and "
          "class") {
    const Cascade cascade(
        R"(<div id="panel" class="dark"><section><p id="text">x</p></section></div>)",
        {
            "DIV P { width: 10px } #panel p { height: 20px } .dark > section > p { margin-top: 3px "
            "}"
            ".light p { margin-left: 4px }",
        });
    REQUIRE(cascade.ok());
    CHECK(cascade.value("text", "width") == "10px");
    CHECK(cascade.value("text", "height") == "20px");
    CHECK(cascade.value("text", "margin-top") == "3px");
    CHECK(cascade.value("text", "margin-left") == "0px");
}

TEST_CASE("cascade compares the layers of two rules before their specificity") {
    const Cascade cascade(R"(<div id="a" class="x"></div>)",
                          {
                              "@layer first { #a.x { width: 1px; height: 1px } }\n"
                              "@layer second { div { width: 2px } }\n"
                              "div { height: 3px }\n"
                              "@layer first { #a.x { width: 4px; height: 4px; min-width: 4px } }",
                          });

    CHECK(cascade.value("a", "width") == "2px");
    CHECK(cascade.value("a", "height") == "3px");
    CHECK(cascade.value("a", "min-width") == "4px");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade takes the order of the layers from an @layer statement") {
    const Cascade cascade(R"(<div id="a"></div>)",
                          {
                              "@LAYER second, First ;\n"
                              "@layer First { div { width: 1px } }\n"
                              "@layer first { div { height: 1px } }\n"
                              "@layer second { div { width: 2px; height: 2px } }",
                          });

    // The names depend on case: "first" is a third layer.
    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "1px");
}

TEST_CASE("cascade puts the rules of a layer after the rules of the layers in it") {
    const Cascade cascade(
        R"(<div id="a"></div>)",
        {
            "@layer one.sub { div { width: 1px; height: 1px; min-width: 1px } }\n"
            "@layer two { div { min-height: 2px } }\n"
            "@layer one { div { width: 3px } @layer last { div { height: 4px } }\n"
            "  @layer sub { div { height: 5px; min-width: 5px } } }\n"
            "@layer one { div { min-height: 6px } }",
        });

    CHECK(cascade.value("a", "width") == "3px");
    CHECK(cascade.value("a", "height") == "4px");
    CHECK(cascade.value("a", "min-width") == "5px");
    CHECK(cascade.value("a", "min-height") == "2px");
}

TEST_CASE("cascade reverses the order of the layers for important declarations") {
    const Cascade cascade(R"(<div id="a" style="height: 9px; min-width: 9px !important"></div>)",
                          {
                              "@layer one, two;\n"
                              "@layer one { div { width: 1px !important; height: 1px !important; "
                              "min-width: 1px !important; min-height: 1px !important }\n"
                              "  @layer sub { div { min-height: 2px !important } } }\n"
                              "@layer two { #a { width: 3px !important } }\n"
                              "#a { width: 4px !important; height: 4px }",
                          });

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "1px");
    CHECK(cascade.value("a", "min-width") == "9px");
    CHECK(cascade.value("a", "min-height") == "2px");
}

TEST_CASE("cascade makes each @layer block with no name a new layer") {
    const Cascade cascade(R"(<div id="a" class="x"></div>)",
                          {
                              "@layer { div.x { width: 1px } @layer sub { div.x { height: 1px } } }"
                              "@layer { div { width: 2px } @layer sub { div { height: 2px } } }",
                          });

    CHECK(cascade.value("a", "width") == "2px");
    CHECK(cascade.value("a", "height") == "2px");
}

TEST_CASE("cascade uses the same layers in all style sheets of a document") {
    const Cascade cascade(R"(<div id="a" class="x"></div>)",
                          {
                              "@layer reset, theme;",
                              "@layer theme.dark { div { width: 1px } }",
                              "@layer reset { div.x { width: 2px } } "
                              "@layer theme { div { height: 3px } "
                              "@layer light { div { width: 3px } } @layer dark { } }",
                          });

    CHECK(cascade.value("a", "width") == "3px");
    CHECK(cascade.value("a", "height") == "3px");
}

TEST_CASE("cascade counts a layer only in an @media rule that matches") {
    constexpr std::string_view sheet = "@media (min-width: 100px) { @layer second; }\n"
                                       "@layer first { div { width: 1px } }\n"
                                       "@layer second { div { width: 2px } }";

    CHECK(value_at(sheet, 200.0F, 200.0F) == "1px");
    CHECK(value_at(sheet, 50.0F, 200.0F) == "2px");
}

TEST_CASE("cascade applies @media in a layer, and compares custom properties by layer") {
    constexpr std::string_view sheet =
        "@layer one, two;\n"
        "@layer two { @media (min-width: 100px) { div { --size: 1px } } }\n"
        "@layer one { div:not(p) { --size: 2px } div { --size: 3px; width: var(--size) } }";

    CHECK(value_at(sheet, 200.0F, 200.0F) == "1px");
    CHECK(value_at(sheet, 50.0F, 200.0F) == "2px");
}

TEST_CASE("cascade gives a warning for an @layer rule that is not valid") {
    const Cascade cascade(R"(<div id="a"></div>)", {
                                                       "@layer a,, b;\n"
                                                       "@layer b { div { width: 1px } }\n"
                                                       "@layer a { div { width: 2px } }\n"
                                                       "@layer c, d { div { height: 3px } }\n"
                                                       "@layer c .d { div { height: 4px } }\n"
                                                       "@layer c. { div { height: 5px } }\n"
                                                       "@layer 1;\n"
                                                       "@layer;\n"
                                                       "div { min-width: 6px }\n"
                                                       "@layer c",
                                                   });

    CHECK(cascade.value("a", "width") == "2px");
    CHECK(cascade.value("a", "height") == "auto");
    CHECK(cascade.value("a", "min-width") == "6px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:1 the @layer rule with 'a,, b' is not valid: use names, such as a, "
          "a.b\n"
          "warning a.css 4:1 the @layer rule with 'c, d' is not valid: use one name, such as a or "
          "a.b\n"
          "warning a.css 5:1 the @layer rule with 'c .d' is not valid: use one name, such as a or "
          "a.b\n"
          "warning a.css 6:1 the @layer rule with 'c.' is not valid: use one name, such as a or "
          "a.b\n"
          "warning a.css 7:1 the @layer rule with '1' is not valid: use names, such as a, a.b\n"
          "warning a.css 8:1 the @layer rule has no name and no block: it has no effect\n");
}

TEST_CASE("cascade gives many layers in a short time, with the right order") {
    // Each layer has a layer in it, and one name comes back in each block.
    std::string sheet = "@layer same;";
    for (int number = 0; number < 20000; ++number) {
        const std::string name = "n" + std::to_string(number);
        sheet += "@layer " + name + "{ @layer same { div { width: 1px } } }";
    }
    sheet += "@layer same { div { width: 2px; height: 2px } }"
             "@layer n19999 { div { width: 3px } } @layer n19998 { div { width: 4px } }";
    std::string deep = "@layer x";
    for (int level = 0; level < 20000; ++level) {
        deep += ".x";
    }
    deep += " { div { min-width: 1px } } @layer x.x { div { min-width: 2px } }";
    const Cascade cascade(R"(<div id="a"></div>)", {sheet, deep});

    CHECK(cascade.value("a", "width") == "3px");
    CHECK(cascade.value("a", "height") == "2px");
    CHECK(cascade.value("a", "min-width") == "2px");
}

// The answer of the library to an @supports condition, and its warnings.
static std::string supports(std::string_view condition) {
    const std::string sheet =
        "@supports " + std::string(condition) + "{ div { width: 1px } } div { height: 2px }";
    const Cascade cascade(R"(<div id="a"></div>)", {sheet});
    CHECK(cascade.value("a", "height") == "2px");
    return (cascade.value("a", "width") == "1px" ? "yes" : "no") +
           std::string(cascade.diagnostics());
}

TEST_CASE("cascade applies @supports when the library supports the declaration") {
    CHECK(supports("(display: flex) ") == "yes");
    CHECK(supports("(display: grid)") == "yes");
    CHECK(supports("(grid-template-columns: repeat(2, minmax(0, 1fr)))") == "yes");
    CHECK(supports("(WIDTH:1px)") == "yes");
    CHECK(supports("( width : calc(1px + 10%) !important )") == "yes");
    CHECK(supports("(width: inherit)") == "yes");
    CHECK(supports("(width: var(--x))") == "yes");
    CHECK(supports("(--x: { a: b })") == "yes");
    CHECK(supports("(--x:)") == "yes");
    CHECK(supports("(color: color-mix(in lab, red, red))") == "yes");
    CHECK(supports("(-rk-sound-click: none)") == "yes");
    // As in Chrome, a declaration needs no parentheses.

    CHECK(supports("(width: red)") == "no");
    CHECK(supports("(colour: red)") == "no");
    CHECK(supports("(-webkit-hyphens: none)") == "no");
    CHECK(supports("(width:)") == "no");
    CHECK(supports("(grid-template-columns: subgrid)") == "no");
    CHECK(supports("(grid-template-areas: 'a b')") == "no");
    CHECK(supports("(grid-area: header)") == "no");
}

TEST_CASE("cascade makes @supports false for a value that the library uses only in part") {
    // The library has a warning for these values: table is a block, and dashed
    // is solid.
    CHECK(supports("(display: table)") == "no");
    CHECK(supports("(border-style: dashed)") == "no");
    CHECK(supports("(background: none, red)") == "no");
    CHECK(supports("(background: red text)") == "no");
    CHECK(supports("(background: red center / cover no-repeat)") == "yes");
    CHECK(supports("(transition: width 1s)") == "yes");
}

TEST_CASE("cascade reads not, and, or and parentheses in @supports") {
    CHECK(supports("not (a: b)") == "yes");
    CHECK(supports("NOT (width: 1px)") == "no");
    CHECK(supports("(width: 1px) and (height: 1px)") == "yes");
    CHECK(supports("(width: 1px) And (a: b)and (height: 1px)") == "no");
    CHECK(supports("(a: b) or (c: d) or (width: 1px)") == "yes");
    CHECK(supports("(a: b) or (c: d)") == "no");
    CHECK(supports("(((width: 1px))) and (not ((a: b)))") == "yes");
    CHECK(supports("((a: b) or (width: 1px)) and (not (a: b))") == "yes");
    // The last rule of a style sheet of Tailwind CSS 4.
    CHECK(supports("((-webkit-hyphens: none) and (not (margin-trim: block))) or "
                   "((-moz-orient: inline) and (not (color:rgb(from red r g b))))") == "no");
}

TEST_CASE("cascade answers selector() in @supports for the selectors of the library") {
    CHECK(supports("selector(a > b)") == "yes");
    CHECK(supports("SELECTOR( :not(.a, #b):nth-child(2n+1) )") == "yes");
    CHECK(supports("selector(&)") == "yes");
    CHECK(supports("not selector(:target)") == "yes");

    CHECK(supports("selector(a, b)") == "no");
    CHECK(supports("selector(:foo)") == "no");
    CHECK(supports("selector(:is(:foo, a))") == "no");
    // The library reads a pseudo-element, but it does not draw it yet.
    CHECK(supports("selector(a::before)") == "no");
    // The tests for fonts are not mistakes.
    CHECK(supports("font-tech(color-COLRv1)") == "no");
    CHECK(supports("not font-format(woff2)") == "yes");
}

TEST_CASE("cascade gives a warning for an @supports condition with a mistake, and makes it false") {
    const auto mistake = [](std::string_view part, int column) {
        return "nowarning a.css 1:" + std::to_string(column) + " the part '" + std::string(part) +
               "' of the @supports condition is not valid: it is false\n";
    };
    CHECK(supports("(width: 1px) and (height: 1px) or (width: 1px)") ==
          mistake("or (width: 1px)", 42));
    CHECK(supports("not (a: b) and (width: 1px)") == mistake("and (width: 1px)", 22));
    CHECK(supports("not not (width: 1px)") == mistake("not (width: 1px)", 15));
    CHECK(supports("(width: 1px) (height: 1px)") == mistake("(height: 1px)", 24));
    CHECK(supports("(width: 1px) and") == mistake("and", 24));
    CHECK(supports("(width: 1px)and(width: 1px)") == mistake("and(width: 1px)", 23));
    CHECK(supports("not(a: b)") == mistake("not(a: b)", 11));
    CHECK(supports("foo(x)") == mistake("foo(x)", 11));
    CHECK(supports("(width)") == mistake("width", 12));
    CHECK(supports("(width: 1px; x)") == mistake("width: 1px; x", 12));
    CHECK(supports("selector()") == mistake("selector()", 11));
    CHECK(supports("()") == mistake("()", 11));
    CHECK(supports("x") == mistake("x", 11));
    CHECK(supports("") ==
          "nowarning a.css 1:1 the @supports rule has no condition: it has no effect\n");

    // A mistake in a part makes only this part false.
    CHECK(supports("not (a b)") == "yes" + mistake("a b", 16).substr(2));
    CHECK(supports("(a b) or (width: 1px)") == "yes" + mistake("a b", 12).substr(2));
}

TEST_CASE("cascade reads the rules in a true @supports block, and drops a false block with no "
          "warning") {
    const Cascade cascade(R"(<div id="a"></div>)",
                          {
                              "@supports (width: 1px) { @layer one { div { width: 1px } }\n"
                              "  @media print { div { width: 2px } } @font-face { } }\n"
                              "@supports (a: b) { @layer two; div { a: b } @font-face { } }\n"
                              "@layer three { div { width: 3px } }\n"
                              "@layer two { div { width: 4px } }\n"
                              "@supports (width: 1px);\n"
                              "div { height: 5px }\n"
                              "@supports (width: 1px) { div { min-width: 6px }",
                          });

    // The false block does not put the layer two before the layer three.
    CHECK(cascade.value("a", "width") == "4px");
    CHECK(cascade.value("a", "height") == "5px");
    CHECK(cascade.value("a", "min-width") == "6px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 2:39 the @font-face rule has no font-family: it has no effect\n"
          "warning a.css 6:1 the @supports rule has no block: it has no effect\n");
}

TEST_CASE("cascade limits the depth of an @supports condition and of its blocks") {
    const auto nested = [](std::size_t depth) {
        return std::string(depth, '(') + "width: 1px" + std::string(depth, ')');
    };
    CHECK(supports(nested(32)) == "yes");
    CHECK(supports(nested(33)).starts_with("nowarning a.css 1:44 the part 'width: 1px"));
    CHECK(supports(nested(100000)).starts_with("nowarning a.css 1:44 the part '((((("));

    std::string deep;
    for (int level = 0; level < 17; ++level) {
        deep += "@supports (width: 1px) { ";
    }
    const Cascade cascade(R"(<div id="a"></div>)", {deep + "div { width: 1px }"});
    CHECK(cascade.value("a", "width") == "auto");
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:401 the @supports rule is nested too deep: it has no effect\n");
}

TEST_CASE("cascade puts the declarations after a nested rule after it in the cascade") {
    const Cascade cascade(R"(<div id="a"></div><p id="b"></p>)",
                          {
                              "div { width: 1px; & { width: 2px; height: 2px } width: 3px }\n"
                              "p { width: 1px; height: 1px; & { width: 2px } }",
                          });

    CHECK(cascade.value("a", "width") == "3px");
    CHECK(cascade.value("a", "height") == "2px");
    CHECK(cascade.value("b", "width") == "2px");
    CHECK(cascade.value("b", "height") == "1px");
}

TEST_CASE("cascade reads & at each place of a nested selector") {
    const Cascade cascade(
        "<div class=\"a\"><p id=\"in\" class=\"a b\"></p><i id=\"i\"></i></div>"
        "<p id=\"next\"></p><b id=\"later\"></b>"
        "<div class=\"x\"><p id=\"u\" class=\"a c\"></p></div><span id=\"s\"></span>",
        {
            ".a {\n"
            "  > p { width: 1px }\n"
            "  + p { width: 2px }\n"
            "  ~ b { width: 3px }\n"
            "  > & { height: 4px }\n"
            "  &.b { min-width: 5px }\n"
            "  p& { min-height: 6px }\n"
            "  .x & { width: 7px }\n"
            "  &&.c { height: 8px }\n"
            "  span:not(&) { width: 9px }\n"
            "  :is(&, i) { margin-top: 10px }\n"
            "  :is(i) { margin-top: 11px }\n"
            "}",
        });

    CHECK(cascade.value("in", "width") == "1px");
    CHECK(cascade.value("next", "width") == "2px");
    CHECK(cascade.value("later", "width") == "3px");
    CHECK(cascade.value("in", "height") == "4px");
    CHECK(cascade.value("in", "min-width") == "5px");
    CHECK(cascade.value("in", "min-height") == "6px");
    CHECK(cascade.value("u", "width") == "7px");
    CHECK(cascade.value("u", "height") == "8px");
    CHECK(cascade.value("s", "width") == "9px");
    // ":is(&, i)" has a "&", so it matches outside of .a; ":is(i)" does not.
    CHECK(cascade.value("in", "margin-top") == "10px");
    CHECK(cascade.value("i", "margin-top") == "11px");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade matches the parts of & on their own, as :is() does") {
    // ".x &" with ".a .b" also matches an .x inside the .a, as in Chrome.
    const Cascade cascade(
        "<div class=\"a\"><div class=\"x\"><p id=\"in\" class=\"b\"></p></div></div>"
        "<div class=\"x\"><div class=\"a\"><p id=\"out\" class=\"b\"></p></div></div>"
        "<div class=\"x\"><p id=\"no\" class=\"b\"></p></div>",
        {".a .b { .x & { width: 1px } }"});

    CHECK(cascade.value("in", "width") == "1px");
    CHECK(cascade.value("out", "width") == "1px");
    CHECK(cascade.value("no", "width") == "auto");
}

TEST_CASE("cascade gives & the specificity of the most specific selector around it") {
    const Cascade cascade(
        R"(<div id="a" class="a"><p id="b" class="c"></p></div>)",
        {
            ".a, #none { & { width: 1px } @media all { height: 1px; & { min-width: 1px } }\n"
            "  i { } min-height: 1px }\n"
            ".a.a { width: 2px; height: 2px; min-width: 2px; min-height: 2px }\n"
            // A selector with a pseudo-element does not count.
            ".a, #none::before { & .c { width: 1px } }\n"
            ".a .c.c { width: 2px }\n"
            ".a { :where(&) .c { height: 1px } }\n"
            "p { height: 2px }",
        });

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "min-width") == "1px");
    // Declarations with no "&" keep the specificity of the selector that matched.
    CHECK(cascade.value("a", "height") == "2px");
    CHECK(cascade.value("a", "min-height") == "2px");
    CHECK(cascade.value("b", "width") == "2px");
    CHECK(cascade.value("b", "height") == "1px");
}

TEST_CASE("cascade makes & the root element where no style rule is around it") {
    const Cascade cascade(R"(<html id="root"><body id="body"><p id="a"></p></body></html>)",
                          {
                              "html { width: 1px } & { width: 2px; height: 2px }\n"
                              "@media all { & p { width: 3px } p:not(&) { height: 3px } }",
                          });

    // It has no specificity.
    CHECK(cascade.value("root", "width") == "1px");
    CHECK(cascade.value("root", "height") == "2px");
    CHECK(cascade.value("body", "height") == "auto");
    CHECK(cascade.value("a", "width") == "3px");
    CHECK(cascade.value("a", "height") == "3px");
}

TEST_CASE("cascade applies @media, @supports and @layer in a style rule") {
    constexpr std::string_view sheet =
        "div { width: 1px; --x: 1px;\n"
        "  @media (min-width: 100px) { --x: 2px; @supports (width: 1px) {\n"
        "    &:not(p) { --x: 3px; } } }\n"
        "  @supports (a: b) { width: 9px }\n"
        "  @layer low { width: 8px; --y: 1px; & { --z: 1px } } }\n"
        "p, div { width: calc(var(--x) + 10 * var(--y) + 100 * var(--z)) }";

    CHECK(value_at(sheet, 200.0F, 200.0F) == "113px");
    CHECK(value_at(sheet, 50.0F, 200.0F) == "111px");
}

TEST_CASE("cascade drops a nested rule that is not valid, and reads the rules after it") {
    const Cascade cascade(R"(<div id="a"><p id="b"></p></div>)",
                          {
                              "div {\n"
                              "  p, :foo { width: 1px }\n"
                              "  &p { width: 2px }\n"
                              "  > { width: 3px }\n"
                              "  @layer x, y;\n"
                              "  @font-face { font-family: f }\n"
                              "  @property --p { }\n"
                              "  @unknown { p { width: 4px } }\n"
                              "  &::before { width: 5px; b { a: b } }\n"
                              "  ;; p { height: 6px }\n"
                              "  height: 7px\n"
                              "}\n"
                              ":foo { p { width: 8px } }",
                          });

    CHECK(cascade.value("b", "width") == "auto");
    CHECK(cascade.value("b", "height") == "6px");
    CHECK(cascade.value("a", "height") == "7px");
    CHECK(cascade.diagnostics() ==
          "warning a.css 2:6 the selector ':foo' is not supported: the rule has no effect\n"
          "warning a.css 3:3 the selector '&p' is not supported: the rule has no effect\n"
          "warning a.css 4:3 the selector '>' is not supported: the rule has no effect\n"
          "warning a.css 5:3 an @layer rule with no block has no effect in a style rule\n"
          "warning a.css 6:3 the at-rule '@font-face' is not supported in a style rule\n"
          "warning a.css 7:3 the at-rule '@property' is not supported in a style rule\n"
          "warning a.css 8:3 the at-rule '@unknown' is not supported\n"
          "warning a.css 9:4 the pseudo-element '::before' is not supported yet\n"
          "warning a.css 13:1 the selector ':foo' is not supported: the rule has no effect\n");
}

TEST_CASE("cascade limits the depth of nested rules, and the size of a selector with &") {
    const auto nested = [](std::string_view rule, int depth) {
        std::string sheet;
        for (int level = 0; level < depth; ++level) {
            sheet += rule;
        }
        return "div { " + sheet + "width: 1px";
    };
    const auto width_of = [](const std::string& sheet) {
        const Cascade cascade(R"(<div id="a"></div>)", {sheet});
        return std::string(cascade.value("a", "width")) + cascade.diagnostics();
    };
    CHECK(width_of(nested("& { ", 15)) == "1px");
    CHECK(width_of(nested("& { ", 16)) ==
          "autowarning a.css 1:67 the rule '&' is nested too deep: it has no effect\n");
    CHECK(width_of(nested("@media all { & { ", 8)) ==
          "autowarning a.css 1:139 the rule '&' is nested too deep: it has no effect\n");
    // Each level is two times as large as the one before it: level 11 has 6142
    // simple selectors, and level 12 is past the limit of 10000.
    CHECK(width_of(nested("&& { ", 11)) == "1px");
    CHECK(width_of(nested("&& { ", 12)) ==
          "autowarning a.css 1:62 the selector '&&' is not supported: the rule has no effect\n");
    // The levels of the lists in one selector.
    CHECK(width_of(nested(":is(:is(:is(&))) { ", 7)) == "1px");
    CHECK(width_of(nested(":is(:is(:is(&))) { ", 9)).starts_with("autowarning a.css 1:"));
}

TEST_CASE("cascade reads many nested rules in a short time") {
    std::string sheet = "div { ";
    for (int number = 0; number < 50000; ++number) {
        sheet += "p { height: 1px } width: 1px; ";
    }
    const Cascade cascade(R"(<div id="a"><p id="b"></p></div>)", {sheet + "}"});

    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("b", "height") == "1px");
}

TEST_CASE("cascade gives a custom property the start value of its @property rule") {
    const Cascade cascade(
        R"(<div id="a"><p id="b"></p></div>)",
        {
            "@property --size { syntax: \"*\"; inherits: false; initial-value: 4px }\n"
            "@property --on { syntax: '<length>'; inherits: TRUE; initial-value:  5px ; foo: 1 }\n"
            "@property --none { syntax: \"*\"; inherits: false }\n"
            "div, p { width: var(--size); height: var(--on); min-width: var(--none, 6px);\n"
            "  --copy: var(--size) }\n"
            "div { --size: 7px; --on: 8px; --none: 9px }",
        });

    CHECK(cascade.value("a", "width") == "7px");
    CHECK(cascade.value("a", "height") == "8px");
    CHECK(cascade.value("a", "min-width") == "9px");
    CHECK(cascade.value("b", "width") == "4px");
    CHECK(cascade.value("b", "height") == "8px");
    CHECK(cascade.value("b", "min-width") == "6px");
    CHECK(cascade.value("a", "--copy") == "7px");
    CHECK(cascade.value("b", "--copy") == "4px");
    CHECK(cascade.value("b", "--size") == "4px");
    CHECK(cascade.value("b", "--on") == "8px");
    CHECK(cascade.value("b", "--none").empty());
    CHECK(cascade.diagnostics() ==
          "warning a.css 2:76 the @property descriptor 'foo' is not supported\n");
}

TEST_CASE("cascade reads inherit, initial and unset for a registered custom property") {
    const Cascade cascade(
        "<div id=\"a\"><p id=\"inherit\"></p><p id=\"initial\"></p><p id=\"unset\"></p></div>"
        "<p id=\"top\"></p>",
        {
            "@property --own { syntax: \"*\"; inherits: false; initial-value: 1px }\n"
            "@property --all { syntax: \"*\"; inherits: true; initial-value: 2px }\n"
            "div { --own: 3px; --all: 4px }\n"
            "#inherit, #top { --own: inherit; --all: inherit }\n"
            "#initial { --own: initial; --all: initial }\n"
            "#unset { --own: unset; --all: unset }\n"
            "p { width: var(--own, 9px); height: var(--all, 9px) }",
        });

    CHECK(cascade.value("inherit", "width") == "3px");
    CHECK(cascade.value("inherit", "height") == "4px");
    CHECK(cascade.value("initial", "width") == "1px");
    CHECK(cascade.value("initial", "height") == "2px");
    CHECK(cascade.value("unset", "width") == "1px");
    CHECK(cascade.value("unset", "height") == "4px");
    CHECK(cascade.value("top", "width") == "1px");
    CHECK(cascade.value("top", "height") == "2px");
}

TEST_CASE("cascade gives a registered custom property with a failed var() the value of Chrome") {
    // With the syntax "*", the property has no value, and with another syntax
    // it is unset.
    const Cascade cascade(
        R"(<div id="a"><p id="b"><span id="c"></span></p></div>)",
        {
            "@property --any { syntax: \" * \"; inherits: false; initial-value: 1px }\n"
            "@property --any-all { syntax: \"*\"; inherits: true; initial-value: 2px }\n"
            "@property --typed { syntax: \"<length>\"; inherits: false; initial-value: 3px }\n"
            "@property --typed-all { syntax: \"<length>\"; inherits: true; initial-value: 4px }\n"
            "div { --any: 5px; --any-all: 6px; --typed: 7px; --typed-all: 8px }\n"
            "p { --any: var(--no); --any-all: var(--any-all); --typed: var(--typed);\n"
            "  --typed-all: var(--no) }\n"
            "* { width: var(--any, 9px); height: var(--any-all, 9px); min-width: var(--typed, 9px);"
            "  min-height: var(--typed-all, 9px) }",
        });

    CHECK(cascade.value("b", "width") == "9px");
    CHECK(cascade.value("b", "height") == "9px");
    CHECK(cascade.value("b", "min-width") == "3px");
    CHECK(cascade.value("b", "min-height") == "8px");
    CHECK(cascade.value("b", "--any-all").empty());
    CHECK(cascade.value("c", "width") == "1px");
    CHECK(cascade.value("c", "height") == "9px");
    CHECK(cascade.value("c", "min-width") == "3px");
    CHECK(cascade.value("c", "min-height") == "8px");
}

TEST_CASE("cascade uses the last @property rule in the last layer, where its media matches") {
    const auto rule = [](std::string_view value) {
        return "@property --p { syntax: \"*\"; inherits: true; initial-value: " +
               std::string(value) + " }";
    };
    const std::string use = " div { width: var(--p, 9px) }";
    const auto width = [&use](const std::string& sheet) { return value_at(sheet + use, 200, 200); };
    CHECK(width(rule("1px") + rule("2px")) == "2px");
    CHECK(width("@layer a, b; @layer b {" + rule("1px") + "} @layer a {" + rule("2px") + "}") ==
          "1px");
    CHECK(width(rule("1px") + "@layer a {" + rule("2px") + "}") == "1px");
    CHECK(width("@media (min-width: 100px) {" + rule("1px") + "}") == "1px");
    CHECK(width("@media (min-width: 300px) {" + rule("1px") + "}") == "9px");
    CHECK(width("@supports (width: 1px) {" + rule("1px") + "}") == "1px");

    // The rules of all style sheets count, and each name has its own rule.
    std::string many;
    for (int number = 0; number < 40; ++number) {
        many += "@property --n" + std::to_string(number) +
                " { syntax: \"*\"; inherits: false; initial-value: " + std::to_string(number) +
                "px }";
    }
    const std::string last = R"(@property --n3 { syntax: "*"; inherits: false; initial-value: 50px }
        div { min-width: var(--n39) })";
    const Cascade cascade(R"-(<div id="a" style="width: var(--n17); height: var(--n3)"></div>)-",
                          {many, last});
    CHECK(cascade.value("a", "width") == "17px");
    CHECK(cascade.value("a", "height") == "50px");
    CHECK(cascade.value("a", "min-width") == "39px");
}

TEST_CASE("cascade gives a warning for an @property rule that is not valid") {
    const Cascade cascade(
        R"(<div id="a"></div><section><p id="b"></p></section>)",
        {
            "@property --a { syntax: \"*\"; initial-value: 1px }\n"
            "@property --b { inherits: false; initial-value: 1px }\n"
            "@property --c { syntax: \"<length>\"; inherits: false }\n"
            "@property --d { syntax: *; inherits: maybe; initial-value: 1px }\n"
            "@property --e { syntax: \"*\"; inherits: false; initial-value: var(--x) }\n"
            "@property --f { syntax: \"*\"; inherits: false; initial-value: inherit }\n"
            "@property --g { syntax: \"*\"; inherits: false; initial-value: 1px !important }\n"
            "@property h { syntax: \"*\"; inherits: false; initial-value: 1px }\n"
            "@property --i --j { syntax: \"*\"; inherits: false; initial-value: 1px }\n"
            "@property --k; @property -- { syntax: \"*\"; inherits: false }\n"
            "@property --l { x y; syntax: \"*\"; inherits: false; initial-value: }\n"
            "@property --m { syntax: \"<length>\"; inherits: false; initial-value: }\n"
            "@property --a { syntax: \"*\"; inherits: false; initial-value: 2px }\n"
            "@property --a { }\n"
            "div { width: var(--a); --r: var(--b,b) var(--c,c) var(--d,d) var(--e,e)\n"
            "  var(--f,f) var(--g,g) var(--h,h) var(--i,i) var(--k,k) [var(--l,l)]\n"
            "  var(--m,m) }\n"
            "section { --c: 3px; --e: 4px }",
        });

    CHECK(cascade.value("a", "width") == "2px");
    // A rule that is not valid does not change how the property inherits.
    CHECK(cascade.value("b", "--c") == "3px");
    CHECK(cascade.value("b", "--e") == "4px");
    CHECK(cascade.value("a", "--r") == "b c d e f g h i k [] m");
    const std::string needs =
        " the @property rule needs syntax, inherits and, when its syntax is not '*', "
        "initial-value: it has no effect\n";
    CHECK(cascade.diagnostics() ==
          "warning a.css 1:1" + needs + "warning a.css 2:1" + needs + "warning a.css 3:1" + needs +
              "warning a.css 4:25 the value '*' of the @property descriptor 'syntax' is not "
              "valid\n"
              "warning a.css 4:38 the value 'maybe' of the @property descriptor 'inherits' is not "
              "valid\n"
              "warning a.css 4:1" +
              needs +
              "warning a.css 5:62 the value 'var(--x)' of the @property descriptor 'initial-value' "
              "is not valid\n"
              "warning a.css 6:62 the value 'inherit' of the @property descriptor 'initial-value' "
              "is not valid\n"
              "warning a.css 7:62 the value '1px !important' of the @property descriptor "
              "'initial-value' is not valid\n"
              "warning a.css 8:1 the @property rule needs one name that starts with '--': it has "
              "no effect\n"
              "warning a.css 9:1 the @property rule needs one name that starts with '--': it has "
              "no effect\n"
              "warning a.css 10:1 the @property rule has no block: it has no effect\n"
              "warning a.css 10:16 the @property rule needs one name that starts with '--': it has "
              "no effect\n"
              "warning a.css 11:17 expected a descriptor such as 'inherits: false'\n"
              "warning a.css 12:1" +
              needs + "warning a.css 14:1" + needs);
}

TEST_CASE("cascade keeps the layers and the start values of @property when it computes again") {
    Cascade cascade(R"(<div id="a"><p id="b"></p></div>)",
                    {
                        "@property --own { syntax: '*'; inherits: false; initial-value: 1px }\n"
                        "@property --all { syntax: '*'; inherits: true; initial-value: 2px }\n"
                        "@layer low, high;"
                        "@layer high { div:hover { --own: 5px; --all: 6px } }"
                        "@layer low { div#a { --own: 3px; --all: 4px } }"
                        "div, p { width: var(--own); height: var(--all) }",
                    });
    CHECK(cascade.value("a", "width") == "3px");
    CHECK(cascade.value("b", "width") == "1px");
    CHECK(cascade.value("b", "height") == "4px");

    cascade.set_state("a", rakit::ui::element_state_hover);
    (void)cascade.recompute({"a"});
    CHECK(cascade.value("a", "width") == "5px");
    CHECK(cascade.value("b", "width") == "1px");
    CHECK(cascade.value("b", "height") == "6px");

    cascade.set_state("a", 0);
    (void)cascade.recompute({"a"});
    CHECK(cascade.value("a", "width") == "3px");
    CHECK(cascade.value("b", "width") == "1px");
    CHECK(cascade.value("b", "height") == "4px");
}

TEST_CASE("cascade keeps the rule after an at-rule with no block") {
    const Cascade cascade(R"(<div id="a"></div>)",
                          {"@font-face; div { width: 1px } @property --x; div { height: 2px }"});
    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "2px");
}

TEST_CASE("cascade reads a start value of 0 as a length when the syntax has a length first") {
    // A minifier writes 0px as 0, and calc() does not add a number to a length.
    const Cascade cascade(
        R"(<div id="a"></div>)",
        {
            "@property --l { syntax: '<length>'; inherits: false; initial-value: 0 }"
            "@property --m { syntax: 'auto | <length-percentage>'; inherits: true;"
            " initial-value: -0.0 }"
            "@property --n { syntax: '<number> | <length>'; inherits: false; initial-value: 0 }"
            "@property --s { syntax: '*'; inherits: false; initial-value: 0 }"
            "div { width: calc(20px + var(--l)); height: calc(3px + var(--m)) }",
        });
    CHECK(cascade.value("a", "width") == "20px");
    CHECK(cascade.value("a", "height") == "3px");
    CHECK(cascade.value("a", "--l") == "0px");
    CHECK(cascade.value("a", "--n") == "0");
    CHECK(cascade.value("a", "--s") == "0");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade gives false for an @supports declaration with no parentheses or a relative "
          "selector") {
    CHECK(supports("width: 1px ") ==
          "nowarning a.css 1:11 the part 'width: 1px' of the @supports condition is not valid: it "
          "is false\n");
    CHECK(supports("selector(> a)") == "no");
    CHECK(supports("selector(& > a)") == "yes");
}

TEST_CASE("cascade matches rules in many levels of rules in a short time") {
    // With no memory of the results, a match tries each way to choose one
    // ancestor for each level: with 12 levels, this took more than 30 s.
    std::string html;
    for (int depth = 0; depth < 40; ++depth) {
        html += depth == 20 ? "<div class=\"found\">" : "<div>";
    }
    html += "<p id=\"a\"></p>";
    for (int depth = 0; depth < 40; ++depth) {
        html += "</div>";
    }
    std::string sheet;
    for (const std::string_view name : {".missing", ".found"}) {
        sheet += std::string(name) + "{ p { height: 2px }";
        for (int level = 0; level < 12; ++level) {
            sheet += "div{";
        }
        sheet += "p { width: " + std::string(name == ".found" ? "1px" : "9px") + " }";
        sheet += std::string(13, '}');
    }
    const Cascade cascade(html, {sheet});
    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("a", "height") == "2px");
}

TEST_CASE("cascade shares a long selector list between the declarations around nested rules") {
    // Each part of the declarations is a rule with the full list. With one
    // entry for each rule and selector, this took 2 GB.
    std::string sheet = "p";
    for (int count = 0; count < 9000; ++count) {
        sheet += ",p";
    }
    sheet += ", #a { width: 9px;";
    for (int count = 0; count < 9000; ++count) {
        sheet += "top:0;b{}";
    }
    sheet += " width: 1px } p { width: 2px }";
    const Cascade cascade(R"(<p id="a"></p><p id="b"></p>)", {sheet});
    // Each element has the specificity of its best selector.
    CHECK(cascade.value("a", "width") == "1px");
    CHECK(cascade.value("b", "width") == "2px");
    CHECK(cascade.value("a", "top") == "0px");
}

TEST_CASE("cascade keeps the tested states of the selectors in a nested rule") {
    Cascade cascade(R"(<div id="a"><div id="b"><p id="c"></p></div></div>)",
                    {"div:hover { div { p { width: 1px } } } p { width: 2px }"});
    CHECK(cascade.value("c", "width") == "2px");
    CHECK(cascade.tested("a") == rakit::ui::element_state_hover);
    cascade.set_state("a", rakit::ui::element_state_hover);
    (void)cascade.recompute({"a"});
    CHECK(cascade.value("c", "width") == "1px");
}

TEST_CASE("cascade keeps apart the results of many nested rules for one element") {
    // The table of results has fewer places than this sheet has rules.
    constexpr int rules = 1000;
    std::string sheet;
    for (int number = 0; number < rules; ++number) {
        const std::string name = std::to_string(number);
        sheet += "[n='";
        sheet += name;
        sheet += "'] { div { > p { --v";
        sheet += name;
        sheet += ": 1 } } }";
    }
    const Cascade cascade(R"(<div n="500"><div><p id="a"></p></div></div>)", {sheet});
    int matched = 0;
    for (int number = 0; number < rules; ++number) {
        matched += cascade.value("a", "--v" + std::to_string(number)) == "1" ? 1 : 0;
    }
    CHECK(matched == 1);
    CHECK(cascade.value("a", "--v500") == "1");
}

TEST_CASE("cascade keeps apart the results of nested rules of two style sheets") {
    const Cascade cascade(
        R"(<div n="1"><div><p id="a"></p></div></div>)",
        {"[n='1'] { div { p { width: 1px } } }", "[n='2'] { div { p { width: 2px } } }"});
    CHECK(cascade.value("a", "width") == "1px");
}

TEST_CASE("cascade reads the columns and rows of a grid with each kind of size") {
    const Cascade cascade(
        R"(<div id="a"></div><div id="b"></div><div id="c"></div><div id="d"></div>)",
        {
            "#a { display: grid; grid-template-columns: 10px 20% 1.5FR auto MIN-content "
            "max-content;"
            " grid-template-rows: minmax(1em, 1fr) fit-content(50%) calc(1px + 2px);"
            " grid-auto-columns: 1fr 20px; grid-auto-rows: minmax(auto, 30px) }\n"
            "#b { grid-template-columns: 5px repeat(2, 1fr minmax(0, 2fr)) repeat(3, 7px);"
            " grid-template-rows: repeat(1000, 1px) }\n"
            "#c { grid-template: 1fr 10px / repeat(2, auto) }\n"
            "#d { grid-template: 1fr / 2fr; grid-template: none; grid-auto-rows: 1px;"
            " grid-auto-rows: auto }",
        });

    CHECK(cascade.value("a", "display") == "grid");
    CHECK(cascade.value("a", "grid-template-columns") ==
          "10px 20% 1.5fr auto min-content max-content");
    CHECK(cascade.value("a", "grid-template-rows") == "minmax(16px, 1fr) fit-content(50%) 3px");
    CHECK(cascade.value("a", "grid-auto-columns") == "1fr 20px");
    CHECK(cascade.value("a", "grid-auto-rows") == "minmax(auto, 30px)");
    CHECK(cascade.value("b", "grid-template-columns") ==
          "5px repeat(2, 1fr minmax(0px, 2fr)) repeat(3, 7px)");
    CHECK(cascade.value("b", "grid-template-rows") == "repeat(1000, 1px)");
    CHECK(cascade.value("b", "grid-auto-rows") == "auto");
    CHECK(cascade.value("c", "grid-template-rows") == "1fr 10px");
    CHECK(cascade.value("c", "grid-template-columns") == "repeat(2, auto)");
    CHECK(cascade.value("d", "grid-template-rows") == "none");
    CHECK(cascade.value("d", "grid-template-columns") == "none");
    CHECK(cascade.value("d", "grid-auto-rows") == "auto");
    CHECK(cascade.diagnostics().empty());
}

TEST_CASE("cascade reads auto-fill, auto-fit, grid-auto-flow and inline-grid") {
    const Cascade cascade(
        R"(<body><div id="a"><i id="c"></i></div><div id="b"></div></body>)",
        {
            "#a { display: inline-grid; grid-auto-flow: dense column;"
            " grid-template-columns: repeat(AUTO-FILL, minmax(1em, 1fr) 20%);"
            " grid-template-rows: 10px repeat(auto-fit, minmax(auto, 5px)) repeat(2, 1px) }\n"
            "#b { grid-auto-flow: column; grid-auto-flow: row column; grid-auto-flow: none;"
            " grid-auto-flow: dense dense }\n"
            "#c { display: inline-grid; grid-auto-flow: inherit }",
        });

    CHECK(cascade.value("a", "display") == "inline-grid");
    CHECK(cascade.value("a", "grid-auto-flow") == "column dense");
    CHECK(cascade.value("a", "grid-template-columns") ==
          "repeat(auto-fill, minmax(16px, 1fr) 20%)");
    CHECK(cascade.value("a", "grid-template-rows") ==
          "10px repeat(auto-fit, minmax(auto, 5px)) repeat(2, 1px)");
    CHECK(cascade.value("b", "grid-auto-flow") == "column");
    // An item of a grid is not inline.
    CHECK(cascade.value("c", "display") == "grid");
    CHECK(cascade.value("c", "grid-auto-flow") == "column dense");
    for (const auto& [value, computed] : {
             std::pair("row", "row"),
             std::pair("dense", "dense"),
             std::pair("row dense", "dense"),
             std::pair("Dense Row", "dense"),
         }) {
        CHECK(Cascade(R"(<div id="a"></div>)",
                      {"#a { grid-auto-flow: column; grid-auto-flow: " + std::string(value) + " }"})
                  .value("a", "grid-auto-flow") == computed);
    }
    CHECK(supports("(display: inline-grid)") == "yes");
    CHECK(supports("(grid-template-columns: repeat(auto-fit, minmax(0, 1fr)))") == "yes");
    CHECK(supports("(grid-auto-columns: repeat(auto-fill, 1px))") == "no");
}

TEST_CASE("cascade keeps the columns of a grid when a later value is not valid") {
    for (const std::string_view value : {
             "0fr -1fr",
             "minmax(1fr, 10px)",
             "minmax(10px)",
             "fit-content(auto)",
             "fit-content(1px, 2px)",
             "repeat(0, 1px)",
             "repeat(2)",
             "repeat(2, )",
             "repeat(2, repeat(2, 1px))",
             "repeat(auto-fill, 1fr)",
             "repeat(auto-fill, auto)",
             "repeat(auto-fit, 10px max-content)",
             "repeat(auto-fit, fit-content(10px))",
             "repeat(auto-fill, minmax(auto, 1fr))",
             "repeat(auto-fill, 10px) 1fr",
             "auto repeat(auto-fit, 10px)",
             "repeat(auto-fill, 10px) repeat(auto-fit, 10px)",
             "repeat(auto-fill)",
             "repeat(auto, 10px)",
             "repeat(auto-fill, 10px) repeat(1000, 1px)",
             "repeat(1001, 1px)",
             "repeat(500, 1px 1px) 1px",
             "none 1px",
             "[a] 1px",
             "subgrid",
             "-1px",
             "10",
             "fit-content",
         }) {
        const Cascade cascade(R"(<div id="a"></div>)",
                              {
                                  "#a { grid-template-columns: 3px; grid-template-columns: " +
                                      std::string(value) + " }",
                              });
        CHECK(cascade.value("a", "grid-template-columns") == "3px");
        CHECK(!cascade.diagnostics().empty());
    }
    // The lists for automatic columns have no repeat() and no none.
    const Cascade cascade(R"(<div id="a"></div>)",
                          {
                              "#a { grid-auto-rows: 3px; grid-auto-rows: repeat(2, 1px);"
                              " grid-auto-rows: none; grid-template: 1px; grid-template: 1px / }",
                          });
    CHECK(cascade.value("a", "grid-auto-rows") == "3px");
    CHECK(cascade.value("a", "grid-template-rows") == "none");
}

TEST_CASE("cascade reads the lines of a grid item, and a missing side is auto") {
    const Cascade cascade(
        R"(<div id="a"></div><div id="b"></div><div id="c"></div><div id="d"></div>)",
        {
            "#a { grid-row: 2 / span 3; grid-column: -1 }\n"
            "#b { grid-area: 1 / 2 / 3 / 1000 }\n"
            "#c { grid-area: 2 span / auto; grid-column-end: -1000 }\n"
            "#d { grid-row-start: calc(1 + 2); grid-row-end: SPAN calc(0 - 4); grid-column: 4;"
            " grid-column: 1 / 2 / 3; grid-row: 0; grid-row: 1001; grid-row: span -1;"
            " grid-row: span 1001; grid-row: 1.5; grid-row: a; grid-row: 1 /; grid-row: span }",
        });

    CHECK(cascade.value("a", "grid-row-start") == "2");
    CHECK(cascade.value("a", "grid-row-end") == "span 3");
    CHECK(cascade.value("a", "grid-column-start") == "-1");
    CHECK(cascade.value("a", "grid-column-end") == "auto");
    CHECK(cascade.value("b", "grid-row-start") == "1");
    CHECK(cascade.value("b", "grid-column-start") == "2");
    CHECK(cascade.value("b", "grid-row-end") == "3");
    CHECK(cascade.value("b", "grid-column-end") == "1000");
    CHECK(cascade.value("c", "grid-row-start") == "span 2");
    CHECK(cascade.value("c", "grid-column-start") == "auto");
    CHECK(cascade.value("c", "grid-column-end") == "-1000");
    CHECK(cascade.value("d", "grid-row-start") == "3");
    CHECK(cascade.value("d", "grid-row-end") == "span 1");
    CHECK(cascade.value("d", "grid-column-start") == "4");
}

TEST_CASE("cascade reads the place properties and the old names of the gaps") {
    const Cascade cascade(
        R"(<div id="a"></div><div id="b"></div><div id="c"></div>)",
        {
            "#a { place-items: center; place-self: start end; place-content: space-between;"
            " grid-gap: 1px 2px }\n"
            "#b { place-items: end stretch; justify-self: left; place-content: center start;"
            " grid-row-gap: 3px; grid-column-gap: 4px }\n"
            "#c { place-items: space-between; place-self: center center center }",
        });

    CHECK(cascade.value("a", "align-items") == "center");
    CHECK(cascade.value("a", "justify-items") == "center");
    CHECK(cascade.value("a", "align-self") == "start");
    CHECK(cascade.value("a", "justify-self") == "end");
    CHECK(cascade.value("a", "align-content") == "space-between");
    CHECK(cascade.value("a", "justify-content") == "space-between");
    CHECK(cascade.value("a", "row-gap") == "1px");
    CHECK(cascade.value("a", "column-gap") == "2px");
    CHECK(cascade.value("b", "align-items") == "end");
    CHECK(cascade.value("b", "justify-items") == "stretch");
    CHECK(cascade.value("b", "justify-self") == "left");
    CHECK(cascade.value("b", "align-content") == "center");
    CHECK(cascade.value("b", "justify-content") == "start");
    CHECK(cascade.value("b", "row-gap") == "3px");
    CHECK(cascade.value("b", "column-gap") == "4px");
    CHECK(cascade.value("c", "justify-items") == "normal");
    CHECK(cascade.value("c", "align-self") == "auto");
}

TEST_CASE("cascade makes the inline children of a grid blocks") {
    const Cascade cascade(R"(<div id="a"><span id="b"></span><i id="c"></i></div>)",
                          {"#a { display: grid } #c { display: inline-flex }"});

    CHECK(cascade.value("b", "display") == "block");
    CHECK(cascade.value("c", "display") == "flex");
}
