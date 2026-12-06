#pragma once

#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <cstddef>

namespace rakit::ui {

// Memory for third-party C code: HarfBuzz, FreeType and stb_truetype. That
// code releases a block with no size, so each block starts with a header that
// keeps the allocator and the size. All blocks have the tag
// RKUI_MEMORY_TAG_TEXT and the alignment of std::max_align_t.

// Gives a block of `size` bytes from `allocator`, or null when the host has
// no memory.
[[nodiscard]] void* allocate_with_header(const rkui_allocator& allocator,
                                         std::size_t size) noexcept;

// Gives a block of `size` bytes with the first bytes of `memory`, from the
// allocator of `memory`, and releases `memory`, as realloc does. `memory` is
// not null. Gives null, and keeps `memory`, when the host has no memory. A
// size of 0 releases `memory` and gives null.
[[nodiscard]] void* reallocate_with_header(void* memory, std::size_t size) noexcept;

// Releases a block from the functions above. Null does nothing.
void release_with_header(void* memory) noexcept;

// The number of times that the host allocator gave null to the functions
// above on this thread. Third-party code does not always tell why a call
// failed: when this number changed during the call, the cause was memory.
[[nodiscard]] std::size_t allocation_failures() noexcept;

// HarfBuzz gets its memory through four global functions with no user data
// (docs/adr/0003-text-stack.md). While a scope lives, these functions on its
// thread use the allocator of the scope. Make a scope around each call into
// HarfBuzz. Scopes can nest.
class HarfBuzzMemoryScope {
  public:
    explicit HarfBuzzMemoryScope(const HostAllocator& allocator) noexcept;
    ~HarfBuzzMemoryScope();
    HarfBuzzMemoryScope(const HarfBuzzMemoryScope&) = delete;
    HarfBuzzMemoryScope& operator=(const HarfBuzzMemoryScope&) = delete;
    HarfBuzzMemoryScope(HarfBuzzMemoryScope&&) = delete;
    HarfBuzzMemoryScope& operator=(HarfBuzzMemoryScope&&) = delete;

  private:
    const rkui_allocator* previous_;
};

// HarfBuzz makes some objects on first use and keeps them for all users in
// the process: the default Unicode functions, the font functions and the
// default language. This function makes them from a static block, once per
// process, so that they never come from the allocator of a context. Call it
// before the first scope of a context. It is safe on more than one thread.
void prepare_harfbuzz() noexcept;

// The bytes of the static block that HarfBuzz uses, for tests.
[[nodiscard]] std::size_t harfbuzz_static_bytes() noexcept;

} // namespace rakit::ui
