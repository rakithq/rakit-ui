#include "text/memory.hpp"

#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <hb.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <limits>

namespace rakit::ui {
namespace {

// The start of each block. A block from the static block has an allocator
// with no functions.
struct alignas(std::max_align_t) BlockHeader {
    rkui_allocator allocator;
    std::size_t size;
};

constexpr std::size_t header_size = sizeof(BlockHeader);
constexpr std::size_t block_alignment = alignof(BlockHeader);

BlockHeader* header_of(void* memory) noexcept {
    return reinterpret_cast<BlockHeader*>(static_cast<unsigned char*>(memory) - header_size);
}

void* after_header(BlockHeader* header) noexcept {
    return reinterpret_cast<unsigned char*>(header) + header_size;
}

// The static block for the process-wide objects of HarfBuzz. They live
// until the process ends, so their memory is never released. The variables
// of this file are the only state of the library that is not in a context
// (docs/adr/0003-text-stack.md).
constexpr std::size_t static_block_size = std::size_t{64} * 1024;
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): see above.
alignas(std::max_align_t) std::array<unsigned char, static_block_size> static_block;
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): see above.
std::atomic<std::size_t> static_used{0};

// 0 before prepare_harfbuzz(), 1 while one thread runs it, 2 after it.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): see above.
std::atomic<int> harfbuzz_state{0};

// The failed allocations of this thread, for allocation_failures().
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): see above.
thread_local std::size_t failed_allocations = 0;

// The allocator of the HarfBuzz memory scope of this thread, or null.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): see above.
thread_local const rkui_allocator* scope_allocator = nullptr;

void* allocate_static(std::size_t size) noexcept {
    // Round up, so that the next block is aligned too.
    const std::size_t rounded = (header_size + size + block_alignment - 1) & ~(block_alignment - 1);
    std::size_t used = static_used.load(std::memory_order_relaxed);
    while (true) {
        if (rounded > static_block_size - used) {
            return nullptr;
        }
        if (static_used.compare_exchange_weak(used, used + rounded, std::memory_order_relaxed)) {
            break;
        }
    }
    auto* header = reinterpret_cast<BlockHeader*>(static_block.data() + used);
    header->allocator = rkui_allocator{};
    header->size = size;
    return after_header(header);
}

// HarfBuzz memory: from the scope of this thread, else from the static
// block.
void* harfbuzz_allocate(std::size_t size) noexcept {
    return scope_allocator != nullptr ? allocate_with_header(*scope_allocator, size)
                                      : allocate_static(size);
}

} // namespace

void* allocate_with_header(const rkui_allocator& allocator, std::size_t size) noexcept {
    if (size > std::numeric_limits<std::size_t>::max() - header_size) {
        ++failed_allocations;
        return nullptr;
    }
    void* memory = allocator.allocate(allocator.user_data, header_size + size, block_alignment,
                                      RKUI_MEMORY_TAG_TEXT);
    if (memory == nullptr) {
        ++failed_allocations;
        return nullptr;
    }
    auto* header = static_cast<BlockHeader*>(memory);
    header->allocator = allocator;
    header->size = size;
    return after_header(header);
}

void* reallocate_with_header(void* memory, std::size_t size) noexcept {
    if (size == 0) {
        release_with_header(memory);
        return nullptr;
    }
    const BlockHeader* header = header_of(memory);
    void* moved = header->allocator.allocate != nullptr
                      ? allocate_with_header(header->allocator, size)
                      : harfbuzz_allocate(size);
    if (moved == nullptr) {
        return nullptr;
    }
    std::memcpy(moved, memory, header->size < size ? header->size : size);
    release_with_header(memory);
    return moved;
}

void release_with_header(void* memory) noexcept {
    if (memory == nullptr) {
        return;
    }
    BlockHeader* header = header_of(memory);
    // A block from the static block is never released.
    if (header->allocator.deallocate == nullptr) {
        return;
    }
    const rkui_allocator allocator = header->allocator;
    allocator.deallocate(allocator.user_data, header, header_size + header->size, block_alignment,
                         RKUI_MEMORY_TAG_TEXT);
}

HarfBuzzMemoryScope::HarfBuzzMemoryScope(const HostAllocator& allocator) noexcept
    : previous_(scope_allocator) {
    scope_allocator = &allocator.callbacks();
}

HarfBuzzMemoryScope::~HarfBuzzMemoryScope() {
    scope_allocator = previous_;
}

void prepare_harfbuzz() noexcept {
    int state = 0;
    if (harfbuzz_state.compare_exchange_strong(state, 1, std::memory_order_acquire)) {
        // No scope: all memory comes from the static block. Each call makes
        // one of the shared objects; the shape makes the font functions and
        // the shaper data.
        const rkui_allocator* previous = scope_allocator;
        scope_allocator = nullptr;
        (void)hb_unicode_funcs_get_default();
        (void)hb_language_get_default();
        hb_font_t* font = hb_font_create(hb_face_get_empty());
        hb_buffer_t* buffer = hb_buffer_create();
        hb_buffer_add_utf8(buffer, "a", 1, 0, 1);
        hb_buffer_guess_segment_properties(buffer);
        hb_shape(font, buffer, nullptr, 0);
        hb_buffer_destroy(buffer);
        hb_font_destroy(font);
        scope_allocator = previous;
        harfbuzz_state.store(2, std::memory_order_release);
        return;
    }
    // Another thread makes the objects now. It takes a very short time, so
    // wait for it with no OS call.
    while (harfbuzz_state.load(std::memory_order_acquire) != 2) {
    }
}

std::size_t allocation_failures() noexcept {
    return failed_allocations;
}

std::size_t harfbuzz_static_bytes() noexcept {
    return static_used.load(std::memory_order_relaxed);
}

} // namespace rakit::ui

// The memory functions that HarfBuzz calls in place of malloc, calloc,
// realloc and free (the hb_*_impl names in cmake/RakitTextDependencies.cmake).
// NOLINTBEGIN(misc-use-internal-linkage): HarfBuzz calls these by name.
extern "C" void* rakit_ui_hb_malloc(std::size_t size) {
    return rakit::ui::harfbuzz_allocate(size);
}

extern "C" void* rakit_ui_hb_calloc(std::size_t count, std::size_t size) {
    if (size != 0 && count > std::numeric_limits<std::size_t>::max() / size) {
        return nullptr;
    }
    void* memory = rakit::ui::harfbuzz_allocate(count * size);
    if (memory != nullptr) {
        std::memset(memory, 0, count * size);
    }
    return memory;
}

extern "C" void* rakit_ui_hb_realloc(void* memory, std::size_t size) {
    if (memory == nullptr) {
        return size == 0 ? nullptr : rakit::ui::harfbuzz_allocate(size);
    }
    return rakit::ui::reallocate_with_header(memory, size);
}

extern "C" void rakit_ui_hb_free(void* memory) {
    rakit::ui::release_with_header(memory);
}
// NOLINTEND(misc-use-internal-linkage)
