#include "browser_boxes.hpp"

#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace rakit::test {
namespace {

std::optional<std::string> read_file(const std::filesystem::path& path) {
    std::FILE* file = std::fopen(path.string().c_str(), "rb");
    if (file == nullptr) {
        return std::nullopt;
    }
    std::string text;
    std::array<char, 4096> block{};
    std::size_t count = 0;
    while ((count = std::fread(block.data(), 1, block.size(), file)) > 0) {
        text.append(block.data(), count);
    }
    std::fclose(file);
    return text;
}

std::string format_box(const rkui_element_layout& layout) {
    if (layout.has_box == 0) {
        return "none";
    }
    std::array<char, 128> text{};
    std::snprintf(text.data(), text.size(), "%g %g %g %g", static_cast<double>(layout.border_box.x),
                  static_cast<double>(layout.border_box.y),
                  static_cast<double>(layout.border_box.width),
                  static_cast<double>(layout.border_box.height));
    return text.data();
}

bool near(float actual, double expected, float tolerance) {
    return std::fabs(static_cast<double>(actual) - expected) <= static_cast<double>(tolerance);
}

// Adds the style sheets and the fonts of the fixtures to the files of a host.
void add_shared_files(const std::filesystem::path& folder, TestHost& host) {
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() == ".css") {
            host.files.add(entry.path().filename().string(), read_file(entry.path()).value_or(""));
        }
    }
    for (const auto& entry : std::filesystem::directory_iterator(folder / "fonts")) {
        if (entry.path().extension() == ".ttf") {
            host.files.add("fonts/" + entry.path().filename().string(),
                           read_file(entry.path()).value_or(""));
        }
    }
}

// A rectangle of Chrome, in CSS px.
struct Rect {
    double x;
    double y;
    double width;
    double height;
};

// Compares the box of one element with the box of Chrome: `first` is the
// first word after the id, and `lines` gives the rest. Gives a line for a
// difference, else an empty text.
std::string compare_box(rkui_context* context, rkui_document document,
                        const std::string& element_id, const std::string& first,
                        std::istringstream& lines, float tolerance) {
    std::array<double, 4> expected{};
    const bool has_box = first != "none";
    if (has_box) {
        expected[0] = std::stod(first);
        lines >> expected[1] >> expected[2] >> expected[3];
    }
    rkui_element element = 0;
    rkui_element_layout layout{};
    layout.struct_size = sizeof(rkui_element_layout);
    if (rkui_document_find_element_by_id(context, document, element_id.data(), element_id.size(),
                                         &element) != RKUI_OK ||
        rkui_element_get_layout(context, element, &layout) != RKUI_OK) {
        return element_id + ": not found\n";
    }
    const bool same = has_box ? layout.has_box == 1 &&
                                    near(layout.border_box.x, expected[0], tolerance) &&
                                    near(layout.border_box.y, expected[1], tolerance) &&
                                    near(layout.border_box.width, expected[2], tolerance) &&
                                    near(layout.border_box.height, expected[3], tolerance)
                              : layout.has_box == 0;
    if (same) {
        return {};
    }
    std::ostringstream line;
    line << element_id << ": " << format_box(layout) << ", Chrome: ";
    if (has_box) {
        line << expected[0] << ' ' << expected[1] << ' ' << expected[2] << ' ' << expected[3];
    } else {
        line << "none";
    }
    return line.str() + "\n";
}

// Checks that the center of each glyph quad of the draw list is in a
// rectangle of the text of Chrome, so that the library draws the glyphs
// where Chrome draws the text.
std::string compare_glyphs(rkui_context* context, const std::vector<Rect>& text) {
    if (text.empty()) {
        return {};
    }
    rkui_draw_list list{};
    list.struct_size = sizeof(list);
    if (rkui_render(context, &list) != RKUI_OK) {
        return "no draw list\n";
    }
    // A glyph can stand out of the text rectangle a little: a rectangle
    // has the line height of its font, and italic glyphs lean.
    constexpr double slack = 2.0;
    std::string differences;
    for (std::uint32_t command = 0; command < list.command_count; ++command) {
        const rkui_draw_command& draw = list.commands[command];
        if (draw.material != RKUI_MATERIAL_GLYPH) {
            continue;
        }
        for (std::uint32_t index = draw.index_offset; index < draw.index_offset + draw.index_count;
             index += 6) {
            const std::uint32_t first =
                list.index_size == 2 ? static_cast<const std::uint16_t*>(list.indices)[index]
                                     : static_cast<const std::uint32_t*>(list.indices)[index];
            const rkui_vertex& corner = list.vertices[draw.vertex_offset + first];
            const rkui_vertex& opposite = list.vertices[draw.vertex_offset + first + 2];
            const double center_x = static_cast<double>(corner.x + opposite.x) / 2.0;
            const double center_y = static_cast<double>(corner.y + opposite.y) / 2.0;
            bool inside = false;
            for (const Rect& rect : text) {
                inside = inside ||
                         (center_x >= rect.x - slack && center_x <= rect.x + rect.width + slack &&
                          center_y >= rect.y - slack && center_y <= rect.y + rect.height + slack);
            }
            if (!inside) {
                std::ostringstream line;
                line << "a glyph at " << center_x << ' ' << center_y
                     << " is not where Chrome draws text\n";
                differences += line.str();
            }
        }
    }
    return differences;
}

} // namespace

std::string read_browser_file(std::string_view path) {
    return read_file(std::filesystem::path(RAKIT_UI_BROWSER_DIR) / std::filesystem::path(path))
        .value_or("");
}

std::string compare_with_browser(std::string_view name, float tolerance) {
    const std::filesystem::path folder(RAKIT_UI_BROWSER_DIR);
    const std::optional<std::string> boxes = read_file(folder / (std::string(name) + ".boxes.txt"));
    const std::optional<std::string> html = read_file(folder / (std::string(name) + ".html"));
    if (!boxes || !html) {
        return "the fixture or its boxes file is missing\n";
    }
    TestHost host;
    host.files.add(std::string(name) + ".html", *html);
    add_shared_files(folder, host);
    const TestContext context(host);
    if (!context.ok()) {
        return "no context\n";
    }
    std::istringstream lines(*boxes);
    std::string word;
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(rkui_viewport);
    lines >> word >> viewport.width >> viewport.height;
    const std::string path = std::string(name) + ".html";
    rkui_document document = 0;
    if (word != "viewport" || rkui_set_viewport(context.get(), &viewport) != RKUI_OK ||
        rkui_document_load(context.get(), path.data(), path.size(), &document) != RKUI_OK ||
        rkui_update(context.get(), 0.0F) != RKUI_OK) {
        return "the fixture does not load:\n" + host.diagnostics.text();
    }
    std::string differences = host.diagnostics.text();
    std::vector<Rect> text;
    std::string element_id;
    while (lines >> element_id) {
        if (element_id == "#text") {
            Rect rect{};
            lines >> rect.x >> rect.y >> rect.width >> rect.height;
            text.push_back(rect);
            continue;
        }
        std::string first;
        lines >> first;
        differences += compare_box(context.get(), document, element_id, first, lines, tolerance);
    }
    differences += compare_glyphs(context.get(), text);
    return differences;
}

} // namespace rakit::test
