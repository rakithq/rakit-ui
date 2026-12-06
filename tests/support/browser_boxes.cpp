#include "browser_boxes.hpp"

#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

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
    std::string element_id;
    while (lines >> element_id) {
        std::string first;
        lines >> first;
        std::array<double, 4> expected{};
        const bool has_box = first != "none";
        if (has_box) {
            expected[0] = std::stod(first);
            lines >> expected[1] >> expected[2] >> expected[3];
        }
        rkui_element element = 0;
        rkui_element_layout layout{};
        layout.struct_size = sizeof(rkui_element_layout);
        if (rkui_document_find_element_by_id(context.get(), document, element_id.data(),
                                             element_id.size(), &element) != RKUI_OK ||
            rkui_element_get_layout(context.get(), element, &layout) != RKUI_OK) {
            differences += element_id + ": not found\n";
            continue;
        }
        const bool same = has_box ? layout.has_box == 1 &&
                                        near(layout.border_box.x, expected[0], tolerance) &&
                                        near(layout.border_box.y, expected[1], tolerance) &&
                                        near(layout.border_box.width, expected[2], tolerance) &&
                                        near(layout.border_box.height, expected[3], tolerance)
                                  : layout.has_box == 0;
        if (!same) {
            std::ostringstream line;
            line << element_id << ": " << format_box(layout) << ", Chrome: ";
            if (has_box) {
                line << expected[0] << ' ' << expected[1] << ' ' << expected[2] << ' '
                     << expected[3];
            } else {
                line << "none";
            }
            differences += line.str() + "\n";
        }
    }
    return differences;
}

} // namespace rakit::test
