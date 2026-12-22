// Tests with the CSS files of popular frameworks (tests/frameworks): pages
// that use many features that the library does not have. The library must load
// them, skip what it does not know, and give a warning with a place for it.
#include "browser_boxes.hpp"
#include "draw_list_text.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

using rakit::test::matches_golden;
using rakit::test::read_browser_file;
using rakit::test::read_source_file;
using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

// The framework files, and the CSS file with a rule of the test at its end.
struct Framework {
    std::string_view folder;
    std::string_view sheet;
};

constexpr std::array frameworks = {
    Framework{.folder = "tailwind", .sheet = "tailwind.css"},
    // The pages load tailwind.css: this one gives them the minified file.
    Framework{.folder = "tailwind", .sheet = "tailwind.min.css"},
    Framework{.folder = "bootstrap", .sheet = "bootstrap.css"},
    Framework{.folder = "bulma", .sheet = "bulma.css"},
    Framework{.folder = "pico", .sheet = "pico.css"},
};

constexpr std::array<std::string_view, 3> pages = {"menu", "settings", "inventory"};

// The last rule of each framework file in this test. It applies only when the
// parser comes to the end of the file after all the rules that it skips.
constexpr std::string_view last_rule = "\nbody { z-index: 1234; }\n";

// Adds a page and all its files to the files of `host`. Gives the path of
// the page in the host.
std::string add_page(TestHost& host, const Framework& framework, std::string_view page) {
    const std::string folder = "tests/frameworks/" + std::string(framework.folder) + "/";
    const std::string path = folder + std::string(page) + ".html";
    host.files.add(path, read_source_file(path));

    std::string sheet = read_source_file(folder + std::string(framework.sheet));
    CHECK(!sheet.empty());
    sheet += last_rule;
    host.files.add(folder + std::string(framework.folder) + ".css", sheet);
    if (framework.folder != "tailwind") {
        host.files.add(folder + "game.css", read_source_file(folder + "game.css"));
    }

    // The library gives the host the path of each file as it is in the page.
    host.files.add(folder + "../fonts.css", read_source_file("tests/frameworks/fonts.css"));
    for (const char* font : {"NotoSans-Regular.ttf", "NotoSans-Bold.ttf"}) {
        host.files.add(folder + "../../browser/fonts/" + font,
                       read_browser_file(std::string("fonts/") + font));
    }
    return path;
}

// Counts of the diagnostics of one page, by their kind.
struct Counts {
    int errors = 0;
    // Diagnostics with no line or no column, without the ones of images.
    int no_place = 0;
    int selectors = 0;
    // Rules with a pseudo-element: the other selectors of the rule apply.
    int pseudo_elements = 0;
    int at_rules = 0;
    int media_features = 0;
    int properties = 0;
    // Elements and attributes that the library does not know.
    int html = 0;
    int images = 0;
    int others = 0;
};

// True when `text` starts with "FILE:LINE:COLUMN " and both numbers are 1 or
// more.
bool has_place(std::string_view text) {
    const std::string_view place = text.substr(0, text.find(' '));
    const std::size_t column = place.rfind(':');
    if (column == std::string_view::npos || column == 0) {
        return false;
    }
    const std::size_t line = place.rfind(':', column - 1);
    if (line == std::string_view::npos || line == 0) {
        return false;
    }
    const auto is_number = [](std::string_view digits) {
        return !digits.empty() && digits.front() != '0' &&
               std::ranges::all_of(digits,
                                   [](unsigned char digit) { return std::isdigit(digit) != 0; });
    };
    return is_number(place.substr(line + 1, column - line - 1)) &&
           is_number(place.substr(column + 1));
}

// Counts the diagnostics in the text of a DiagnosticsRecorder. A message can
// have a new line in it, from a selector: only a line that starts with a
// severity is a new diagnostic.
Counts count_diagnostics(std::string_view text) {
    Counts counts;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size() - 1);
        const std::string_view line = text.substr(0, end);
        text.remove_prefix(end + 1);
        const bool error = line.starts_with("error ");
        if (!error && !line.starts_with("warning ")) {
            continue;
        }
        const std::string_view rest = line.substr(line.find(' ') + 1);
        const std::string_view message = rest.substr(std::min(rest.find(' '), rest.size() - 1) + 1);
        counts.errors += error ? 1 : 0;
        // An image loads when an element uses it, so its warning has only the
        // file.
        if (message.starts_with("the image ")) {
            ++counts.images;
            continue;
        }
        counts.no_place += has_place(rest) ? 0 : 1;
        if (message.starts_with("the selector ")) {
            ++counts.selectors;
        } else if (message.starts_with("the pseudo-element ")) {
            ++counts.pseudo_elements;
        } else if (message.starts_with("the at-rule ")) {
            ++counts.at_rules;
        } else if (message.starts_with("the media feature ")) {
            ++counts.media_features;
        } else if (message.starts_with("the property ")) {
            ++counts.properties;
        } else if (message.starts_with("unknown ")) {
            ++counts.html;
        } else {
            ++counts.others;
        }
    }
    return counts;
}

std::string computed_style(rkui_context* context, rkui_element element, std::string_view property) {
    std::array<char, 64> buffer{};
    std::size_t length = 0;
    if (rkui_element_get_computed_style(context, element, property.data(), property.size(),
                                        buffer.data(), buffer.size(), &length) != RKUI_OK ||
        length > buffer.size()) {
        return "";
    }
    return {buffer.data(), length};
}

// The box, the shadow and the colors of each element of a page, one line for
// each element.
std::string page_look(const Framework& framework, std::string_view page) {
    TestHost host;
    const std::string path = add_page(host, framework, page);
    const TestContext context(host);
    CHECK(context.ok());
    rkui_document document = 0;
    CHECK(rkui_document_load(context.get(), path.data(), path.size(), &document) == RKUI_OK);
    CHECK(rkui_update(context.get(), 0.0F) == RKUI_OK);
    std::array<rkui_element, 256> elements{};
    std::size_t count = 0;
    CHECK(rkui_document_query_selector_all(context.get(), document, "body *", 6, elements.data(),
                                           elements.size(), &count) == RKUI_OK);
    CHECK(count > 0);
    std::string text;
    for (const rkui_element element : std::span(elements).first(std::min(count, elements.size()))) {
        rkui_element_layout layout{};
        layout.struct_size = sizeof(layout);
        CHECK(rkui_element_get_layout(context.get(), element, &layout) == RKUI_OK);
        const rkui_rect& box = layout.border_box;
        text += std::to_string(box.x) + " " + std::to_string(box.y) + " " +
                std::to_string(box.width) + " " + std::to_string(box.height) + " ";
        for (const std::string_view property : {"box-shadow", "color", "background-color"}) {
            text += computed_style(context.get(), element, property) + " ";
        }
        text += '\n';
    }
    return text;
}

// Loads and draws a page, checks its warnings, and gives its row of the
// golden file.
std::string check_page(const Framework& framework, std::string_view page) {
    TestHost host;
    const std::string path = add_page(host, framework, page);
    const TestContext context(host);
    CHECK(context.ok());
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(viewport);
    viewport.width = 1280.0F;
    viewport.height = 720.0F;
    CHECK(rkui_set_viewport(context.get(), &viewport) == RKUI_OK);
    rkui_document document = 0;
    CHECK(rkui_document_load(context.get(), path.data(), path.size(), &document) == RKUI_OK);
    CHECK(rkui_update(context.get(), 0.0F) == RKUI_OK);
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(draw_list);
    CHECK(rkui_render(context.get(), &draw_list) == RKUI_OK);
    CHECK(draw_list.command_count > 0);

    rkui_element body = 0;
    CHECK(rkui_document_query_selector(context.get(), document, "body", 4, &body) == RKUI_OK);
    CHECK(computed_style(context.get(), body, "z-index") == "1234");

    const Counts counts = count_diagnostics(host.diagnostics.text());
    CHECK(counts.errors == 0);
    CHECK(counts.no_place == 0);
    std::string row = std::string(framework.sheet) + " " + std::string(page);
    for (const int count : {
             counts.selectors,
             counts.pseudo_elements,
             counts.at_rules,
             counts.media_features,
             counts.properties,
             counts.html,
             counts.images,
             counts.others,
         }) {
        row += " | " + std::to_string(count);
    }
    return row + "\n";
}

} // namespace

TEST_CASE("the minified file of Tailwind gives the pages the same look as the normal one") {
    for (const std::string_view page : pages) {
        CHECK(page_look(frameworks[0], page) == page_look(frameworks[1], page));
    }
}

TEST_CASE("the pages of CSS frameworks load, and each skipped rule gives a warning with a place") {
    std::string table = "page | selectors | pseudo-elements | at-rules | media features | "
                        "properties | HTML | images | others\n";
    for (const Framework& framework : frameworks) {
        for (const std::string_view page : pages) {
            table += check_page(framework, page);
        }
    }
    CHECK(matches_golden("framework_warnings", table));
}
