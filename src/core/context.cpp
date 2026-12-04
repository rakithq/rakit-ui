#include "core/context.hpp"

#include "core/host_allocator.hpp"
#include "rakit_ui.h"

namespace rakit::ui {

Context* Context::create(const HostAllocator& allocator) noexcept {
    return allocator.create<Context>(RKUI_MEMORY_TAG_CONTEXT, allocator);
}

void Context::destroy(Context* context) noexcept {
    context->allocator_.destroy(context, RKUI_MEMORY_TAG_CONTEXT);
}

} // namespace rakit::ui
