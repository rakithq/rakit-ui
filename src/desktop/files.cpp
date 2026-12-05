#include "rakit_ui_desktop.h"

#include "rakit_ui.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace {

// Closes a file at the end of a scope.
class FileCloser {
  public:
    explicit FileCloser(std::FILE* file) noexcept : file_(file) {}
    ~FileCloser() {
        if (file_ != nullptr) {
            std::fclose(file_);
        }
    }
    FileCloser(const FileCloser&) = delete;
    FileCloser& operator=(const FileCloser&) = delete;
    FileCloser(FileCloser&&) = delete;
    FileCloser& operator=(FileCloser&&) = delete;

  private:
    std::FILE* file_;
};

// Opens a file for binary read. `path` is UTF-8 with no terminating zero.
std::FILE* open_file(std::string_view path) noexcept {
    // A zero byte in the path would end the name early, so another file
    // could open.
    if (path.empty() || path.contains('\0')) {
        return nullptr;
    }
#ifdef _WIN32
    // The narrow C functions of Windows use the code page of the system, not
    // UTF-8, so change the path to UTF-16.
    const int path_size = static_cast<int>(path.size());
    const int wide_size =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), path_size, nullptr, 0);
    if (wide_size <= 0) {
        return nullptr;
    }
    auto* wide = static_cast<wchar_t*>(
        std::malloc((static_cast<std::size_t>(wide_size) + 1) * sizeof(wchar_t)));
    if (wide == nullptr) {
        return nullptr;
    }
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), path_size, wide, wide_size);
    wide[wide_size] = L'\0';
    std::FILE* file = nullptr;
    if (_wfopen_s(&file, wide, L"rb") != 0) {
        file = nullptr;
    }
    std::free(wide);
    return file;
#else
    auto* name = static_cast<char*>(std::malloc(path.size() + 1));
    if (name == nullptr) {
        return nullptr;
    }
    std::memcpy(name, path.data(), path.size());
    name[path.size()] = '\0';
    std::FILE* file = std::fopen(name, "rb");
    std::free(name);
    return file;
#endif
}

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
    std::FILE* file = open_file(std::string_view(path, path_length));
    if (file == nullptr) {
        return RKUI_ERROR_FILE_READ;
    }
    const FileCloser closer(file);
    // Read in blocks that double in size, so that the size of the file is
    // not needed first: not all files can tell their size.
    constexpr std::size_t first_capacity = 4096;
    std::size_t capacity = first_capacity;
    std::size_t size = 0;
    auto* bytes = static_cast<unsigned char*>(std::malloc(capacity));
    if (bytes == nullptr) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    while (true) {
        size += std::fread(bytes + size, 1, capacity - size, file);
        if (size < capacity) {
            break;
        }
        void* larger = std::realloc(bytes, capacity * 2);
        if (larger == nullptr) {
            std::free(bytes);
            return RKUI_ERROR_OUT_OF_MEMORY;
        }
        bytes = static_cast<unsigned char*>(larger);
        capacity *= 2;
    }
    if (std::ferror(file) != 0) {
        std::free(bytes);
        return RKUI_ERROR_FILE_READ;
    }
    *out_data = bytes;
    *out_size = size;
    return RKUI_OK;
}

void release(void* /*user_data*/, const void* data, std::size_t /*size*/) noexcept {
    // The memory came from malloc in load(): it is not const.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): the interface gives the data as const.
    std::free(const_cast<void*>(data));
}

} // namespace

extern "C" rkui_result rkui_desktop_get_file_interface(rkui_file_interface* out_files) {
    if (out_files == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_files = rkui_file_interface{.user_data = nullptr, .load = &load, .release = &release};
    return RKUI_OK;
}
