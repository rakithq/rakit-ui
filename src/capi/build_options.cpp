#include "rkui_build_options.h"

#include "rakit_ui.h"

#include <cstdint>

extern "C" std::uint32_t rkui_get_build_options(void) {
    std::uint32_t options = 0;
#if RKUI_TEXT_RASTERIZER == RKUI_TEXT_RASTERIZER_STB
    options |= RKUI_BUILD_OPTION_TEXT_RASTERIZER_STB;
#endif
    return options;
}
