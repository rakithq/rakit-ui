#include "rakit_ui.h"

#include <cstdint>

extern "C" std::uint32_t rkui_get_version(void) {
    return RKUI_VERSION;
}
