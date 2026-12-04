#include "test_host.hpp"

#include "rakit_ui.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace rakit::test {
namespace {

// Each block starts with a header, so that a deallocation can be checked
// with no other memory.
struct BlockHeader {
    std::uint64_t magic;
    void* base;
    std::size_t size;
    std::size_t alignment;
    rkui_memory_tag tag;
};

constexpr std::uint64_t live_magic = 0x52414b49544c4956U;  // "RAKITLIV"
constexpr std::uint64_t freed_magic = 0x52414b4954465245U; // "RAKITFRE"

bool is_power_of_two(std::size_t value) noexcept {
    return value != 0 && (value & (value - 1)) == 0;
}

BlockHeader* header_of(void* memory) noexcept {
    return static_cast<BlockHeader*>(memory) - 1;
}

} // namespace

CountingAllocator::~CountingAllocator() {
    if (live_allocations_ != 0) {
        std::fprintf(stderr, "CountingAllocator: %zu allocations (%zu bytes) not released\n",
                     live_allocations_, live_bytes_);
    }
}

rkui_allocator CountingAllocator::interface() noexcept {
    return rkui_allocator{
        .user_data = this,
        .allocate = &CountingAllocator::allocate,
        .deallocate = &CountingAllocator::deallocate,
    };
}

void CountingAllocator::fail_after(std::size_t count) noexcept {
    fail_enabled_ = true;
    allocations_before_failure_ = count;
}

void* CountingAllocator::allocate(void* user_data, std::size_t size, std::size_t alignment,
                                  rkui_memory_tag tag) noexcept {
    auto* self = static_cast<CountingAllocator*>(user_data);
    if (!is_power_of_two(alignment)) {
        ++self->errors_;
        return nullptr;
    }
    if (self->fail_enabled_) {
        if (self->allocations_before_failure_ == 0) {
            return nullptr;
        }
        --self->allocations_before_failure_;
    }
    alignment = std::max(alignment, alignof(BlockHeader));
    // Room for the header in front of the block, plus room to align.
    const std::size_t total = size + sizeof(BlockHeader) + alignment;
    void* base = std::malloc(total);
    if (base == nullptr) {
        return nullptr;
    }
    const auto first = reinterpret_cast<std::uintptr_t>(base) + sizeof(BlockHeader);
    const std::uintptr_t aligned = (first + (alignment - 1)) & ~(std::uintptr_t{alignment} - 1);
    void* memory = reinterpret_cast<void*>(aligned);
    *header_of(memory) = BlockHeader{
        .magic = live_magic,
        .base = base,
        .size = size,
        .alignment = alignment,
        .tag = tag,
    };

    ++self->live_allocations_;
    self->live_bytes_ += size;
    ++self->total_allocations_;
    return memory;
}

void CountingAllocator::deallocate(void* user_data, void* memory, std::size_t size,
                                   std::size_t alignment, rkui_memory_tag tag) noexcept {
    auto* self = static_cast<CountingAllocator*>(user_data);
    if (memory == nullptr) {
        ++self->errors_;
        return;
    }
    BlockHeader* header = header_of(memory);
    alignment = std::max(alignment, alignof(BlockHeader));
    if (header->magic != live_magic || header->size != size || header->alignment != alignment ||
        header->tag != tag) {
        ++self->errors_;
        return;
    }
    header->magic = freed_magic;
    --self->live_allocations_;
    self->live_bytes_ -= size;
    std::free(header->base);
}

rkui_context_desc TestHost::context_desc() noexcept {
    rkui_context_desc desc;
    std::memset(&desc, 0, sizeof(desc));
    desc.struct_size = sizeof(rkui_context_desc);
    desc.version = RKUI_VERSION;
    desc.allocator = allocator.interface();
    return desc;
}

} // namespace rakit::test
