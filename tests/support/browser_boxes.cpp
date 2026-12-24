#include "browser_boxes.hpp"

#include "draw_list_image.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <istream>
#include <numbers>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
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

// Adds the style sheets of a folder to the files of a host.
void add_style_sheets(const std::filesystem::path& folder, TestHost& host) {
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() == ".css") {
            host.files.add(entry.path().filename().string(), read_file(entry.path()).value_or(""));
        }
    }
}

// Adds the style sheets, the fonts and the images of the fixtures to the
// files of a host.
void add_shared_files(const std::filesystem::path& folder, TestHost& host) {
    add_style_sheets(folder, host);
    for (const char* kind : {"fonts", "images"}) {
        for (const auto& entry : std::filesystem::directory_iterator(folder / kind)) {
            if (entry.path().extension() == ".ttf" || entry.path().extension() == ".png") {
                host.files.add(std::string(kind) + "/" + entry.path().filename().string(),
                               read_file(entry.path()).value_or(""));
            }
        }
    }
}

// Makes one change of a changes file (see scripts/record-browser-boxes.sh)
// with the DOM functions of the C API. Gives false when the line is not
// valid or the change fails.
bool apply_change(rkui_context* context, rkui_document document, const std::string& line) {
    std::istringstream words(line);
    std::string kind;
    std::string element_id;
    std::string name;
    words >> kind >> element_id;
    rkui_element element = 0;
    if (rkui_document_find_element_by_id(context, document, element_id.data(), element_id.size(),
                                         &element) != RKUI_OK ||
        element == 0) {
        return false;
    }
    // The text of set-text, or the value of set-attribute: the rest of the
    // line after the words before it.
    const auto rest = [&line](std::size_t words_before) {
        std::size_t start = 0;
        for (std::size_t word = 0; word < words_before; ++word) {
            start = line.find(' ', start) + 1;
        }
        return line.substr(start);
    };
    if (kind == "scroll") {
        float x_offset = 0.0F;
        float y_offset = 0.0F;
        words >> x_offset >> y_offset;
        return rkui_element_set_scroll(context, element, x_offset, y_offset) == RKUI_OK;
    }
    if (kind == "set-text") {
        const std::string text = rest(2);
        return rkui_element_set_text(context, element, text.data(), text.size()) == RKUI_OK;
    }
    words >> name;
    if (kind == "add-class") {
        return rkui_element_add_class(context, element, name.data(), name.size()) == RKUI_OK;
    }
    if (kind == "remove-class") {
        return rkui_element_remove_class(context, element, name.data(), name.size()) == RKUI_OK;
    }
    if (kind == "set-attribute") {
        const std::string value = rest(3);
        return rkui_element_set_attribute(context, element, name.data(), name.size(), value.data(),
                                          value.size()) == RKUI_OK;
    }
    if (kind == "remove-attribute") {
        return rkui_element_remove_attribute(context, element, name.data(), name.size()) == RKUI_OK;
    }
    return false;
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

// Compares the scroll offset and size of one scroll container with Chrome:
// `lines` gives the id and the four values. Chrome rounds the scroll size
// to whole px, so the size can differ by less than 1 px more.
std::string compare_scroll(rkui_context* context, rkui_document document, std::istringstream& lines,
                           float tolerance) {
    std::string element_id;
    std::array<double, 4> expected{};
    lines >> element_id >> expected[0] >> expected[1] >> expected[2] >> expected[3];
    rkui_element element = 0;
    rkui_element_layout layout{};
    layout.struct_size = sizeof(rkui_element_layout);
    if (rkui_document_find_element_by_id(context, document, element_id.data(), element_id.size(),
                                         &element) != RKUI_OK ||
        rkui_element_get_layout(context, element, &layout) != RKUI_OK) {
        return element_id + ": not found\n";
    }
    const float size_tolerance = tolerance + 1.0F;
    if (near(layout.scroll_x, expected[0], tolerance) &&
        near(layout.scroll_y, expected[1], tolerance) &&
        near(layout.scroll_width, expected[2], size_tolerance) &&
        near(layout.scroll_height, expected[3], size_tolerance)) {
        return {};
    }
    std::ostringstream line;
    line << element_id << " scroll: " << layout.scroll_x << ' ' << layout.scroll_y << ' '
         << layout.scroll_width << ' ' << layout.scroll_height << ", Chrome: " << expected[0] << ' '
         << expected[1] << ' ' << expected[2] << ' ' << expected[3] << '\n';
    return line.str();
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
        // Only glyphs: boxes, borders and images are not text.
        if (draw.material != RKUI_MATERIAL_GLYPH && draw.material != RKUI_MATERIAL_GLYPH_COVERAGE) {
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

std::string read_source_file(std::string_view path) {
    return read_file(std::filesystem::path(RAKIT_UI_SOURCE_DIR) / std::filesystem::path(path))
        .value_or("");
}

namespace {

// The bindings of a fixture from its file <name>.data.txt (see
// scripts/record-browser-boxes.sh): the page, the model with its values,
// and the texts of the data-l10n keys.
class FixtureData {
  public:
    FixtureData(const std::filesystem::path& folder, std::string_view name) {
        const std::optional<std::string> text =
            read_file(folder / (std::string(name) + ".data.txt"));
        if (!text) {
            return;
        }
        std::istringstream lines(*text);
        for (std::string line; std::getline(lines, line);) {
            std::istringstream words(line);
            std::string kind;
            std::string key;
            words >> kind >> key;
            std::string rest;
            std::getline(words >> std::ws, rest);
            if (kind == "page") {
                page_ = key;
            } else if (kind == "window") {
                // The recorder uses it; the viewport is in the boxes file.
            } else if (kind == "model") {
                model_ = key;
            } else if (kind == "text") {
                texts_.emplace_back(key, rest);
            } else if (kind == "value") {
                values_.push_back(read_value(key, rest));
            } else if (!kind.empty()) {
                error_ += "unknown line in the data file: " + line + "\n";
            }
        }
    }

    // The page of the fixture from the root of the repository, or empty for
    // <name>.html in the fixture folder.
    [[nodiscard]] const std::string& page() const noexcept { return page_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }

    // The lookup function that gives the texts of the data-l10n keys.
    rkui_localization localization() noexcept {
        if (texts_.empty()) {
            return {};
        }
        return {.user_data = this, .lookup = look_up};
    }

    // Makes the model and binds the values. The values must stay in place
    // while the context lives.
    bool bind(rkui_context* context) {
        if (model_.empty()) {
            return values_.empty();
        }
        rkui_model model = 0;
        if (rkui_model_create(context, model_.data(), model_.size(), &model) != RKUI_OK) {
            return false;
        }
        for (Value& value : values_) {
            rkui_binding binding{};
            binding.struct_size = sizeof(binding);
            binding.type = value.type;
            if (value.type == RKUI_BINDING_DOUBLE) {
                binding.data = &value.number;
            } else if (value.type == RKUI_BINDING_BOOLEAN) {
                binding.data = &value.boolean;
            } else {
                binding.data = value.text.data();
            }
            if (rkui_model_bind(context, model, value.name.data(), value.name.size(), &binding) !=
                RKUI_OK) {
                return false;
            }
        }
        return true;
    }

  private:
    struct Value {
        std::string name;
        rkui_binding_type type = RKUI_BINDING_DOUBLE;
        double number = 0.0;
        bool boolean = false;
        std::string text;
    };

    // A value from its JSON text: a number, "text", true or false.
    Value read_value(const std::string& name, const std::string& json) {
        Value value;
        value.name = name;
        if (json == "true" || json == "false") {
            value.type = RKUI_BINDING_BOOLEAN;
            value.boolean = json == "true";
        } else if (json.size() >= 2 && json.front() == '"' && json.back() == '"') {
            value.type = RKUI_BINDING_STRING;
            value.text = json.substr(1, json.size() - 2);
        } else {
            std::istringstream number(json);
            if (!(number >> value.number) || !number.eof()) {
                error_ += "the value of " + name + " is not valid: " + json + "\n";
            }
        }
        return value;
    }

    static rkui_result look_up(void* user_data, const char* key, std::size_t key_length,
                               const char* /*language*/, std::size_t /*language_length*/,
                               const char** out_text, std::size_t* out_text_length) {
        const auto* data = static_cast<const FixtureData*>(user_data);
        const std::string_view wanted(key, key_length);
        for (const auto& [text_key, text] : data->texts_) {
            if (text_key == wanted) {
                *out_text = text.data();
                *out_text_length = text.size();
                return RKUI_OK;
            }
        }
        return RKUI_ERROR_INVALID_ARGUMENT;
    }

    std::string page_;
    std::string model_;
    std::vector<Value> values_;
    std::vector<std::pair<std::string, std::string>> texts_;
    std::string error_;
};

// Gives `host` the lookup function of `data`, and gives `host` back, so that
// a context made from it has the lookup.
TestHost& with_localization(TestHost& host, FixtureData& data) {
    host.localization = data.localization();
    return host;
}

// Gives a host the textures of a renderer and memory for its opacity groups.
TestHost& with_renderer(TestHost& host, const rkui_texture_interface* textures) {
    if (textures != nullptr) {
        constexpr std::size_t group_memory_limit = std::size_t{64} * 1024 * 1024;
        host.renderer_textures = textures;
        host.group_memory_limit = group_memory_limit;
    }
    return host;
}

// A fixture loaded into a context, with the viewport of its boxes file (or
// of another file of Chrome data that starts with the viewport).
class LoadedFixture {
  public:
    explicit LoadedFixture(std::string_view name, std::string_view data = ".boxes.txt",
                           const rkui_texture_interface* textures = nullptr)
        : folder_(RAKIT_UI_BROWSER_DIR), data_(folder_, name),
          context_(with_renderer(with_localization(host_, data_), textures)) {
        const std::optional<std::string> boxes =
            read_file(folder_ / (std::string(name) + std::string(data)));
        const std::filesystem::path page =
            data_.page().empty() ? folder_ / (std::string(name) + ".html")
                                 : std::filesystem::path(RAKIT_UI_SOURCE_DIR) / data_.page();
        const std::optional<std::string> html = read_file(page);
        if (!boxes || !html) {
            error_ = "the fixture or its boxes file is missing\n";
            return;
        }
        error_ = data_.error();
        host_.files.add(std::string(name) + ".html", *html);
        add_shared_files(folder_, host_);
        if (!data_.page().empty()) {
            add_style_sheets(page.parent_path(), host_);
        }
        if (!context_.ok()) {
            error_ = "no context\n";
            return;
        }
        if (!data_.bind(context_.get())) {
            error_ += "the values of the data file do not bind\n";
            return;
        }
        boxes_.str(*boxes);
        std::string word;
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(rkui_viewport);
        boxes_ >> word >> viewport.width >> viewport.height;
        const std::string path = std::string(name) + ".html";
        if (word != "viewport" || rkui_set_viewport(context_.get(), &viewport) != RKUI_OK ||
            rkui_document_load(context_.get(), path.data(), path.size(), &document_) != RKUI_OK ||
            rkui_update(context_.get(), 0.0F) != RKUI_OK) {
            error_ = "the fixture does not load:\n" + host_.diagnostics.text();
            return;
        }
        apply_changes(name);
    }

    // An empty text when the fixture loaded, else the problem.
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    [[nodiscard]] rkui_context* context() const noexcept { return context_.get(); }
    [[nodiscard]] rkui_document document() const noexcept { return document_; }
    [[nodiscard]] std::string diagnostics() const { return host_.diagnostics.text(); }
    // The lines of the boxes (or data) file after the viewport.
    [[nodiscard]] std::istringstream& boxes() noexcept { return boxes_; }
    [[nodiscard]] const std::filesystem::path& folder() const noexcept { return folder_; }
    [[nodiscard]] const FakeTextures& textures() const noexcept { return host_.textures; }

  private:
    // Makes the changes of <name>.changes.txt, when the fixture has one, and
    // updates again.
    void apply_changes(std::string_view name) {
        const std::optional<std::string> changes =
            read_file(folder_ / (std::string(name) + ".changes.txt"));
        if (!changes) {
            return;
        }
        std::istringstream lines(*changes);
        for (std::string line; std::getline(lines, line);) {
            if (!line.empty() && !apply_change(context_.get(), document_, line)) {
                error_ += "the change '" + line + "' failed\n";
            }
        }
        if (rkui_update(context_.get(), 0.0F) != RKUI_OK) {
            error_ += "the update after the changes failed\n";
        }
    }

    std::filesystem::path folder_;
    FixtureData data_;
    TestHost host_;
    TestContext context_;
    std::istringstream boxes_;
    rkui_document document_ = 0;
    std::string error_;
};

} // namespace

std::string compare_with_browser(std::string_view name, float tolerance) {
    LoadedFixture fixture(name);
    if (!fixture.error().empty()) {
        return fixture.error();
    }
    std::string differences = fixture.diagnostics();
    std::vector<Rect> text;
    std::string element_id;
    std::istringstream& lines = fixture.boxes();
    while (lines >> element_id) {
        if (element_id == "#text") {
            Rect rect{};
            lines >> rect.x >> rect.y >> rect.width >> rect.height;
            text.push_back(rect);
            continue;
        }
        if (element_id == "#scroll") {
            differences += compare_scroll(fixture.context(), fixture.document(), lines, tolerance);
            continue;
        }
        std::string first;
        lines >> first;
        differences +=
            compare_box(fixture.context(), fixture.document(), element_id, first, lines, tolerance);
    }
    differences += compare_glyphs(fixture.context(), text);
    return differences;
}

namespace {

// The words of the data-keys attribute in the text of a fixture, or nothing
// when it has none.
std::optional<std::vector<std::string>> read_data_keys(const std::string& html) {
    const std::string attribute = "data-keys=\"";
    const std::size_t start = html.find(attribute);
    if (start == std::string::npos) {
        return std::nullopt;
    }
    const std::size_t value_start = start + attribute.size();
    std::istringstream words(html.substr(value_start, html.find('"', value_start) - value_start));
    std::vector<std::string> keys;
    for (std::string word; words >> word;) {
        keys.push_back(word);
    }
    return keys;
}

// The ids of the elements in the lines of a boxes file.
std::vector<std::string> read_ids(std::istringstream& boxes) {
    std::vector<std::string> ids;
    std::string line;
    while (std::getline(boxes, line)) {
        const std::string element_id = line.substr(0, line.find(' '));
        if (!element_id.empty() && element_id != "#text" && element_id != "#scroll") {
            ids.push_back(element_id);
        }
    }
    return ids;
}

// The id in `ids` of an element, "none" for no element, or "?".
std::string name_of(rkui_context* context, rkui_document document,
                    const std::vector<std::string>& ids, rkui_element element) {
    if (element == 0) {
        return "none";
    }
    for (const std::string& element_id : ids) {
        rkui_element found = 0;
        (void)rkui_document_find_element_by_id(context, document, element_id.data(),
                                               element_id.size(), &found);
        if (found == element) {
            return element_id;
        }
    }
    return "?";
}

// The direction of a key name of a focus file, such as "next".
std::optional<rkui_nav_direction> direction_of(const std::string& key) {
    constexpr std::array<std::string_view, 6> keys{
        "up", "down", "left", "right", "next", "previous",
    };
    for (rkui_nav_direction direction = 0; direction < keys.size(); ++direction) {
        if (keys.at(direction) == key) {
            return direction;
        }
    }
    return std::nullopt;
}

} // namespace

std::string compare_focus_with_browser(std::string_view name) {
    LoadedFixture fixture(name);
    if (!fixture.error().empty()) {
        return fixture.error();
    }
    const std::optional<std::string> focus_file =
        read_file(fixture.folder() / (std::string(name) + ".focus.txt"));
    if (!focus_file) {
        return "the focus file is missing\n";
    }
    const std::vector<std::string> ids = read_ids(fixture.boxes());
    // The keys of the fixture, so that a focus file that lost steps cannot
    // pass.
    const std::optional<std::vector<std::string>> wanted =
        read_data_keys(read_file(fixture.folder() / (std::string(name) + ".html")).value_or(""));
    if (!wanted) {
        return "the fixture has no data-keys attribute\n";
    }
    std::string differences;
    std::istringstream steps(*focus_file);
    std::string key;
    std::string expected;
    std::size_t count = 0;
    for (int step = 1; steps >> key >> expected; ++step) {
        if (count >= wanted->size() || (*wanted)[count] != key) {
            return "step " + std::to_string(step) + " is not the key of data-keys: " + key + "\n";
        }
        ++count;
        const std::optional<rkui_nav_direction> direction = direction_of(key);
        if (!direction || rkui_navigate(fixture.context(), *direction, nullptr) != RKUI_OK) {
            return "step " + std::to_string(step) + " has an unknown key: " + key + "\n";
        }
        rkui_element focused = 0;
        (void)rkui_get_focus(fixture.context(), &focused);
        if (const std::string actual = name_of(fixture.context(), fixture.document(), ids, focused);
            actual != expected) {
            std::ostringstream difference;
            difference << "step " << step << " (" << key << "): the focus is on " << actual
                       << ", Chrome has " << expected << '\n';
            differences += difference.str();
        }
    }
    if (count == 0 || count != wanted->size()) {
        differences += "the focus file has " + std::to_string(count) + " steps, data-keys has " +
                       std::to_string(wanted->size()) + " keys\n";
    }
    return differences;
}

namespace {

// Reads a binary PGM file with 8-bit pixels, as
// scripts/record-browser-images.py writes it.
std::optional<GrayImage> read_gray_image(const std::filesystem::path& path) {
    const std::optional<std::string> bytes = read_file(path);
    if (!bytes) {
        return std::nullopt;
    }
    std::istringstream header(*bytes);
    std::string magic;
    int max_value = 0;
    GrayImage image;
    header >> magic >> image.width >> image.height >> max_value;
    const auto size = static_cast<std::size_t>(image.width) * image.height;
    if (magic != "P5" || max_value != 255 || header.get() != '\n') {
        return std::nullopt;
    }
    const auto start = static_cast<std::size_t>(header.tellg());
    if (bytes->size() != start + size) {
        return std::nullopt;
    }
    image.pixels.assign(bytes->begin() + static_cast<std::ptrdiff_t>(start), bytes->end());
    return image;
}

void write_gray_image(const std::string& path, const GrayImage& image) {
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        return;
    }
    std::fprintf(file, "P5\n%u %u\n255\n", image.width, image.height);
    std::fwrite(image.pixels.data(), 1, image.pixels.size(), file);
    std::fclose(file);
}

// A copy of a draw list as a host scales it by the pixel ratio: the positions,
// the scissors and the clips. u and v and the material data stay in CSS px.
class ScaledList {
  public:
    ScaledList(const rkui_draw_list& list, float scale)
        : list_(list), vertices_(list.vertices, list.vertices + list.vertex_count),
          commands_(list.commands, list.commands + list.command_count) {
        if (list.clips != nullptr) {
            clips_.assign(list.clips, list.clips + list.command_count);
        }
        for (rkui_vertex& vertex : vertices_) {
            vertex.x *= scale;
            vertex.y *= scale;
        }
        for (rkui_draw_command& command : commands_) {
            command.scissor.x *= scale;
            command.scissor.y *= scale;
            command.scissor.width *= scale;
            command.scissor.height *= scale;
        }
        for (rkui_command_clip& clip : clips_) {
            // The matrix takes draw list px: a device px is 1 / scale of
            // those.
            for (std::size_t index = 0; index < 4; ++index) {
                std::span(clip.to_shape)[index] /= scale;
            }
        }
    }

    // It is valid as long as this object.
    [[nodiscard]] rkui_draw_list list() const {
        rkui_draw_list scaled = list_;
        scaled.vertices = vertices_.data();
        scaled.commands = commands_.data();
        scaled.clips = clips_.empty() ? nullptr : clips_.data();
        return scaled;
    }

  private:
    rkui_draw_list list_;
    std::vector<rkui_vertex> vertices_;
    std::vector<rkui_draw_command> commands_;
    std::vector<rkui_command_clip> clips_;
};

} // namespace

ImageScore compare_image_with_browser(std::string_view name, std::string_view element_id,
                                      const ImageOptions& options) {
    rkui_texture_interface renderer_textures{};
    if (options.renderer != nullptr) {
        renderer_textures = options.renderer->textures();
    }
    const LoadedFixture fixture(name, ".boxes.txt",
                                options.renderer != nullptr ? &renderer_textures : nullptr);
    if (!fixture.error().empty()) {
        return {.error = fixture.error(), .score = 0.0};
    }
    std::string image_name(name);
    if (options.scale != 1.0F) {
        std::array<char, 32> scale_text{};
        std::snprintf(scale_text.data(), scale_text.size(), "@%g",
                      static_cast<double>(options.scale));
        image_name += scale_text.data();
    }
    const std::optional<GrayImage> chrome =
        read_gray_image(fixture.folder() / (image_name + ".chrome.pgm"));
    if (!chrome) {
        return {.error = "the Chrome image of the fixture is missing\n", .score = 0.0};
    }
    if (options.scale != 1.0F) {
        // The same viewport in CSS px, with the pixel ratio of the image.
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(viewport);
        std::istringstream boxes(
            read_file(fixture.folder() / (std::string(name) + ".boxes.txt")).value_or(""));
        std::string word;
        boxes >> word >> viewport.width >> viewport.height;
        viewport.pixel_ratio = options.scale;
        if (rkui_set_viewport(fixture.context(), &viewport) != RKUI_OK ||
            rkui_update(fixture.context(), 0.0F) != RKUI_OK) {
            return {.error = "the pixel ratio does not apply\n", .score = 0.0};
        }
    }
    rkui_draw_list list{};
    list.struct_size = sizeof(list);
    if (rkui_render(fixture.context(), &list) != RKUI_OK) {
        return {.error = "no draw list\n", .score = 0.0};
    }
    const bool renderer_scales = options.renderer != nullptr && options.renderer_scales;
    const ScaledList scaled(list, renderer_scales ? 1.0F : options.scale);
    const GrayImage image =
        options.renderer != nullptr
            ? options.renderer->draw(scaled.list(), chrome->width, chrome->height,
                                     renderer_scales ? options.scale : 1.0F)
            : draw_image(scaled.list(), fixture.textures(), chrome->width, chrome->height);
    write_gray_image(image_name + ".rakit.pgm", image);
    rkui_element element = 0;
    rkui_element_layout layout{};
    layout.struct_size = sizeof(rkui_element_layout);
    if (rkui_document_find_element_by_id(fixture.context(), fixture.document(), element_id.data(),
                                         element_id.size(), &element) != RKUI_OK ||
        rkui_element_get_layout(fixture.context(), element, &layout) != RKUI_OK ||
        layout.has_box == 0) {
        return {.error = std::string(element_id) + ": not found\n", .score = 0.0};
    }
    // The device pixels that the box and the margin touch.
    const rkui_rect box{
        .x = (layout.border_box.x - options.margin) * options.scale,
        .y = (layout.border_box.y - options.margin) * options.scale,
        .width = (layout.border_box.width + (2.0F * options.margin)) * options.scale,
        .height = (layout.border_box.height + (2.0F * options.margin)) * options.scale,
    };
    const auto left = static_cast<std::uint32_t>(std::floor(std::max(box.x, 0.0F)));
    const auto top = static_cast<std::uint32_t>(std::floor(std::max(box.y, 0.0F)));
    const auto right =
        std::min(static_cast<std::uint32_t>(std::ceil(box.x + box.width)), chrome->width);
    const auto bottom =
        std::min(static_cast<std::uint32_t>(std::ceil(box.y + box.height)), chrome->height);
    if (left >= right || top >= bottom) {
        return {.error = std::string(element_id) + ": not in the image\n", .score = 0.0};
    }
    return {
        .error = {},
        .score = mean_difference(image, *chrome, left, top, right, bottom),
        .worst = largest_difference(image, *chrome, left, top, right, bottom),
    };
}

} // namespace rakit::test

namespace rakit::test {
namespace {

// The parts of a computed value: numbers, and the text between them.
struct ValueParts {
    std::vector<double> numbers;
    std::vector<std::string> texts;
};

ValueParts split_value(const std::string& value) {
    ValueParts parts;
    std::string text;
    std::size_t index = 0;
    while (index < value.size()) {
        const char letter = value[index];
        const bool starts_number =
            (letter >= '0' && letter <= '9') ||
            ((letter == '-' || letter == '.') && index + 1 < value.size() &&
             ((value[index + 1] >= '0' && value[index + 1] <= '9') || value[index + 1] == '.'));
        if (!starts_number) {
            text += letter;
            ++index;
            continue;
        }
        std::size_t end = 0;
        parts.numbers.push_back(std::stod(value.substr(index), &end));
        parts.texts.push_back(text);
        text.clear();
        index += end;
    }
    parts.texts.push_back(text);
    return parts;
}

// A 2D matrix as CSS matrix(a, b, c, d, e, f).
struct Matrix {
    double a = 1.0;
    double b = 0.0;
    double c = 0.0;
    double d = 1.0;
    double e = 0.0;
    double f = 0.0;
};

Matrix multiply(const Matrix& first, const Matrix& second) {
    return Matrix{
        .a = (first.a * second.a) + (first.c * second.b),
        .b = (first.b * second.a) + (first.d * second.b),
        .c = (first.a * second.c) + (first.c * second.d),
        .d = (first.b * second.c) + (first.d * second.d),
        .e = (first.a * second.e) + (first.c * second.f) + first.e,
        .f = (first.b * second.e) + (first.d * second.f) + first.f,
    };
}

// The matrix of a computed transform of the library: "none", or functions
// translate(x, y), scale(x, y), rotate(angle deg) and matrix(...), with the
// percentages of a translate from the border box `width` x `height`.
std::string transform_matrix(const std::string& value, double width, double height) {
    Matrix result;
    std::size_t start = 0;
    while ((start = value.find_first_not_of(' ', start)) != std::string::npos &&
           value.compare(start, 4, "none") != 0) {
        const std::size_t open = value.find('(', start);
        const std::size_t close = value.find(')', open);
        const std::string name = value.substr(start, open - start);
        const std::string inside = value.substr(open + 1, close - open - 1);
        const ValueParts parts = split_value(inside);
        const auto argument = [&](std::size_t index, double size) {
            const double number = parts.numbers.at(index);
            return parts.texts.at(index + 1).starts_with('%') ? number * size / 100.0 : number;
        };
        Matrix function;
        if (name == "translate") {
            function.e = argument(0, width);
            function.f = argument(1, height);
        } else if (name == "scale") {
            function.a = parts.numbers.at(0);
            function.d = parts.numbers.at(1);
        } else if (name == "rotate") {
            const double radians = parts.numbers.at(0) * std::numbers::pi / 180.0;
            function = Matrix{
                .a = std::cos(radians),
                .b = std::sin(radians),
                .c = -std::sin(radians),
                .d = std::cos(radians),
                .e = 0.0,
                .f = 0.0,
            };
        } else {
            function = Matrix{
                .a = parts.numbers.at(0),
                .b = parts.numbers.at(1),
                .c = parts.numbers.at(2),
                .d = parts.numbers.at(3),
                .e = parts.numbers.at(4),
                .f = parts.numbers.at(5),
            };
        }
        result = multiply(result, function);
        start = close + 1;
    }
    std::array<char, 160> text{};
    std::snprintf(text.data(), text.size(), "matrix(%g, %g, %g, %g, %g, %g)", result.a, result.b,
                  result.c, result.d, result.e, result.f);
    return text.data();
}

// True when two computed values have the same text between their numbers,
// and their numbers are near. A 0 has any unit, as calc() gives it.
bool same_value(const std::string& actual, const std::string& expected) {
    const ValueParts first = split_value(actual);
    const ValueParts second = split_value(expected);
    if (first.numbers.size() != second.numbers.size()) {
        return false;
    }
    for (std::size_t index = 0; index < first.texts.size(); ++index) {
        const bool zero_before =
            index > 0 && first.numbers[index - 1] == 0.0 && second.numbers[index - 1] == 0.0;
        if (first.texts[index] != second.texts[index] && !zero_before) {
            return false;
        }
    }
    int color_channel = -1;
    for (std::size_t index = 0; index < first.numbers.size(); ++index) {
        // The channels of rgb() and rgba(), whose alpha is the fourth.
        if (first.texts[index].ends_with("rgb(") || first.texts[index].ends_with("rgba(")) {
            color_channel = 0;
        } else if (color_channel >= 0) {
            ++color_channel;
        }
        const bool channel = color_channel >= 0 && color_channel < 3;
        if (first.texts[index].contains(')')) {
            color_channel = -1;
        }
        const double tolerance = channel ? 1.0 : 0.05 + (0.002 * std::fabs(second.numbers[index]));
        if (std::fabs(first.numbers[index] - second.numbers[index]) > tolerance) {
            return false;
        }
    }
    return true;
}

} // namespace

std::string compare_transitions_with_browser(std::string_view name) {
    LoadedFixture fixture(name, ".values.txt");
    if (!fixture.error().empty()) {
        return fixture.error();
    }
    std::string differences = fixture.diagnostics();
    std::istringstream& lines = fixture.boxes();
    double now = 0.0;
    for (std::string line; std::getline(lines >> std::ws, line);) {
        std::istringstream words(line);
        double time = 0.0;
        std::string element_id;
        std::string property;
        words >> time >> element_id >> property;
        std::string expected;
        std::getline(words >> std::ws, expected);
        if (time > now) {
            if (rkui_update(fixture.context(), static_cast<float>(time - now)) != RKUI_OK) {
                return differences + "an update failed\n";
            }
            now = time;
        }
        rkui_element element = 0;
        std::array<char, 512> buffer{};
        std::size_t length = 0;
        rkui_element_layout layout{};
        layout.struct_size = sizeof(rkui_element_layout);
        if (rkui_document_find_element_by_id(fixture.context(), fixture.document(),
                                             element_id.data(), element_id.size(),
                                             &element) != RKUI_OK ||
            rkui_element_get_computed_style(fixture.context(), element, property.data(),
                                            property.size(), buffer.data(), buffer.size(),
                                            &length) != RKUI_OK ||
            rkui_element_get_layout(fixture.context(), element, &layout) != RKUI_OK) {
            differences += line + ": no value\n";
            continue;
        }
        std::string actual(buffer.data(), length);
        if (property == "transform") {
            actual = transform_matrix(actual, static_cast<double>(layout.border_box.width),
                                      static_cast<double>(layout.border_box.height));
            if (expected == "none") {
                expected = "matrix(1, 0, 0, 1, 0, 0)";
            }
        }
        if (!same_value(actual, expected)) {
            differences.append(line).append(": the library gives ").append(actual).append("\n");
        }
    }
    return differences;
}

} // namespace rakit::test
