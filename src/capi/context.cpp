#include "rakit_ui.h"

#include "core/context.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <utility>

namespace {

using rakit::ui::Context;
using rakit::ui::Error;
using rakit::ui::HostAllocator;

// rkui_context is an opaque name for the core Context.
rkui_context* to_handle(Context* context) noexcept {
    return reinterpret_cast<rkui_context*>(context);
}

Context* from_handle(rkui_context* context) noexcept {
    return reinterpret_cast<Context*>(context);
}

// The result code of the C API for an error of the core. The switch has no
// default, so that the compiler warns when an Error value has no case.
rkui_result to_result(Error error) noexcept {
    switch (error) {
    case Error::invalid_argument:
        return RKUI_ERROR_INVALID_ARGUMENT;
    case Error::invalid_struct_size:
        return RKUI_ERROR_INVALID_STRUCT_SIZE;
    case Error::version_mismatch:
        return RKUI_ERROR_VERSION_MISMATCH;
    case Error::out_of_memory:
        return RKUI_ERROR_OUT_OF_MEMORY;
    case Error::parse:
        return RKUI_ERROR_PARSE;
    }
    std::unreachable();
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
std::expected<Desc, Error> read_desc(const Desc& from_host, std::size_t first_size) noexcept {
    if (from_host.struct_size < first_size || from_host.struct_size > sizeof(Desc)) {
        return std::unexpected(Error::invalid_struct_size);
    }
    Desc out{};
    std::memcpy(&out, &from_host, from_host.struct_size);
    return out;
}

// Checks a host description and makes a context from it.
std::expected<Context*, Error> create_context(const rkui_context_desc* desc) noexcept {
    if (desc == nullptr) {
        return std::unexpected(Error::invalid_argument);
    }
    // struct_size and version come first in each version of the struct, so
    // read them before the size check: a newer host must get a version error.
    if (desc->struct_size < offsetof(rkui_context_desc, version) + sizeof(desc->version)) {
        return std::unexpected(Error::invalid_struct_size);
    }
    if (!is_compatible_version(desc->version)) {
        return std::unexpected(Error::version_mismatch);
    }
    const std::expected<rkui_context_desc, Error> settings =
        read_desc(*desc, context_desc_first_size);
    if (!settings) {
        return std::unexpected(settings.error());
    }
    if (settings->allocator.allocate == nullptr || settings->allocator.deallocate == nullptr) {
        return std::unexpected(Error::invalid_argument);
    }
    return Context::create(HostAllocator(settings->allocator));
}

} // namespace

extern "C" rkui_result rkui_context_create(const rkui_context_desc* desc,
                                           rkui_context** out_context) {
    if (out_context == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_context = nullptr;
    const std::expected<Context*, Error> context = create_context(desc);
    if (!context) {
        return to_result(context.error());
    }
    *out_context = to_handle(*context);
    return RKUI_OK;
}

extern "C" rkui_result rkui_context_destroy(rkui_context* context) {
    if (context == nullptr) {
        return RKUI_OK;
    }
    Context::destroy(from_handle(context));
    return RKUI_OK;
}
