// Tests of the desktop file watch for hot reload, with real files in a new
// folder.
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "rakit_ui_desktop.h"
#include "temporary_folder.hpp"
#include "test_host.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <thread>

using rakit::test::TemporaryFolder;
using rakit::test::TestHost;

namespace {

// More than the time that a changed file must stay the same.
constexpr std::chrono::milliseconds after_settle{150};

// A watch, destroyed at the end of the test.
class Watch {
  public:
    Watch() noexcept : result_(rkui_desktop_watch_create(&watch_)) {}
    ~Watch() { rkui_desktop_watch_destroy(watch_); }
    Watch(const Watch&) = delete;
    Watch& operator=(const Watch&) = delete;
    Watch(Watch&&) = delete;
    Watch& operator=(Watch&&) = delete;

    [[nodiscard]] bool ok() const noexcept { return result_ == RKUI_OK && watch_ != nullptr; }
    [[nodiscard]] rkui_desktop_watch* get() const noexcept { return watch_; }

  private:
    rkui_desktop_watch* watch_ = nullptr;
    rkui_result result_ = RKUI_ERROR_INVALID_ARGUMENT;
};

// A context that reads files through a watch, with menu.html and menu.css
// in a new folder.
class WatchedScreen {
  public:
    WatchedScreen(std::string_view name, std::string_view html, std::string_view css)
        : folder_(name) {
        REQUIRE(watch_.ok());
        html_path_ = folder_.write(u8"menu.html", html);
        css_path_ = folder_.write(u8"menu.css", css);
        rkui_context_desc desc = host_.context_desc();
        REQUIRE(rkui_desktop_watch_get_file_interface(watch_.get(), &desc.files) == RKUI_OK);
        REQUIRE(rkui_context_create(&desc, &context_) == RKUI_OK);
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(rkui_viewport);
        viewport.width = 800.0F;
        viewport.height = 600.0F;
        REQUIRE(rkui_set_viewport(context_, &viewport) == RKUI_OK);
    }
    ~WatchedScreen() { rkui_context_destroy(context_); }
    WatchedScreen(const WatchedScreen&) = delete;
    WatchedScreen& operator=(const WatchedScreen&) = delete;
    WatchedScreen(WatchedScreen&&) = delete;
    WatchedScreen& operator=(WatchedScreen&&) = delete;

    [[nodiscard]] rkui_result load() {
        return rkui_document_load(context_, html_path_.data(), html_path_.size(), &document_);
    }

    // Writes a second page to the folder and loads it as one more document.
    [[nodiscard]] rkui_document load_other(std::u8string_view name, std::string_view html) const {
        const std::string path = folder_.write(name, html);
        rkui_document document = 0;
        CHECK(rkui_document_load(context_, path.data(), path.size(), &document) == RKUI_OK);
        return document;
    }

    // Writes a file of the folder again.
    void write(std::u8string_view name, std::string_view text) const {
        (void)folder_.write(name, text);
    }

    // Deletes a file of the folder.
    void remove(std::u8string_view name) const {
        std::filesystem::remove(std::filesystem::path(folder_.path()) / name);
    }

    // Writes a file of the folder again and gives it back its old time of
    // change, as a file system that counts in whole seconds can.
    void write_keeping_time(std::u8string_view name, std::string_view text) const {
        const std::filesystem::path file = std::filesystem::path(folder_.path()) / name;
        const std::filesystem::file_time_type time = std::filesystem::last_write_time(file);
        (void)folder_.write(name, text);
        std::filesystem::last_write_time(file, time);
    }

    // Polls the watch and gives the number of changed files.
    [[nodiscard]] std::uint32_t poll(rkui_result expected = RKUI_OK) const {
        std::uint32_t changed = 7;
        CHECK(rkui_desktop_watch_poll(watch_.get(), context_, &changed) == expected);
        return changed;
    }

    // The width of the element with the id `element_id` after an update.
    [[nodiscard]] std::string width(std::string_view element_id) const {
        return width(document_, element_id);
    }

    // The width of the element with the id `element_id` of `document` after
    // an update.
    [[nodiscard]] std::string width(rkui_document document, std::string_view element_id) const {
        CHECK(rkui_update(context_, 0.0F) == RKUI_OK);
        rkui_element element = 0;
        CHECK(rkui_document_find_element_by_id(context_, document, element_id.data(),
                                               element_id.size(), &element) == RKUI_OK);
        std::array<char, 32> buffer{};
        std::size_t length = 0;
        CHECK(rkui_element_get_computed_style(context_, element, "width", 5, buffer.data(),
                                              buffer.size(), &length) == RKUI_OK);
        return {buffer.data(), length};
    }

    [[nodiscard]] rkui_context* get() const noexcept { return context_; }
    [[nodiscard]] const TestHost& host() const noexcept { return host_; }

  private:
    TemporaryFolder folder_;
    Watch watch_;
    TestHost host_;
    rkui_context* context_ = nullptr;
    rkui_document document_ = 0;
    std::string html_path_;
    std::string css_path_;
};

// A load function that the watch must clear.
rkui_result fake_load(void* /*user_data*/, const char* /*path*/, std::size_t /*path_length*/,
                      const void** /*out_data*/, std::size_t* /*out_size*/) {
    return RKUI_ERROR_FILE_READ;
}

constexpr std::string_view box_html =
    R"(<link rel="stylesheet" href="menu.css"><div id="a"></div>)";

} // namespace

TEST_CASE("desktop watch reloads a saved style sheet after it stays the same for a short time") {
    WatchedScreen screen("watch_saved_sheet", box_html, "#a { width: 10px }");
    REQUIRE(screen.load() == RKUI_OK);
    REQUIRE(screen.width("a") == "10px");
    CHECK(screen.poll() == 0);

    screen.write(u8"menu.css", "#a { width: 200px }");
    CHECK(screen.poll() == 0);
    CHECK(screen.poll() == 0);
    CHECK(screen.width("a") == "10px");
    std::this_thread::sleep_for(after_settle);
    CHECK(screen.poll() == 1);

    CHECK(screen.width("a") == "200px");
    CHECK(screen.poll() == 0);
}

TEST_CASE("desktop watch waits while a file keeps changing") {
    WatchedScreen screen("watch_keeps_changing", box_html, "#a { width: 10px }");
    REQUIRE(screen.load() == RKUI_OK);
    CHECK(screen.poll() == 0);

    screen.write(u8"menu.css", "#a { width: 20");
    CHECK(screen.poll() == 0);
    std::this_thread::sleep_for(after_settle);
    screen.write(u8"menu.css", "#a { width: 20px }");
    CHECK(screen.poll() == 0);
    CHECK(screen.width("a") == "10px");
    std::this_thread::sleep_for(after_settle);
    CHECK(screen.poll() == 1);

    CHECK(screen.width("a") == "20px");
}

TEST_CASE("desktop watch gives the error of a reload and keeps the old screen") {
    WatchedScreen screen("watch_reload_error", box_html, "#a { width: 10px }");
    REQUIRE(screen.load() == RKUI_OK);
    CHECK(screen.poll() == 0);

    screen.write(u8"menu.html", R"(<link rel="stylesheet" href="menu.css"><div id="a">)");
    CHECK(screen.poll() == 0);
    std::this_thread::sleep_for(after_settle);
    // A failed poll gives no count.
    CHECK(screen.poll(RKUI_ERROR_PARSE) == 0);

    CHECK(screen.width("a") == "10px");
    CHECK(screen.host().diagnostics.text().contains(
        "menu.html:1:40 the element 'div' has no end tag"));
}

TEST_CASE("desktop watch finds a change of the file of a load that failed") {
    WatchedScreen screen("watch_failed_load", R"(<div id="a">)", "");
    REQUIRE(screen.load() == RKUI_ERROR_PARSE);
    CHECK(screen.poll() == 0);

    screen.write(u8"menu.html", box_html);
    CHECK(screen.poll() == 0);
    std::this_thread::sleep_for(after_settle);

    // No document uses the file, so the host loads it again. The watch
    // reports the change once.
    CHECK(screen.poll() == 1);
    for (int poll = 0; poll < 2; ++poll) {
        std::this_thread::sleep_for(after_settle);
        CHECK(screen.poll() == 0);
    }
    CHECK(screen.load() == RKUI_OK);
}

TEST_CASE("desktop watch rejects null arguments") {
    CHECK(rkui_desktop_watch_create(nullptr) == RKUI_ERROR_INVALID_ARGUMENT);
    const Watch watch;
    REQUIRE(watch.ok());
    rkui_file_interface files{};
    files.load = &fake_load;
    CHECK(rkui_desktop_watch_get_file_interface(nullptr, &files) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(files.load == nullptr);
    CHECK(rkui_desktop_watch_get_file_interface(watch.get(), nullptr) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    std::uint32_t changed = 7;
    CHECK(rkui_desktop_watch_poll(watch.get(), nullptr, &changed) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(changed == 0);
    rkui_desktop_watch_destroy(nullptr);
}

TEST_CASE("desktop watch finds a change that keeps the size of the file") {
    WatchedScreen screen("watch_same_size", box_html, "#a { width: 10px }");
    REQUIRE(screen.load() == RKUI_OK);
    CHECK(screen.poll() == 0);

    // The time of change of some file systems counts in whole seconds.
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    screen.write(u8"menu.css", "#a { width: 90px }");
    CHECK(screen.poll() == 0);
    std::this_thread::sleep_for(after_settle);
    CHECK(screen.poll() == 1);

    CHECK(screen.width("a") == "90px");
}

TEST_CASE("desktop watch reloads all documents when a new document reads a changed style "
          "sheet first") {
    WatchedScreen screen("watch_read_again", box_html, "#a { width: 10px }");
    REQUIRE(screen.load() == RKUI_OK);
    CHECK(screen.poll() == 0);

    // The poll sees the change, but the change is not yet stable. The new
    // size shows the change also where the time of change counts in whole
    // seconds.
    screen.write(u8"menu.css", "#a { width: 300px }");
    CHECK(screen.poll() == 0);
    // A new document reads the new style sheet before the change is stable.
    // This read must not hide the change from the first document.
    const rkui_document other = screen.load_other(u8"other.html", box_html);
    CHECK(screen.width(other, "a") == "300px");
    CHECK(screen.width("a") == "10px");
    std::this_thread::sleep_for(after_settle);
    CHECK(screen.poll() == 1);

    CHECK(screen.width("a") == "300px");
    CHECK(screen.width(other, "a") == "300px");
    std::this_thread::sleep_for(after_settle);
    CHECK(screen.poll() == 0);
}

TEST_CASE("desktop watch finds a change of the size with the same time of change") {
    WatchedScreen screen("watch_same_time", box_html, "#a { width: 10px }");
    REQUIRE(screen.load() == RKUI_OK);
    CHECK(screen.poll() == 0);

    screen.write_keeping_time(u8"menu.css", "#a { width: 1000px }");
    CHECK(screen.poll() == 0);
    std::this_thread::sleep_for(after_settle);
    CHECK(screen.poll() == 1);

    CHECK(screen.width("a") == "1000px");
}

TEST_CASE("desktop watch reports a deleted file, and the old screen stays") {
    WatchedScreen screen("watch_deleted", box_html, "#a { width: 10px }");
    REQUIRE(screen.load() == RKUI_OK);
    CHECK(screen.poll() == 0);

    screen.remove(u8"menu.css");
    CHECK(screen.poll() == 0);
    std::this_thread::sleep_for(after_settle);
    CHECK(screen.poll(RKUI_ERROR_FILE_READ) == 0);

    CHECK(screen.width("a") == "10px");
    screen.write(u8"menu.css", "#a { width: 70px }");
    CHECK(screen.poll() == 0);
    std::this_thread::sleep_for(after_settle);
    CHECK(screen.poll() == 1);
    CHECK(screen.width("a") == "70px");
}
