#pragma once

#include <cstdint>

namespace rakit::ui {

// The cause of a failure in a core function. Each value has one error result
// code in the C API (see to_result in src/capi/context.cpp).
enum class Error : std::uint8_t {
    invalid_argument,
    invalid_struct_size,
    version_mismatch,
    out_of_memory,
    parse,
    invalid_handle,
    file_read,
    busy,
};

} // namespace rakit::ui
