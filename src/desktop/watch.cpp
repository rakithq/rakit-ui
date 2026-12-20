#include "desktop/file_system.hpp"
#include "desktop/files.hpp"
#include "desktop/watch_list.hpp"
#include "rakit_ui.h"
#include "rakit_ui_desktop.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <new>
#include <string_view>

using rakit::ui::desktop::WatchList;

struct rkui_desktop_watch {
    // A new document can read a changed style sheet before the poll reports
    // the change. The read keeps the recorded state, so the poll still
    // reports the change and the context reloads the documents that read the
    // old style sheet.
    WatchList files;
};

namespace {

rkui_result load(void* user_data, const char* path, std::size_t path_length, const void** out_data,
                 std::size_t* out_size) noexcept {
    if (out_data == nullptr || out_size == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_data = nullptr;
    *out_size = 0;
    if (path == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const std::string_view name(path, path_length);
    // The state comes before the read: a change during the read gives one
    // more reload, never a lost one.
    if (!static_cast<rkui_desktop_watch*>(user_data)->files.record(name)) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    return rakit::ui::desktop::load_file(name, out_data, out_size);
}

void release(void* /*user_data*/, const void* data, std::size_t /*size*/) noexcept {
    rakit::ui::desktop::free_file(data);
}

// The reload of one poll: the context and the result of the first failed
// reload.
struct Reload {
    rkui_context* context = nullptr;
    std::uint32_t changed = 0;
    rkui_result first = RKUI_OK;

    static bool changed_file(void* user_data, std::string_view path) noexcept {
        auto& reload = *static_cast<Reload*>(user_data);
        ++reload.changed;
        const rkui_result result = rkui_file_changed(reload.context, path.data(), path.size());
        if (reload.first == RKUI_OK) {
            reload.first = result;
        }
        return true;
    }
};

} // namespace

extern "C" rkui_result rkui_desktop_watch_create(rkui_desktop_watch** out_watch) {
    if (out_watch == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    auto* watch = new (std::nothrow) rkui_desktop_watch();
    *out_watch = watch;
    if (watch == nullptr) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    return RKUI_OK;
}

// NOLINTNEXTLINE(misc-const-correctness): the public header gives the type of the handle.
extern "C" void rkui_desktop_watch_destroy(rkui_desktop_watch* watch) {
    delete watch;
}

// NOLINTNEXTLINE(misc-const-correctness): the file interface changes the watch.
extern "C" rkui_result rkui_desktop_watch_get_file_interface(rkui_desktop_watch* watch,
                                                             rkui_file_interface* out_files) {
    if (out_files != nullptr) {
        *out_files = rkui_file_interface{};
    }
    if (watch == nullptr || out_files == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_files = rkui_file_interface{.user_data = watch, .load = &load, .release = &release};
    return RKUI_OK;
}

// NOLINTNEXTLINE(misc-const-correctness): a poll changes the records of the watch.
extern "C" rkui_result rkui_desktop_watch_poll(rkui_desktop_watch* watch, rkui_context* context,
                                               uint32_t* out_changed) {
    if (out_changed != nullptr) {
        *out_changed = 0;
    }
    if (watch == nullptr || context == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    // A reload reads files through this watch, which can add records while
    // the poll runs: the watch list allows this.
    Reload reload{.context = context};
    watch->files.poll(std::chrono::steady_clock::now(), &Reload::changed_file, &reload);
    // On failure, the count is zero (c-api-rules.md, rule 5.2).
    if (out_changed != nullptr && reload.first == RKUI_OK) {
        *out_changed = reload.changed;
    }
    return reload.first;
}
