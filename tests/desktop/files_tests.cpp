// Tests of the desktop file interface, with real files in a new folder.
#include "draw_list_text.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "rakit_ui_desktop.h"
#include "test_host.hpp"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <string>
#include <string_view>
#include <system_error>

namespace {

// A new, empty folder for the files of one test, removed at the end.
class TemporaryFolder {
  public:
    explicit TemporaryFolder(std::string_view name)
        : path_(std::filesystem::temp_directory_path() / ("rakit_ui_" + std::string(name))) {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }
    ~TemporaryFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    TemporaryFolder(const TemporaryFolder&) = delete;
    TemporaryFolder& operator=(const TemporaryFolder&) = delete;
    TemporaryFolder(TemporaryFolder&&) = delete;
    TemporaryFolder& operator=(TemporaryFolder&&) = delete;

    // Writes `text` to the file `name` in the folder, and gives its path as
    // UTF-8.
    [[nodiscard]] std::string write(std::u8string_view name, std::string_view text) const {
        const std::filesystem::path file = path_ / name;
        std::ofstream(file, std::ios::binary) << text;
        const std::u8string utf8 = file.u8string();
        return {utf8.begin(), utf8.end()};
    }

    // The path of the folder as UTF-8.
    [[nodiscard]] std::string path() const {
        const std::u8string utf8 = path_.u8string();
        return {utf8.begin(), utf8.end()};
    }

  private:
    std::filesystem::path path_;
};

std::string read_all(const rkui_file_interface& files, const std::string& path,
                     rkui_result& result) {
    const void* data = nullptr;
    std::size_t size = 0;
    result = files.load(files.user_data, path.data(), path.size(), &data, &size);
    if (result != RKUI_OK) {
        return {};
    }
    std::string text(static_cast<const char*>(data), size);
    files.release(files.user_data, data, size);
    return text;
}

} // namespace

TEST_CASE("desktop file interface gives all bytes of a file") {
    const TemporaryFolder folder("gives_all_bytes");
    // A zero byte and CR LF must come back with no change.
    std::string text = "<div>\r\n</div>";
    text += '\0';
    text += "end";
    const std::string path = folder.write(u8"menu.html", text);
    rkui_file_interface files{};
    REQUIRE(rkui_desktop_get_file_interface(&files) == RKUI_OK);

    rkui_result result = RKUI_ERROR_INVALID_ARGUMENT;
    CHECK(read_all(files, path, result) == text);
    CHECK(result == RKUI_OK);
}

TEST_CASE("desktop file interface reads a file larger than its first block") {
    const TemporaryFolder folder("large_file");
    std::string text;
    for (int i = 0; text.size() < 10000; ++i) {
        text += "<p>line " + std::to_string(i) + "</p>\n";
    }
    const std::string path = folder.write(u8"large.html", text);
    rkui_file_interface files{};
    REQUIRE(rkui_desktop_get_file_interface(&files) == RKUI_OK);

    rkui_result result = RKUI_ERROR_INVALID_ARGUMENT;
    CHECK(read_all(files, path, result) == text);
    CHECK(result == RKUI_OK);
}

TEST_CASE("desktop file interface reads a file with a name that is not ASCII") {
    const TemporaryFolder folder("utf8_name");
    const std::string path = folder.write(u8"menü-メニュー.html", "<div></div>");
    rkui_file_interface files{};
    REQUIRE(rkui_desktop_get_file_interface(&files) == RKUI_OK);

    rkui_result result = RKUI_ERROR_INVALID_ARGUMENT;
    CHECK(read_all(files, path, result) == "<div></div>");
    CHECK(result == RKUI_OK);
}

TEST_CASE("desktop file interface gives a read error for a missing file and a folder") {
    const TemporaryFolder folder("missing_file");
    const std::string folder_path = folder.path();
    rkui_file_interface files{};
    REQUIRE(rkui_desktop_get_file_interface(&files) == RKUI_OK);
    const std::string missing = folder_path + "/missing.html";

    for (const std::string& path : {missing, folder_path}) {
        const void* data = &files;
        std::size_t size = 7;
        CHECK(files.load(files.user_data, path.data(), path.size(), &data, &size) ==
              RKUI_ERROR_FILE_READ);
        CHECK(data == nullptr);
        CHECK(size == 0);
    }
}

TEST_CASE("desktop file interface rejects a path with a zero byte in it") {
    const TemporaryFolder folder("zero_byte");
    const std::string path = folder.write(u8"menu.html", "<div></div>");
    const std::string with_zero = path + std::string("\0.txt", 5);
    rkui_file_interface files{};
    REQUIRE(rkui_desktop_get_file_interface(&files) == RKUI_OK);

    rkui_result result = RKUI_OK;
    CHECK(read_all(files, with_zero, result).empty());
    CHECK(result == RKUI_ERROR_FILE_READ);
}

TEST_CASE("desktop file interface rejects a null output") {
    CHECK(rkui_desktop_get_file_interface(nullptr) == RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("a context with the desktop file interface loads and draws a document") {
    const TemporaryFolder folder("context_load");
    const std::string path = folder.write(
        u8"menu.html", "<div style=\"width: 100px; height: 50px; background-color: #ff8000\">"
                       "</div>");
    rakit::test::TestHost host;
    rkui_context_desc desc = host.context_desc();
    REQUIRE(rkui_desktop_get_file_interface(&desc.files) == RKUI_OK);
    rkui_context* context = nullptr;
    REQUIRE(rkui_context_create(&desc, &context) == RKUI_OK);
    rkui_document document = 0;

    CHECK(rkui_document_load(context, path.data(), path.size(), &document) == RKUI_OK);
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context, &draw_list) == RKUI_OK);
    CHECK(rakit::test::matches_golden("one_box", rakit::test::draw_list_text(draw_list)));

    CHECK(rkui_context_destroy(context) == RKUI_OK);
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.diagnostics.text().empty());
}
