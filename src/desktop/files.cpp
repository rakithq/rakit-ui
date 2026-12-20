#include "desktop/files.hpp"

#include "desktop/file_system.hpp"
#include "desktop/native_path.hpp"
#include "rakit_ui.h"
#include "rakit_ui_desktop.h"

#include <cstddef>
#include <expected>
#include <string_view>

namespace rakit::ui::desktop {

rkui_result load_file(std::string_view path, const void** out_data,
                      std::size_t* out_size) noexcept {
    const std::expected<FileData, FileError> file = read_file(path);
    if (!file) {
        switch (file.error()) {
        case FileError::out_of_memory:
            return RKUI_ERROR_OUT_OF_MEMORY;
        case FileError::invalid_path:
        case FileError::read_failed:
            return RKUI_ERROR_FILE_READ;
        }
        return RKUI_ERROR_FILE_READ;
    }
    *out_data = file->data;
    *out_size = file->size;
    return RKUI_OK;
}

} // namespace rakit::ui::desktop

namespace {

rkui_result load(void* /*user_data*/, const char* path, std::size_t path_length,
                 const void** out_data, std::size_t* out_size) noexcept {
    if (out_data == nullptr || out_size == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_data = nullptr;
    *out_size = 0;
    if (path == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    return rakit::ui::desktop::load_file(std::string_view(path, path_length), out_data, out_size);
}

void release(void* /*user_data*/, const void* data, std::size_t /*size*/) noexcept {
    rakit::ui::desktop::free_file(data);
}

} // namespace

extern "C" rkui_result rkui_desktop_get_file_interface(rkui_file_interface* out_files) {
    if (out_files == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_files = rkui_file_interface{.user_data = nullptr, .load = &load, .release = &release};
    return RKUI_OK;
}
