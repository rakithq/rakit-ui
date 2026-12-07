// Unit tests of the HTML parser module: text in, DOM tree and diagnostics out.
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/html_parser.hpp"
#include "rakit_test.hpp"
#include "test_host.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <expected>
#include <span>
#include <string>
#include <string_view>

using rakit::ui::Diagnostic;
using rakit::ui::DiagnosticSink;
using rakit::ui::Dom;
using rakit::ui::Error;
using rakit::ui::HostAllocator;
using rakit::ui::Node;
using rakit::ui::NodeIndex;
using rakit::ui::NodeKind;
using rakit::ui::Severity;

namespace {

// The result of a parse as text, so that a test can compare it with a
// literal. Each node is on its own line, indented two spaces for each level.
// An element shows its name and attributes, text shows in quotes.
struct ParseResult {
    bool ok = false;
    Error error = Error::invalid_argument;
    std::string tree;
    std::string diagnostics;
};

void append_escaped(std::string& out, std::string_view text) {
    for (const char character : text) {
        if (character == '\n') {
            out += "\\n";
        } else if (character == '"' || character == '\\') {
            out += '\\';
            out += character;
        } else {
            out += character;
        }
    }
}

// Appends a node and its subtree.
// NOLINTNEXTLINE(misc-no-recursion): the trees of the tests are a few levels deep.
void append_node(std::string& out, const Dom& dom, NodeIndex index, int depth) {
    const Node& node = dom.nodes()[index];
    out.append(static_cast<std::size_t>(depth) * 2, ' ');
    if (node.kind == NodeKind::element) {
        out += node.name_or_text;
        for (const rakit::ui::Attribute& attribute : dom.attributes(node)) {
            out += ' ';
            out += attribute.name;
            out += "=\"";
            append_escaped(out, attribute.value);
            out += '"';
        }
    } else {
        out += '"';
        append_escaped(out, node.name_or_text);
        out += '"';
    }
    out += '\n';
    for (NodeIndex child = node.first_child; child != rakit::ui::no_node;
         child = dom.nodes()[child].next_sibling) {
        append_node(out, dom, child, depth + 1);
    }
}

void record_diagnostic(void* user_data, const Diagnostic& diagnostic) noexcept {
    auto* out = static_cast<std::string*>(user_data);
    std::array<char, 32> position{};
    std::snprintf(position.data(), position.size(), " %u:%u ", diagnostic.position.line,
                  diagnostic.position.column);
    *out += diagnostic.severity == Severity::error ? "error" : "warning";
    *out += position.data();
    *out += diagnostic.message;
    *out += '\n';
}

ParseResult parse(std::string_view source) {
    rakit::test::CountingAllocator counting;
    ParseResult result;
    {
        const HostAllocator allocator(counting.interface());
        const DiagnosticSink sink(&record_diagnostic, &result.diagnostics);
        const std::expected<Dom, Error> dom = rakit::ui::parse_html(source, allocator, sink);
        result.ok = dom.has_value();
        if (dom) {
            for (NodeIndex index = 0; index < dom->nodes().size(); ++index) {
                if (dom->nodes()[index].parent == rakit::ui::no_node) {
                    append_node(result.tree, *dom, index, 0);
                }
            }
        } else {
            result.error = dom.error();
        }
    }
    CHECK(counting.live_allocations() == 0);
    CHECK(counting.errors() == 0);
    return result;
}

} // namespace

TEST_CASE("html parser makes an element from a start tag and an end tag") {
    const ParseResult result = parse("<div></div>");
    CHECK(result.ok);
    CHECK(result.tree == "div\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser puts child elements in their parent in source order") {
    const ParseResult result = parse("<div><span></span><p></p></div><ul></ul>");
    CHECK(result.ok);
    CHECK(result.tree == "div\n"
                         "  span\n"
                         "  p\n"
                         "ul\n");
}

TEST_CASE("html parser keeps text, white space included, as text nodes") {
    const ParseResult result = parse("<p>Hi there</p>\n<span>x</span>");
    CHECK(result.ok);
    CHECK(result.tree == "p\n"
                         "  \"Hi there\"\n"
                         "\"\\n\"\n"
                         "span\n"
                         "  \"x\"\n");
}

TEST_CASE("html parser reads quoted, unquoted and empty attributes") {
    const ParseResult result =
        parse("<button ID=\"main\" class='a b'\n  disabled data-x=5 title=\"\"></button>");
    CHECK(result.ok);
    CHECK(result.tree ==
          "button id=\"main\" class=\"a b\" disabled=\"\" data-x=\"5\" title=\"\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser gives an error at the start of a tag that the file does not close") {
    const ParseResult result = parse("<p></p>\n  <div class=\"a\"");
    CHECK(!result.ok);
    CHECK(result.error == Error::parse);
    CHECK(result.diagnostics == "error 2:3 the tag 'div' has no '>'\n");
}

TEST_CASE("html parser gives an error for an end tag that does not match the open element") {
    const ParseResult result = parse("<div>\n<span></div>");
    CHECK(!result.ok);
    CHECK(result.error == Error::parse);
    CHECK(result.diagnostics == "error 2:7 expected '</span>', but found '</div>'\n");
}

TEST_CASE("html parser gives an error for an end tag with no open element") {
    const ParseResult result = parse("<p></p></p>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:8 found '</p>', but no element is open\n");
}

TEST_CASE("html parser gives an error at the start tag of an element that the file does not end") {
    const ParseResult result = parse("<div>\n  <p>text</p>\n  <ul>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 3:3 the element 'ul' has no end tag\n"
                                "error 1:1 the element 'div' has no end tag\n");
}

TEST_CASE("html parser closes a void element at once, with or without a slash") {
    const ParseResult result =
        parse(R"(<div><img src="a.png"><input type="checkbox"/><br/>x</div>)");
    CHECK(result.ok);
    CHECK(result.tree == "div\n"
                         "  img src=\"a.png\"\n"
                         "  input type=\"checkbox\"\n"
                         "  br\n"
                         "  \"x\"\n");
}

TEST_CASE("html parser gives an error for a slash at the end of a start tag that is not void") {
    const ParseResult result = parse("<p>\n <div class=a />\n</p>");
    CHECK(!result.ok);
    CHECK(result.diagnostics ==
          "error 2:15 the element 'div' is not void, so it cannot end with '/>'\n"
          "error 3:1 expected '</div>', but found '</p>'\n");
}

TEST_CASE("html parser gives an error for the end tag of a void element") {
    const ParseResult result = parse("<div><img></img></div>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:11 the element 'img' is void, so it has no end tag\n");
}

TEST_CASE("html parser gives an error for a character that cannot start an attribute") {
    const ParseResult result = parse("<div \"x\"></div>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:6 unexpected character '\"' in the tag 'div'\n");
}

TEST_CASE("html parser gives an error for an attribute value with no closing quote") {
    const ParseResult result = parse("<div id=\"a></div>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:9 the attribute value has no closing '\"'\n");
}

TEST_CASE("html parser gives an error for a script element, because scripts are not supported") {
    const ParseResult result = parse("<div>\n    <script>run()</script>\n</div>");
    CHECK(!result.ok);
    CHECK(result.error == Error::parse);
    CHECK(result.diagnostics == "error 2:5 the element 'script' is not supported: Rakit UI runs no "
                                "scripts\n");
}

TEST_CASE("html parser skips a doctype and comments") {
    const ParseResult result =
        parse("<!doctype HTML><!-- start --><div><!-- a <p> in a comment --></div>");
    CHECK(result.ok);
    CHECK(result.tree == "div\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser gives an error for a comment that the file does not close") {
    const ParseResult result = parse("<div></div>\n<!-- note");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 2:1 the comment has no '-->'\n");
}

TEST_CASE("html parser gives an error for markup with '<!' that is not a comment or doctype") {
    const ParseResult result = parse("<![CDATA[x]]>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:1 unknown markup: only '<!--' and '<!DOCTYPE html>' can "
                                "start with '<!'\n");
}

TEST_CASE("html parser gives an error for a '<' that does not start a tag") {
    const ParseResult result = parse("<p>1 < 2</p>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:6 a '<' that does not start a tag must be written as "
                                "'&lt;'\n");
}

TEST_CASE("html parser changes character references in text and attribute values") {
    const ParseResult result =
        parse("<p title=\"a &amp; b\">&lt;x&gt; &quot;&apos; &#65;&#x42;&#X1F600; &nbsp;|</p>");
    CHECK(result.ok);
    CHECK(result.tree == "p title=\"a & b\"\n"
                         "  \"<x> \\\"' AB\xF0\x9F\x98\x80 \xC2\xA0|\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser keeps an unknown character reference as text and gives a warning") {
    const ParseResult result = parse("<p>a &copy; b &#xD800; c & d</p>");
    CHECK(result.ok);
    CHECK(result.tree == "p\n"
                         "  \"a &copy; b &#xD800; c & d\"\n");
    CHECK(result.diagnostics == "warning 1:6 unknown character reference '&copy;'\n"
                                "warning 1:15 unknown character reference '&#xD800;'\n");
}

TEST_CASE("html parser gives a warning for an unknown element and keeps it") {
    const ParseResult result = parse("<div>\n  <blink>x</blink></div>");
    CHECK(result.ok);
    CHECK(result.tree == "div\n"
                         "  \"\\n  \"\n"
                         "  blink\n"
                         "    \"x\"\n");
    CHECK(result.diagnostics == "warning 2:3 unknown element 'blink'\n");
}

TEST_CASE("html parser gives a warning for an unknown attribute and keeps it") {
    const ParseResult result = parse("<div data-model=\"menu\" onclick=\"go()\"></div>");
    CHECK(result.ok);
    CHECK(result.tree == "div data-model=\"menu\" onclick=\"go()\"\n");
    CHECK(result.diagnostics == "warning 1:24 unknown attribute 'onclick'\n");
}

TEST_CASE("html parser keeps the first of two attributes with the same name and gives a warning") {
    const ParseResult result = parse("<div id=a ID=b></div>");
    CHECK(result.ok);
    CHECK(result.tree == "div id=\"a\"\n");
    CHECK(result.diagnostics == "warning 1:11 the attribute 'id' is already set; the first value "
                                "is used\n");
}

TEST_CASE("html parser gives out_of_memory and keeps no memory when the host has no memory") {
    // A document with many nodes and attributes, so that each array grows.
    std::string source;
    for (int i = 0; i < 20; ++i) {
        source += R"(<div id="a" class="b"><span>text</span></div>)";
    }
    std::size_t failures = 0;
    for (std::size_t allowed = 0; allowed < 16; ++allowed) {
        rakit::test::CountingAllocator counting;
        counting.fail_after(allowed);
        std::string diagnostics;
        {
            const HostAllocator allocator(counting.interface());
            const DiagnosticSink sink(&record_diagnostic, &diagnostics);
            const std::expected<Dom, Error> dom = rakit::ui::parse_html(source, allocator, sink);
            if (!dom) {
                CHECK(dom.error() == Error::out_of_memory);
                ++failures;
            }
        }
        CHECK(counting.live_allocations() == 0);
        CHECK(counting.errors() == 0);
        CHECK(diagnostics.empty());
    }
    // The parse needs more than a few allocations, so the first ones fail.
    CHECK(failures >= 4);
}

TEST_CASE("html parser gives the place of the first character of each attribute value") {
    rakit::test::CountingAllocator counting;
    std::string diagnostics;
    const HostAllocator allocator(counting.interface());
    const DiagnosticSink sink(&record_diagnostic, &diagnostics);
    const std::expected<Dom, Error> dom =
        rakit::ui::parse_html("<div id=\"a\" class=b\n title='c'></div>", allocator, sink);
    REQUIRE(dom);
    const std::span<const rakit::ui::Attribute> attributes = dom->attributes(dom->nodes()[0]);
    REQUIRE(attributes.size() == 3);
    CHECK(attributes[0].value_position.line == 1);
    CHECK(attributes[0].value_position.column == 10);
    CHECK(attributes[1].value_position.line == 1);
    CHECK(attributes[1].value_position.column == 19);
    CHECK(attributes[2].value_position.line == 2);
    CHECK(attributes[2].value_position.column == 9);
}

TEST_CASE("html parser changes the first code point of the 4-byte UTF-8 form") {
    const ParseResult result = parse("<p>&#x10000;</p>");
    CHECK(result.ok);
    CHECK(result.tree == "p\n"
                         "  \"\xF0\x90\x80\x80\"\n");
}

TEST_CASE("html parser gives a warning for a number above the last code point") {
    const ParseResult result = parse("<p>&#x10FFFF;&#x110000;</p>");
    CHECK(result.ok);
    CHECK(result.tree == "p\n"
                         "  \"\xF4\x8F\xBF\xBF&#x110000;\"\n");
    CHECK(result.diagnostics == "warning 1:14 unknown character reference '&#x110000;'\n");
}

TEST_CASE("html parser keeps '&;' as text with no warning") {
    const ParseResult result = parse("<p>a &; b</p>");
    CHECK(result.ok);
    CHECK(result.tree == "p\n"
                         "  \"a &; b\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser gives an error for bytes that are not UTF-8") {
    const ParseResult result = parse("<p>caf\xC3\xA9</p>\n<p>bad \xFF byte</p>");
    CHECK(!result.ok);
    CHECK(result.error == Error::parse);
    CHECK(result.diagnostics == "error 2:8 the file is not valid UTF-8\n");
}

TEST_CASE("html parser gives an error for an overlong or surrogate UTF-8 form") {
    CHECK(parse("<p>\xC0\xAF</p>").diagnostics == "error 1:4 the file is not valid UTF-8\n");
    CHECK(parse("<p>\xE0\x80\xAF</p>").diagnostics == "error 1:4 the file is not valid UTF-8\n");
    CHECK(parse("<p>\xED\xA0\x80</p>").diagnostics == "error 1:4 the file is not valid UTF-8\n");
    CHECK(parse("<p>\xE2\x82</p>").diagnostics == "error 1:4 the file is not valid UTF-8\n");
    CHECK(parse("<p>\xF4\x90\x80\x80</p>").diagnostics ==
          "error 1:4 the file is not valid UTF-8\n");
}

TEST_CASE("html parser shows a control character in a message as its code point") {
    const ParseResult result = parse(std::string("<div \0x></div>", 14));
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:6 unexpected character 'U+0000' in the tag 'div'\n");
}

TEST_CASE("html parser gives an error for a UTF-8 form that the end of the file cuts") {
    const ParseResult result = parse("<p>a</p>\xE2\x82");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:9 the file is not valid UTF-8\n");
}

TEST_CASE("html parser shows a C1 control character in a message as its code point") {
    const ParseResult result = parse("<div \xC2\x85></div>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:6 unexpected character 'U+0085' in the tag 'div'\n");
}

TEST_CASE("html parser skips a '<' that does not start a tag and finds the next error") {
    const ParseResult result = parse("<p>1 < 2</p>\n<p>3 <= 4</p>");
    CHECK(!result.ok);
    CHECK(result.error == Error::parse);
    CHECK(result.diagnostics == "error 1:6 a '<' that does not start a tag must be written as "
                                "'&lt;'\n"
                                "error 2:6 a '<' that does not start a tag must be written as "
                                "'&lt;'\n");
}

TEST_CASE("html parser keeps an element that is not void open after '/>', as a browser does") {
    const ParseResult result = parse("<div/>x</div><p/></p>");
    CHECK(!result.ok);
    CHECK(result.diagnostics ==
          "error 1:5 the element 'div' is not void, so it cannot end with '/>'\n"
          "error 1:16 the element 'p' is not void, so it cannot end with '/>'\n");
}

TEST_CASE("html parser closes the elements in an element that an end tag further up closes") {
    const ParseResult result = parse("<div><p><span>x</div><p>y</ul></p>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:16 expected '</span>', but found '</div>'\n"
                                "error 1:26 expected '</p>', but found '</ul>'\n");
}

TEST_CASE("html parser skips an end tag with no open element and finds the next error") {
    const ParseResult result = parse("</p>\n<div></div></span>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:1 found '</p>', but no element is open\n"
                                "error 2:12 found '</span>', but no element is open\n");
}

TEST_CASE("html parser skips the end tag of a void element and finds the next error") {
    const ParseResult result = parse("<div><img></img><br></br></div>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:11 the element 'img' is void, so it has no end tag\n"
                                "error 1:21 the element 'br' is void, so it has no end tag\n");
}

TEST_CASE("html parser ends an end tag at the next '>', with an error for the text before it") {
    const ParseResult result = parse("<div></div x>\n<p></p");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:12 unexpected character 'x' in the end tag '</div'\n"
                                "error 2:4 the end tag '</p' has no '>'\n");
}

TEST_CASE("html parser stops at an end tag that the file does not end, with one error") {
    const ParseResult result = parse("<div><p>x</div");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:10 the end tag '</div' has no '>'\n");
}

TEST_CASE("html parser skips unknown '<!' markup to the next '>' and finds the next error") {
    const ParseResult result = parse("<![CDATA[x]]><div></div><!x>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:1 unknown markup: only '<!--' and '<!DOCTYPE html>' can "
                                "start with '<!'\n"
                                "error 1:25 unknown markup: only '<!--' and '<!DOCTYPE html>' can "
                                "start with '<!'\n");
}

TEST_CASE("html parser skips a script element to its end tag and finds the next error") {
    const ParseResult result =
        parse("<script>a < b</script>\n<div>\n<SCRIPT>x</Script ></div>\n<span>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:1 the element 'script' is not supported: Rakit UI runs no "
                                "scripts\n"
                                "error 3:1 the element 'script' is not supported: Rakit UI runs no "
                                "scripts\n"
                                "error 4:1 the element 'span' has no end tag\n");
}

TEST_CASE("html parser gives one error for a script element that the file does not end") {
    const ParseResult result = parse("<div>\n<script>a </scrip");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 2:1 the element 'script' is not supported: Rakit UI runs no "
                                "scripts\n");
}

TEST_CASE("html parser skips a character that cannot start an attribute and finds the next error") {
    const ParseResult result = parse("<div \"id></div><p %></p>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:6 unexpected character '\"' in the tag 'div'\n"
                                "error 1:19 unexpected character '%' in the tag 'p'\n");
}

TEST_CASE("html parser gives an error for each element that the file does not end") {
    const ParseResult result = parse("<div>\n  <p>\n    <span>x");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 3:5 the element 'span' has no end tag\n"
                                "error 2:3 the element 'p' has no end tag\n"
                                "error 1:1 the element 'div' has no end tag\n");
}

TEST_CASE("html parser stops after 20 errors with one more error that tells so") {
    std::string source;
    std::string expected;
    for (int line = 1; line <= 25; ++line) {
        source += "<\n";
        if (line <= 20) {
            expected += "error " + std::to_string(line) +
                        ":1 a '<' that does not start a tag must be written as '&lt;'\n";
        }
    }
    expected += "error 21:1 too many errors; the parse stops\n";
    // After it stops, the parse gives no more warnings.
    source += "<blink></blink>";
    const ParseResult result = parse(source);
    CHECK(!result.ok);
    CHECK(result.error == Error::parse);
    CHECK(result.diagnostics == expected);
}

TEST_CASE("html parser gives all of 20 errors with no error that tells that it stops") {
    std::string source;
    for (int line = 1; line <= 19; ++line) {
        source += "<\n";
    }
    source += "<p>";
    const ParseResult result = parse(source);
    CHECK(!result.ok);
    CHECK(result.diagnostics.ends_with(
        "error 19:1 a '<' that does not start a tag must be written as '&lt;'\n"
        "error 20:1 the element 'p' has no end tag\n"));
}

TEST_CASE("html parser counts an error at the end of the file in the limit of 20 errors") {
    std::string source;
    for (int line = 1; line <= 20; ++line) {
        source += "<\n";
    }
    source += "<!-- note";
    const ParseResult result = parse(source);
    CHECK(!result.ok);
    CHECK(result.diagnostics.ends_with(
        "error 20:1 a '<' that does not start a tag must be written as '&lt;'\n"
        "error 21:1 too many errors; the parse stops\n"));
}

TEST_CASE("html parser finds the end tag of a script after other end tags in the script") {
    const ParseResult result = parse("<div><script>a</b></script></div>\n<span>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:6 the element 'script' is not supported: Rakit UI runs no "
                                "scripts\n"
                                "error 2:1 the element 'span' has no end tag\n");
}

TEST_CASE("html parser ignores the markup in an end tag with no '>', as a browser does") {
    const ParseResult result = parse("<div>\n</div\n<p>x</p>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 3:1 unexpected character '<' in the end tag '</div'\n"
                                "error 3:5 found '</p>', but no element is open\n");
}

TEST_CASE("html parser ignores the markup in unknown '<!' markup, up to the next '>'") {
    const ParseResult result = parse("<!x <p>\n<div></div>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:1 unknown markup: only '<!--' and '<!DOCTYPE html>' can "
                                "start with '<!'\n");
}

TEST_CASE("html parser gives no warning after it stops, also in the same tag") {
    std::string source;
    for (int line = 1; line <= 20; ++line) {
        source += "<\n";
    }
    source += "<div % foo=1></div>";
    const ParseResult result = parse(source);
    CHECK(!result.ok);
    CHECK(result.diagnostics.ends_with("error 21:6 too many errors; the parse stops\n"));
}

TEST_CASE("html parser gives the parse error, not out_of_memory, when the host has no memory "
          "after an error") {
    std::string source = "<\n";
    for (int i = 0; i < 20; ++i) {
        source += R"(<div id="a" class="b"><span>text</span></div>)";
    }
    std::size_t memory_failures_after_error = 0;
    for (std::size_t allowed = 0; allowed < 16; ++allowed) {
        rakit::test::CountingAllocator counting;
        counting.fail_after(allowed);
        std::string diagnostics;
        {
            const HostAllocator allocator(counting.interface());
            const DiagnosticSink sink(&record_diagnostic, &diagnostics);
            const std::expected<Dom, Error> dom = rakit::ui::parse_html(source, allocator, sink);
            REQUIRE(!dom);
            if (!diagnostics.empty()) {
                CHECK(dom.error() == Error::parse);
                if (counting.total_allocations() == allowed) {
                    ++memory_failures_after_error;
                }
            }
        }
        CHECK(counting.live_allocations() == 0);
    }
    CHECK(memory_failures_after_error >= 4);
}

TEST_CASE("html parser skips an attribute with a bad character in its name, with one error") {
    const ParseResult result =
        parse("<div \xF0\x9F\x98\x80=\"x y\" id=a></div>\n<button @click = \"go now\"></button>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:6 unexpected character '\xF0\x9F\x98\x80' in the tag "
                                "'div'\n"
                                "error 2:9 unexpected character '@' in the tag 'button'\n");
}

TEST_CASE("html parser gives the error for '/>' at the '/>', so that errors stay in source order") {
    const ParseResult result = parse("<div %/></div>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:6 unexpected character '%' in the tag 'div'\n"
                                "error 1:7 the element 'div' is not void, so it cannot end with "
                                "'/>'\n");
}

TEST_CASE("html parser skips an end tag with no name to the next '>', with one error") {
    const ParseResult result = parse("<p>a</ p></p>\n</>\n</ <p>x</p>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:5 '</' must be followed by the name of an element\n"
                                "error 2:1 '</' must be followed by the name of an element\n"
                                "error 3:1 '</' must be followed by the name of an element\n"
                                "error 3:8 found '</p>', but no element is open\n");
}

TEST_CASE("html parser ends a script only at an end tag with the name 'script'") {
    const ParseResult result = parse("<script>a</scripts>b</script/>\n<span>");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:1 the element 'script' is not supported: Rakit UI runs no "
                                "scripts\n"
                                "error 2:1 the element 'span' has no end tag\n");
}

TEST_CASE("html parser ends a script at '</script' at the end of the file") {
    const ParseResult result = parse("<div><script>x</script");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:6 the element 'script' is not supported: Rakit UI runs no "
                                "scripts\n"
                                "error 1:1 the element 'div' has no end tag\n");
}

TEST_CASE(
    "html parser gives one error for the value of a bad attribute that the file does not end") {
    const ParseResult result = parse("<div @a=\"x");
    CHECK(!result.ok);
    CHECK(result.diagnostics == "error 1:6 unexpected character '@' in the tag 'div'\n"
                                "error 1:9 the attribute value has no closing '\"'\n");
}

TEST_CASE("html parser reads no more of the file after it stops") {
    std::string stopped_source;
    for (int line = 1; line <= 21; ++line) {
        stopped_source += "<\n";
    }
    std::string longer_source = stopped_source;
    for (int i = 0; i < 200; ++i) {
        longer_source += "<div>x</div>";
    }
    const auto allocations = [](std::string_view source) {
        rakit::test::CountingAllocator counting;
        std::string diagnostics;
        const HostAllocator allocator(counting.interface());
        const DiagnosticSink sink(&record_diagnostic, &diagnostics);
        CHECK(!rakit::ui::parse_html(source, allocator, sink));
        return counting.total_allocations();
    };
    // The tree of the 200 elements would need more memory.
    CHECK(allocations(longer_source) == allocations(stopped_source));
}

TEST_CASE("html parser expands a custom tag to the content of its template") {
    const ParseResult result =
        parse("<template id=\"menu-item\"><span>Play</span></template><menu-item></menu-item>");
    CHECK(result.ok);
    CHECK(result.tree == "menu-item\n"
                         "  span\n"
                         "    \"Play\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser puts the content of a use in the slot of its template") {
    const ParseResult result = parse("<template id=\"menu-item\"><b><slot></slot></b></template>"
                                     "<menu-item>Play <i>now</i></menu-item>");
    CHECK(result.ok);
    CHECK(result.tree == "menu-item\n"
                         "  b\n"
                         "    \"Play \"\n"
                         "    i\n"
                         "      \"now\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser shows the content of a slot when the use has no content") {
    const ParseResult result =
        parse("<template id=\"menu-item\"><slot>Empty</slot></template>"
              "<menu-item></menu-item><menu-item>\n  </menu-item><menu-item>Full</menu-item>");
    CHECK(result.ok);
    CHECK(result.tree == "menu-item\n"
                         "  \"Empty\"\n"
                         "menu-item\n"
                         "  \"Empty\"\n"
                         "menu-item\n"
                         "  \"Full\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser puts each child with a slot attribute in the slot with that name") {
    const ParseResult result =
        parse("<template id=\"setting-row\"><p><slot name=\"label\">No label</slot></p>"
              "<div><slot></slot></div></template>"
              "<setting-row><input><span slot=\"label\">Volume</span></setting-row>");
    CHECK(result.ok);
    CHECK(result.tree == "setting-row\n"
                         "  p\n"
                         "    span slot=\"label\"\n"
                         "      \"Volume\"\n"
                         "  div\n"
                         "    input\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser gives the content to the first slot with a name; the next one shows its "
          "own content") {
    const ParseResult result =
        parse("<template id=\"two-slots\"><slot></slot>|<slot>Again</slot></template>"
              "<two-slots>Full</two-slots>");
    CHECK(result.ok);
    CHECK(result.tree == "two-slots\n"
                         "  \"Full\"\n"
                         "  \"|\"\n"
                         "  \"Again\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser gives a warning for a slot outside a template and keeps its content") {
    const ParseResult result = parse("<div>\n<slot><b>x</b></slot></div>");
    CHECK(result.ok);
    CHECK(result.tree == "div\n"
                         "  \"\\n\"\n"
                         "  b\n"
                         "    \"x\"\n");
    CHECK(result.diagnostics == "warning 2:1 a slot is used only in a template: its content "
                                "shows in its place\n");
}

TEST_CASE("html parser gives a warning for a custom tag with no template and keeps it") {
    const ParseResult result = parse("<div>\n  <menu-item>Play</menu-item></div>");
    CHECK(result.ok);
    CHECK(result.tree == "div\n"
                         "  \"\\n  \"\n"
                         "  menu-item\n"
                         "    \"Play\"\n");
    CHECK(result.diagnostics == "warning 2:3 no template has the id 'menu-item', so the custom "
                                "tag shows as a plain element\n");
}

TEST_CASE("html parser gives a warning for a template with no id") {
    const ParseResult result = parse("<div></div>\n<template><b>x</b></template>");
    CHECK(result.ok);
    CHECK(result.tree == "div\n"
                         "\"\\n\"\n");
    CHECK(result.diagnostics == "warning 2:1 the template has no id, so no custom tag can use "
                                "it\n");
}

TEST_CASE("html parser gives a warning for a template whose id cannot be the name of a custom "
          "tag") {
    // Tag names are in lower case, so a capital letter makes the id useless.
    // A colon or a space is not in a custom tag name.
    const ParseResult result = parse("<template id=\"menu\"></template>\n"
                                     "<template id=\"Menu-Item\"></template>\n"
                                     "<template id=\"1-item\"></template>\n"
                                     "<template id=\"menu-Item\"></template>\n"
                                     "<template id=\"menu:item-a\"></template>\n"
                                     "<template id=\"menu item-a\"></template>");
    CHECK(result.ok);
    std::string expected;
    for (const std::string_view start : {
             "1:1 the template id 'menu'",
             "2:1 the template id 'Menu-Item'",
             "3:1 the template id '1-item'",
             "4:1 the template id 'menu-Item'",
             "5:1 the template id 'menu:item-a'",
             "6:1 the template id 'menu item-a'",
         }) {
        expected += "warning ";
        expected += start;
        expected += " is not a custom tag name: it must start with a lower case letter, have a "
                    "hyphen, and have only lower case letters, digits, '-', '.' and '_'\n";
    }
    CHECK(result.diagnostics == expected);
}

TEST_CASE("html parser uses the first of two templates with the same id and gives a warning") {
    const ParseResult result = parse("<template id=\"menu-item\">first</template>\n"
                                     "<template id=\"menu-item\">second</template>"
                                     "<menu-item></menu-item>");
    CHECK(result.ok);
    CHECK(result.tree == "\"\\n\"\n"
                         "menu-item\n"
                         "  \"first\"\n");
    CHECK(result.diagnostics == "warning 2:1 a template with the id 'menu-item' is already set; "
                                "the first one is used\n");
}

TEST_CASE("html parser gives a warning for a template in a template, and does not use it") {
    const ParseResult result = parse("<template id=\"outer-item\">\n"
                                     "  <template id=\"inner-item\">x</template>y</template>"
                                     "<outer-item></outer-item><inner-item></inner-item>");
    CHECK(result.ok);
    CHECK(result.tree == "outer-item\n"
                         "  \"\\n  \"\n"
                         "  \"y\"\n"
                         "inner-item\n");
    CHECK(result.diagnostics == "warning 2:3 a template in a template is not used\n"
                                "warning 2:78 no template has the id 'inner-item', so the custom "
                                "tag shows as a plain element\n");
}

TEST_CASE("html parser gives a warning for a template that uses itself, and keeps the inner use "
          "plain") {
    const ParseResult result =
        parse("<template id=\"tree-item\">a<tree-item>b</tree-item></template>\n"
              "<template id=\"ping-item\"><pong-item></pong-item></template>\n"
              "<template id=\"pong-item\"><ping-item></ping-item></template>\n"
              "<tree-item></tree-item><ping-item></ping-item>");
    CHECK(result.ok);
    CHECK(result.tree == "\"\\n\"\n"
                         "\"\\n\"\n"
                         "\"\\n\"\n"
                         "tree-item\n"
                         "  \"a\"\n"
                         "  tree-item\n"
                         "    \"b\"\n"
                         "ping-item\n"
                         "  pong-item\n"
                         "    ping-item\n");
    CHECK(result.diagnostics == "warning 1:27 the template 'tree-item' uses itself, so this use "
                                "shows as a plain element\n"
                                "warning 3:26 the template 'ping-item' uses itself, so this use "
                                "shows as a plain element\n");
}

TEST_CASE("html parser expands templates 32 levels deep, and keeps a deeper use plain") {
    // level-0 uses level-1, which uses level-2, and so on.
    std::string source;
    for (int level = 0; level < 40; ++level) {
        source += "<template id=\"level-" + std::to_string(level) + "\"><level-" +
                  std::to_string(level + 1) + "></level-" + std::to_string(level + 1) +
                  "></template>";
    }
    source += "\n<level-0></level-0>";
    const ParseResult result = parse(source);
    CHECK(result.ok);
    std::string expected = "\"\\n\"\n";
    for (int level = 0; level <= 32; ++level) {
        expected.append(static_cast<std::size_t>(level) * 2, ' ');
        expected += "level-" + std::to_string(level) + "\n";
    }
    CHECK(result.tree == expected);
    const std::string column = std::to_string(source.find("<level-32>") + 1);
    CHECK(result.diagnostics == "warning 1:" + column +
                                    " templates nest more than 32 levels deep, so this use shows "
                                    "as a plain element\n");
}

TEST_CASE("html parser stops the expansion when its copies reach 256 KiB, with one warning") {
    // Each level uses the next one two times: 2 to the power 25 nodes. Later
    // steps, such as the layout of text, take long for so many nodes, so the
    // limit is low.
    std::string source;
    for (int level = 0; level < 24; ++level) {
        const std::string next = "two-" + std::to_string(level + 1);
        source.append("<template id=\"two-").append(std::to_string(level)).append("\">");
        for (int use = 0; use < 2; ++use) {
            source.append("<").append(next).append("></").append(next).append(">");
        }
        source += "</template>";
    }
    source += "<template id=\"two-24\"></template><two-0></two-0>";
    rakit::test::CountingAllocator counting;
    std::string diagnostics;
    {
        const HostAllocator allocator(counting.interface());
        const DiagnosticSink sink(&record_diagnostic, &diagnostics);
        const std::expected<Dom, Error> dom = rakit::ui::parse_html(source, allocator, sink);
        REQUIRE(dom);
        // Each copy counts 16 bytes and its name: about 12000 copies.
        CHECK(dom->nodes().size() > 10000);
        CHECK(dom->nodes().size() < 15000);
    }
    CHECK(counting.live_allocations() == 0);
    CHECK(diagnostics.starts_with("warning 1:"));
    CHECK(diagnostics.ends_with(" the copies of the templates take more than 262144 bytes: "
                                "the rest do not show\n"));
    CHECK(std::ranges::count(diagnostics, '\n') == 1);
}

TEST_CASE("html parser uses a template that comes after its first use") {
    const ParseResult result =
        parse("<menu-item></menu-item><template id=\"menu-item\">Play</template>");
    CHECK(result.ok);
    CHECK(result.tree == "menu-item\n"
                         "  \"Play\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser drops the content of a use that no slot takes") {
    const ParseResult result =
        parse("<template id=\"menu-item\"><slot name=\"label\"></slot></template>"
              "<menu-item>loose<b slot=\"icon\">*</b><i slot=\"label\">Play</i></menu-item>"
              "<template id=\"empty-item\">x</template><empty-item><b>y</b></empty-item>");
    CHECK(result.ok);
    CHECK(result.tree == "menu-item\n"
                         "  i slot=\"label\"\n"
                         "    \"Play\"\n"
                         "empty-item\n"
                         "  \"x\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser expands custom tags in templates and in the content of uses") {
    // The slot of menu-panel goes on into the slot of menu-frame, and the
    // content of the use holds a custom tag too.
    const ParseResult result =
        parse("<template id=\"menu-frame\"><div><slot>no items</slot></div></template>"
              "<template id=\"menu-panel\"><menu-frame><slot></slot></menu-frame></template>"
              "<template id=\"menu-item\"><b><slot></slot></b></template>"
              "<menu-panel><menu-item>Play</menu-item></menu-panel><menu-panel></menu-panel>");
    CHECK(result.ok);
    CHECK(result.tree == "menu-panel\n"
                         "  menu-frame\n"
                         "    div\n"
                         "      menu-item\n"
                         "        b\n"
                         "          \"Play\"\n"
                         "menu-panel\n"
                         "  menu-frame\n"
                         "    div\n"
                         "      \"no items\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser keeps the attributes of a custom tag on the host element") {
    const ParseResult result =
        parse("<template id=\"menu-item\">\n<b class=\"label\"></b></template>"
              "<menu-item class=\"wide\" data-on-click=\"play()\"></menu-item>");
    CHECK(result.ok);
    CHECK(result.tree == "menu-item class=\"wide\" data-on-click=\"play()\"\n"
                         "  \"\\n\"\n"
                         "  b class=\"label\"\n");
}

TEST_CASE("html parser gives out_of_memory and keeps no memory when the host has no memory for "
          "the expansion of templates") {
    const std::string_view source =
        "<template id=\"menu-item\"><b><slot name=\"label\"></slot><slot></slot></b></template>"
        "<template id=\"menu-list\"><menu-item><i slot=\"label\">x</i></menu-item></template>"
        "<menu-list></menu-list><menu-item>Play</menu-item><menu-list></menu-list>";
    std::size_t failures = 0;
    bool done = false;
    for (std::size_t allowed = 0; allowed < 64 && !done; ++allowed) {
        rakit::test::CountingAllocator counting;
        counting.fail_after(allowed);
        std::string diagnostics;
        {
            const HostAllocator allocator(counting.interface());
            const DiagnosticSink sink(&record_diagnostic, &diagnostics);
            const std::expected<Dom, Error> dom = rakit::ui::parse_html(source, allocator, sink);
            if (dom) {
                done = true;
                CHECK(dom->nodes().size() == 13);
            } else {
                CHECK(dom.error() == Error::out_of_memory);
                ++failures;
            }
        }
        CHECK(counting.live_allocations() == 0);
        CHECK(counting.errors() == 0);
        CHECK(diagnostics.empty());
    }
    CHECK(done);
    // The parse needs some allocations, and the expansion more.
    CHECK(failures >= 10);
}

TEST_CASE("html parser gives a warning for a link in a template, and leaves it out of each use") {
    const ParseResult result =
        parse("<template id=\"menu-item\">\n<link rel=\"stylesheet\" href=\"item.css\">x</template>"
              "<menu-item></menu-item><menu-item></menu-item>");
    CHECK(result.ok);
    CHECK(result.tree == "menu-item\n"
                         "  \"\\n\"\n"
                         "  \"x\"\n"
                         "menu-item\n"
                         "  \"\\n\"\n"
                         "  \"x\"\n");
    CHECK(result.diagnostics == "warning 2:1 a link in a template is not used: put it in the "
                                "head of the document\n");
}

TEST_CASE("html parser shows the own content of a slot that a template passes on empty") {
    const ParseResult result =
        parse("<template id=\"menu-frame\"><div><slot>No items</slot></div></template>"
              "<template id=\"menu-panel\"><menu-frame><slot>Empty panel</slot></menu-frame>"
              "</template><menu-panel></menu-panel>");
    CHECK(result.ok);
    CHECK(result.tree == "menu-panel\n"
                         "  menu-frame\n"
                         "    div\n"
                         "      \"Empty panel\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser looks into at most 256 passed-on slots for content, and then counts them "
          "as content") {
    // Each level passes on two slots, so a full check would look into 1022
    // slots. Without the limit, level 9 would show "deep".
    std::string source;
    for (int level = 0; level < 9; ++level) {
        const std::string next = "lvl-" + std::to_string(level + 1);
        source.append("<template id=\"lvl-").append(std::to_string(level)).append("\"><");
        source.append(next).append("><slot></slot><slot></slot></").append(next);
        source += "></template>";
    }
    source += "<template id=\"lvl-9\"><slot>deep</slot></template><lvl-0></lvl-0>";
    const ParseResult result = parse(source);
    CHECK(result.ok);
    std::string expected;
    for (int level = 0; level <= 9; ++level) {
        expected.append(static_cast<std::size_t>(level) * 2, ' ');
        expected += "lvl-" + std::to_string(level) + "\n";
    }
    CHECK(result.tree == expected);
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser uses a template whose id has a digit, a dot or an underscore") {
    const ParseResult result = parse("<template id=\"menu.item-2\">a</template>"
                                     "<template id=\"menu_item-b\">b</template>"
                                     "<menu.item-2></menu.item-2><menu_item-b></menu_item-b>");
    CHECK(result.ok);
    CHECK(result.tree == "menu.item-2\n"
                         "  \"a\"\n"
                         "menu_item-b\n"
                         "  \"b\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser shows the own content of a slot when the use has content only for other "
          "slots") {
    const ParseResult result =
        parse("<template id=\"menu-item\"><slot name=\"icon\">*</slot><slot>No label</slot>"
              "</template><menu-item><b slot=\"icon\">!</b></menu-item>");
    CHECK(result.ok);
    CHECK(result.tree == "menu-item\n"
                         "  b slot=\"icon\"\n"
                         "    \"!\"\n"
                         "  \"No label\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser counts an empty element as content of a slot, also in a template") {
    const ParseResult result =
        parse("<template id=\"inner-item\"><slot>fallback</slot></template>"
              "<template id=\"outer-item\"><inner-item><b></b></inner-item></template>"
              "<outer-item></outer-item>");
    CHECK(result.ok);
    CHECK(result.tree == "outer-item\n"
                         "  inner-item\n"
                         "    b\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser shows the own content of a slot that gets a passed-on slot after an "
          "earlier slot took the content") {
    const ParseResult result =
        parse("<template id=\"in-item\">{<slot>inner</slot>}</template>"
              "<template id=\"two-item\"><slot name=\"n\"></slot><slot></slot>"
              "<in-item><slot></slot><slot name=\"n\"></slot></in-item></template>"
              "<two-item>Z<b slot=\"n\">N</b></two-item>");
    CHECK(result.ok);
    CHECK(result.tree == "two-item\n"
                         "  b slot=\"n\"\n"
                         "    \"N\"\n"
                         "  \"Z\"\n"
                         "  in-item\n"
                         "    \"{\"\n"
                         "    \"inner\"\n"
                         "    \"}\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser stops the checks for slot content after 4194304 steps, with one warning") {
    // Each of the 8500 slots of a-x (half of them named q) looks into the
    // 125 slots (with one slot in each) that b-x or c-x passes on to it,
    // which show nothing: 250 steps for each slot of each use, more than
    // 4194304 in all. After the limit, the checks of the two slot names stop
    // at two places, but the warning comes once.
    std::string source = "<template id=\"a-x\">";
    for (int slot = 0; slot < 4250; ++slot) {
        source += "<slot></slot><slot name=\"q\"></slot>";
    }
    source += "</template>";
    for (const std::string_view outer : {"b-x", "c-x"}) {
        source.append("<template id=\"").append(outer).append("\"><a-x>");
        for (const std::string_view target : {"", " slot=\"q\""}) {
            for (int slot = 0; slot < 125; ++slot) {
                const std::string number = std::to_string(slot);
                source.append("<slot name=\"n").append(number).append("\"").append(target);
                source.append("><slot name=\"m").append(number).append("\"></slot></slot>");
            }
        }
        source += "</a-x></template>";
    }
    source += "<b-x></b-x><c-x></c-x>";
    const ParseResult result = parse(source);
    CHECK(result.ok);
    CHECK(result.diagnostics.ends_with(" the slots of the templates need too many steps to check "
                                       "for content: the rest count as content\n"));
    CHECK(std::ranges::count(result.diagnostics, '\n') == 1);
}

TEST_CASE("html parser checks many slots of a use with many children in a short time") {
    // Each of the 2000 slots of in-x looks only at the children that go to
    // it, so the checks do not reach their limit, and each slot shows its own
    // content.
    std::string source = "<template id=\"in-x\">";
    for (int slot = 0; slot < 2000; ++slot) {
        source.append("<slot name=\"s").append(std::to_string(slot)).append("\">f</slot>");
    }
    source += "</template><template id=\"w-x\"><in-x>";
    for (int child = 0; child < 2000; ++child) {
        source.append("<i slot=\"z").append(std::to_string(child)).append("\"></i>");
    }
    source += "</in-x></template><w-x></w-x><w-x></w-x>";
    const ParseResult result = parse(source);
    CHECK(result.ok);
    CHECK(std::ranges::count(result.tree, 'f') == 4000);
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser gives no warning for the slot attribute of a slot that a template passes "
          "on") {
    const ParseResult result =
        parse("<template id=\"card-x\"><b><slot name=\"head\">no head</slot></b></template>"
              "<template id=\"panel-x\"><card-x><slot name=\"title\" slot=\"head\">no title"
              "</slot></card-x></template><panel-x><i slot=\"title\">Title</i></panel-x>");
    CHECK(result.ok);
    CHECK(result.tree == "panel-x\n"
                         "  card-x\n"
                         "    b\n"
                         "      i slot=\"title\"\n"
                         "        \"Title\"\n");
    CHECK(result.diagnostics.empty());
}

TEST_CASE("html parser gives a warning in a template once, not once for each use") {
    const ParseResult result =
        parse("<template id=\"menu-item\"><no-such-item></no-such-item><menu-item></menu-item>"
              "</template><menu-item></menu-item><menu-item></menu-item><menu-item></menu-item>");
    CHECK(result.ok);
    CHECK(result.diagnostics == "warning 1:26 no template has the id 'no-such-item', so the "
                                "custom tag shows as a plain element\n"
                                "warning 1:55 the template 'menu-item' uses itself, so this use "
                                "shows as a plain element\n");
}

TEST_CASE("html parser gives a warning for an attribute of a slot other than its name") {
    const ParseResult result =
        parse("<template id=\"menu-item\"><slot name=\"a\" class=\"x\" data-if=\"on\">y</slot>"
              "</template><menu-item></menu-item><menu-item></menu-item>");
    CHECK(result.ok);
    CHECK(result.tree == "menu-item\n"
                         "  \"y\"\n"
                         "menu-item\n"
                         "  \"y\"\n");
    CHECK(result.diagnostics == "warning 1:26 the attribute 'class' of a slot does nothing: the "
                                "slot is not in the tree\n"
                                "warning 1:26 the attribute 'data-if' of a slot does nothing: the "
                                "slot is not in the tree\n");
}

TEST_CASE("html parser gives a warning for a template id that HTML keeps for other elements") {
    const ParseResult result =
        parse("<template id=\"font-face\"></template>\n"
              "<template id=\"missing-glyph\"></template><font-face></font-face>");
    CHECK(result.ok);
    CHECK(result.diagnostics ==
          "warning 2:41 unknown element 'font-face'\n"
          "warning 1:1 the template id 'font-face' is a name that HTML keeps for other elements\n"
          "warning 2:1 the template id 'missing-glyph' is a name that HTML keeps for other "
          "elements\n");
}

TEST_CASE("html parser gives each of many warnings in a template once") {
    // More warnings than the first table of the repeat filter holds.
    std::string source = "<template id=\"menu-item\">";
    for (int tag = 0; tag < 20; ++tag) {
        source.append("<no-item-").append(std::to_string(tag)).append(">");
        source.append("</no-item-").append(std::to_string(tag)).append(">");
    }
    source += "</template><menu-item></menu-item><menu-item></menu-item>";
    const ParseResult result = parse(source);
    CHECK(result.ok);
    CHECK(std::ranges::count(result.diagnostics, '\n') == 20);
}

TEST_CASE("html parser counts slots that a template passes on in the limit of the copies") {
    // Each use of b-x copies 1000 slots that show nothing and one element:
    // 100 uses copy more than 256 KiB, with few nodes.
    std::string source =
        R"(<template id="a-x"><slot></slot></template><template id="b-x"><a-x><i></i>)";
    for (int slot = 0; slot < 1000; ++slot) {
        source.append("<slot name=\"n").append(std::to_string(slot)).append("\"></slot>");
    }
    source += "</a-x></template>";
    for (int use = 0; use < 100; ++use) {
        source += "<b-x></b-x>";
    }
    const ParseResult result = parse(source);
    CHECK(result.ok);
    CHECK(result.diagnostics.ends_with(" the copies of the templates take more than 262144 "
                                       "bytes: the rest do not show\n"));
    CHECK(std::ranges::count(result.diagnostics, '\n') == 1);
}

TEST_CASE("html parser counts the attributes and the text of each copy in the limit of the "
          "copies") {
    // Each use copies 200 attributes: 1000 uses copy about 3 MiB in 2000
    // nodes.
    std::string source = "<template id=\"at-x\"><i";
    for (int attribute = 0; attribute < 200; ++attribute) {
        source.append(" data-a").append(std::to_string(attribute)).append("=\"x\"");
    }
    source += "></i></template>";
    for (int use = 0; use < 1000; ++use) {
        source += "<at-x></at-x>";
    }
    const ParseResult result = parse(source);
    CHECK(result.ok);
    CHECK(result.diagnostics.ends_with(" the copies of the templates take more than 262144 "
                                       "bytes: the rest do not show\n"));
}

TEST_CASE("html parser does not use a template or a link deeper in a template") {
    const ParseResult result = parse(
        "<template id=\"outer-item\"><div><template id=\"inner-item\">x</template>"
        "<link rel=\"stylesheet\" href=\"a.css\">y</div></template><outer-item></outer-item>");
    CHECK(result.ok);
    CHECK(result.tree == "outer-item\n"
                         "  div\n"
                         "    \"y\"\n");
    CHECK(result.diagnostics == "warning 1:32 a template in a template is not used\n"
                                "warning 1:70 a link in a template is not used: put it in the head "
                                "of the document\n");
}
