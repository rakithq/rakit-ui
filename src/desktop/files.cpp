#include "rakit_ui_desktop.h"

#include "desktop/file_system.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/stat.h>

#include <ctime>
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

// A path as the file functions of the operating system take it: UTF-16 on
// Windows, UTF-8 with a terminating zero elsewhere. Empty when the path is
// not valid or there is no memory.
class NativePath {
  public:
    explicit NativePath(std::string_view path) noexcept {
        // A zero byte in the path would end the name early, so another file
        // could open.
        if (path.empty() || path.contains('\0')) {
            return;
        }
#ifdef _WIN32
        // The narrow C functions of Windows use the code page of the system,
        // not UTF-8, so change the path to UTF-16.
        const int path_size = static_cast<int>(path.size());
        const int wide_size =
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), path_size, nullptr, 0);
        if (wide_size <= 0) {
            return;
        }
        name_ = static_cast<wchar_t*>(
            std::malloc((static_cast<std::size_t>(wide_size) + 1) * sizeof(wchar_t)));
        if (name_ == nullptr) {
            return;
        }
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), path_size, name_,
                            wide_size);
        name_[wide_size] = L'\0';
#else
        name_ = static_cast<char*>(std::malloc(path.size() + 1));
        if (name_ == nullptr) {
            return;
        }
        std::memcpy(name_, path.data(), path.size());
        name_[path.size()] = '\0';
#endif
    }
    ~NativePath() { std::free(name_); }
    NativePath(const NativePath&) = delete;
    NativePath& operator=(const NativePath&) = delete;
    NativePath(NativePath&&) = delete;
    NativePath& operator=(NativePath&&) = delete;

#ifdef _WIN32
    [[nodiscard]] const wchar_t* get() const noexcept { return name_; }
#else
    [[nodiscard]] const char* get() const noexcept { return name_; }
#endif

  private:
#ifdef _WIN32
    wchar_t* name_ = nullptr;
#else
    char* name_ = nullptr;
#endif
};

// Opens a file for binary read. `path` is UTF-8 with no terminating zero.
std::FILE* open_file(std::string_view path) noexcept {
    const NativePath name(path);
    if (name.get() == nullptr) {
        return nullptr;
    }
#ifdef _WIN32
    std::FILE* file = nullptr;
    if (_wfopen_s(&file, name.get(), L"rb") != 0) {
        file = nullptr;
    }
    return file;
#else
    return std::fopen(name.get(), "rb");
#endif
}

} // namespace

namespace rakit::ui::desktop {

rkui_result read_file(std::string_view path, const void** out_data,
                      std::size_t* out_size) noexcept {
    std::FILE* file = open_file(path);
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

void free_file(const void* data) noexcept {
    // The memory came from malloc in read_file(): it is not const.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): the interface gives the data as const.
    std::free(const_cast<void*>(data));
}

FileStamp stamp_file(std::string_view path) noexcept {
    const NativePath name(path);
    if (name.get() == nullptr) {
        return {};
    }
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (GetFileAttributesExW(name.get(), GetFileExInfoStandard, &data) == 0) {
        return {};
    }
    return FileStamp{
        .exists = true,
        .time =
            static_cast<std::int64_t>((std::uint64_t{data.ftLastWriteTime.dwHighDateTime} << 32U) |
                                      data.ftLastWriteTime.dwLowDateTime),
        .size = (std::uint64_t{data.nFileSizeHigh} << 32U) | data.nFileSizeLow,
    };
#else
    struct stat status{};
    if (stat(name.get(), &status) != 0) {
        return {};
    }
    constexpr std::int64_t nanoseconds_per_second = 1000000000;
#ifdef __APPLE__
    const timespec& changed = status.st_mtimespec;
#else
    const timespec& changed = status.st_mtim;
#endif
    return FileStamp{
        .exists = true,
        .time = (static_cast<std::int64_t>(changed.tv_sec) * nanoseconds_per_second) +
                static_cast<std::int64_t>(changed.tv_nsec),
        .size = static_cast<std::uint64_t>(status.st_size),
    };
#endif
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
    return rakit::ui::desktop::read_file(std::string_view(path, path_length), out_data, out_size);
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
