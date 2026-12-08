#include "rakit_ui_desktop.h"

#include "desktop/file_system.hpp"
#include "rakit_ui.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string_view>

using rakit::ui::desktop::FileStamp;

namespace {

// A file changes when its stamp is new and then stays the same for this
// time: an editor can write a file in more than one step.
constexpr std::chrono::milliseconds settle_time{100};

// A file that the file interface of a watch gave.
struct WatchedFile {
    // The path as the library gave it, from malloc, with no terminating
    // zero.
    char* path = nullptr;
    std::size_t path_size = 0;
    // The state of the file at its last read or reported change.
    FileStamp base;
    // A new state that must stay the same for settle_time.
    FileStamp pending;
    bool has_pending = false;
    std::chrono::steady_clock::time_point pending_since;

    [[nodiscard]] std::string_view name() const noexcept { return {path, path_size}; }
};

} // namespace

struct rkui_desktop_watch {
    WatchedFile* files = nullptr;
    std::size_t count = 0;
    std::size_t capacity = 0;
};

namespace {

// Records the state of the file at `path` before a read. Gives false when
// there is no memory for a new record.
bool record(rkui_desktop_watch& watch, std::string_view path) noexcept {
    const FileStamp stamp = rakit::ui::desktop::stamp_file(path);
    for (std::size_t index = 0; index < watch.count; ++index) {
        WatchedFile& file = watch.files[index];
        if (file.name() == path) {
            file.base = stamp;
            file.has_pending = false;
            return true;
        }
    }
    if (watch.count == watch.capacity) {
        constexpr std::size_t first_capacity = 8;
        const std::size_t capacity = watch.capacity == 0 ? first_capacity : watch.capacity * 2;
        void* larger = std::realloc(watch.files, capacity * sizeof(WatchedFile));
        if (larger == nullptr) {
            return false;
        }
        watch.files = static_cast<WatchedFile*>(larger);
        watch.capacity = capacity;
    }
    auto* name = static_cast<char*>(std::malloc(path.empty() ? 1 : path.size()));
    if (name == nullptr) {
        return false;
    }
    std::memcpy(name, path.data(), path.size());
    WatchedFile& file = watch.files[watch.count];
    file = WatchedFile();
    file.path = name;
    file.path_size = path.size();
    file.base = stamp;
    ++watch.count;
    return true;
}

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
    if (!record(*static_cast<rkui_desktop_watch*>(user_data), name)) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    return rakit::ui::desktop::read_file(name, out_data, out_size);
}

void release(void* /*user_data*/, const void* data, std::size_t /*size*/) noexcept {
    rakit::ui::desktop::free_file(data);
}

} // namespace

extern "C" rkui_result rkui_desktop_watch_create(rkui_desktop_watch** out_watch) {
    if (out_watch == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    auto* watch = static_cast<rkui_desktop_watch*>(std::malloc(sizeof(rkui_desktop_watch)));
    *out_watch = watch;
    if (watch == nullptr) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    *watch = rkui_desktop_watch{};
    return RKUI_OK;
}

extern "C" void rkui_desktop_watch_destroy(rkui_desktop_watch* watch) {
    if (watch == nullptr) {
        return;
    }
    for (std::size_t index = 0; index < watch->count; ++index) {
        std::free(watch->files[index].path);
    }
    std::free(watch->files);
    std::free(watch);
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
    const auto now = std::chrono::steady_clock::now();
    rkui_result first = RKUI_OK;
    // A reload reads files through this watch, which can add records and
    // move the array: use indices.
    for (std::size_t index = 0; index < watch->count; ++index) {
        WatchedFile& file = watch->files[index];
        const FileStamp stamp = rakit::ui::desktop::stamp_file(file.name());
        if (stamp == file.base) {
            continue;
        }
        if (!file.has_pending || stamp != file.pending) {
            file.pending = stamp;
            file.has_pending = true;
            file.pending_since = now;
            continue;
        }
        if (now - file.pending_since < settle_time) {
            continue;
        }
        file.base = stamp;
        file.has_pending = false;
        if (out_changed != nullptr) {
            ++*out_changed;
        }
        const rkui_result result = rkui_file_changed(context, file.path, file.path_size);
        if (first == RKUI_OK) {
            first = result;
        }
    }
    // On failure, the count is zero (c-api-rules.md, rule 5.2).
    if (first != RKUI_OK && out_changed != nullptr) {
        *out_changed = 0;
    }
    return first;
}
