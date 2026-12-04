#include "rakit_ui.h"

#include "core/context.hpp"
#include "core/host_allocator.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace {

using rakit::ui::Context;
using rakit::ui::HostAllocator;

// rkui_context is an opaque name for the core Context.
rkui_context* to_handle(Context* context) noexcept {
    return reinterpret_cast<rkui_context*>(context);
}

Context* from_handle(rkui_context* context) noexcept {
    return reinterpret_cast<Context*>(context);
}

// A host built with header version `host_version` can use this library when
// the major versions are equal and, before 1.0, the minor versions are equal
// too (docs/c-api-rules.md, rule 8).
bool is_compatible_version(std::uint32_t host_version) noexcept {
    static_assert(RKUI_VERSION_MAJOR == 0, "add the rule for version 1.0 and later");
    return RKUI_VERSION_GET_MAJOR(host_version) == RKUI_VERSION_MAJOR &&
           RKUI_VERSION_GET_MINOR(host_version) == RKUI_VERSION_MINOR;
}

// The size of rkui_context_desc in the first release that had it. The
// library accepts each size from this one to sizeof(rkui_context_desc).
constexpr std::size_t context_desc_first_size = sizeof(rkui_context_desc);

// Copies the fields of a host description that its struct_size covers into a
// description of the size that this library knows. Fields that the host does
// not know are zero.
template <class Desc>
rkui_result read_desc(const Desc& from_host, std::size_t first_size, Desc& out) noexcept {
    if (from_host.struct_size < first_size || from_host.struct_size > sizeof(Desc)) {
        return RKUI_ERROR_INVALID_STRUCT_SIZE;
    }
    std::memset(&out, 0, sizeof(Desc));
    std::memcpy(&out, &from_host, from_host.struct_size);
    return RKUI_OK;
}

} // namespace

extern "C" rkui_result rkui_context_create(const rkui_context_desc* desc,
                                           rkui_context** out_context) {
    if (out_context == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_context = nullptr;
    if (desc == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    // struct_size and version come first in each version of the struct, so
    // read them before the size check: a newer host must get a version error.
    if (desc->struct_size < offsetof(rkui_context_desc, version) + sizeof(desc->version)) {
        return RKUI_ERROR_INVALID_STRUCT_SIZE;
    }
    if (!is_compatible_version(desc->version)) {
        return RKUI_ERROR_VERSION_MISMATCH;
    }
    rkui_context_desc settings;
    if (const rkui_result result = read_desc(*desc, context_desc_first_size, settings);
        result != RKUI_OK) {
        return result;
    }
    if (settings.allocator.allocate == nullptr || settings.allocator.deallocate == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    Context* context = Context::create(HostAllocator(settings.allocator));
    if (context == nullptr) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    *out_context = to_handle(context);
    return RKUI_OK;
}

extern "C" rkui_result rkui_context_destroy(rkui_context* context) {
    if (context == nullptr) {
        return RKUI_OK;
    }
    Context::destroy(from_handle(context));
    return RKUI_OK;
}
