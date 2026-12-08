#pragma once

#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace rakit::ui::desktop {

// Reads all bytes of the file at `path` (UTF-8, absolute or relative to the
// working directory) into memory from the C heap. Gives RKUI_OK,
// RKUI_ERROR_FILE_READ or RKUI_ERROR_OUT_OF_MEMORY.
rkui_result read_file(std::string_view path, const void** out_data, std::size_t* out_size) noexcept;

// Releases the memory of a file from read_file().
void free_file(const void* data) noexcept;

// The state of a file on the disk, to find a change.
struct FileStamp {
    bool exists = false;
    // The time of the last change, in the units of the operating system.
    std::int64_t time = 0;
    std::uint64_t size = 0;

    [[nodiscard]] bool operator==(const FileStamp&) const noexcept = default;
};

// The state of the file at `path` now. A file that the operating system
// cannot find or read gives exists = false.
FileStamp stamp_file(std::string_view path) noexcept;

} // namespace rakit::ui::desktop
