#include "core/context.hpp"

#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <expected>

namespace rakit::ui {

std::expected<Context*, Error> Context::create(const HostAllocator& allocator) noexcept {
    auto* context = allocator.create<Context>(RKUI_MEMORY_TAG_CONTEXT, allocator);
    if (context == nullptr) {
        return std::unexpected(Error::out_of_memory);
    }
    return context;
}

void Context::destroy(Context* context) noexcept {
    context->allocator_.destroy(context, RKUI_MEMORY_TAG_CONTEXT);
}

} // namespace rakit::ui
