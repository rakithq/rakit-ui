#include "rakit_ui.h"
#include "rakit_ui_debug.h"

#include "core/context.hpp"
#include "core/memory_meter.hpp"

#include <cstddef>
#include <cstring>

namespace {

using rakit::ui::Context;
using rakit::ui::MemoryMeter;

// The size of rkui_memory_stats in the first version.
constexpr std::size_t memory_stats_first_size = sizeof(rkui_memory_stats);

// rkui_context is an opaque name for the core Context.
const Context* from_handle(const rkui_context* context) noexcept {
    return reinterpret_cast<const Context*>(context);
}

} // namespace

extern "C" rkui_result rkui_set_debug_overlay(rkui_context* context,
                                              rkui_debug_overlay_flags flags) {
    if (context == nullptr || (flags & ~RKUI_U32(RKUI_DEBUG_OVERLAY_ALL)) != 0) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    auto* core = reinterpret_cast<Context*>(context);
    if (core->busy()) {
        return RKUI_ERROR_BUSY;
    }
    core->set_debug_overlay(flags);
    return RKUI_OK;
}

extern "C" rkui_result rkui_get_memory_stats(const rkui_context* context, rkui_memory_tag tag,
                                             rkui_memory_stats* out_stats) {
    if (out_stats == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (out_stats->struct_size < memory_stats_first_size ||
        out_stats->struct_size > sizeof(rkui_memory_stats)) {
        return RKUI_ERROR_INVALID_STRUCT_SIZE;
    }
    rkui_memory_stats stats{};
    stats.struct_size = out_stats->struct_size;
    // On failure, the output gets zero values (docs/c-api-rules.md, rule 5.2).
    rkui_result result = RKUI_ERROR_INVALID_ARGUMENT;
    if (context != nullptr && tag < MemoryMeter::tag_count) {
        const MemoryMeter* meter = MemoryMeter::find(from_handle(context)->allocator().callbacks());
        const MemoryMeter::Stats values = meter->stats(tag);
        stats.current_bytes = values.current;
        stats.peak_bytes = values.peak;
        result = RKUI_OK;
    }
    // Write only the fields that the struct of the host has.
    std::memcpy(out_stats, &stats, out_stats->struct_size);
    return result;
}
