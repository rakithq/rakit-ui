// The part of the desktop file interface that the watch shares with it.
#pragma once

#include "rakit_ui.h"

#include <cstddef>
#include <string_view>

namespace rakit::ui::desktop {

// Reads all bytes of the file at `path` (UTF-8, absolute or relative to the
// working directory) into memory from the C heap, as rkui_file_interface.load
// does. Gives RKUI_OK, RKUI_ERROR_FILE_READ or RKUI_ERROR_OUT_OF_MEMORY.
rkui_result load_file(std::string_view path, const void** out_data, std::size_t* out_size) noexcept;

} // namespace rakit::ui::desktop
