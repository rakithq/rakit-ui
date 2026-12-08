#include "core/memory_meter.hpp"

#include "core/error.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <cstddef>
#include <expected>
#include <new>
#include <span>

namespace rakit::ui {

std::expected<rkui_allocator, Error> MemoryMeter::create(const rkui_allocator& host) noexcept {
    void* memory = host.allocate(host.user_data, sizeof(MemoryMeter), alignof(MemoryMeter),
                                 RKUI_MEMORY_TAG_CONTEXT);
    if (memory == nullptr) {
        return std::unexpected(Error::out_of_memory);
    }
    auto* meter = ::new (memory) MemoryMeter(host);
    // The meter counts its own block, as the host allocator does.
    meter->add(RKUI_MEMORY_TAG_CONTEXT, sizeof(MemoryMeter));
    return rkui_allocator{
        .user_data = meter,
        .allocate = &MemoryMeter::allocate,
        .deallocate = &MemoryMeter::deallocate,
    };
}

void MemoryMeter::destroy(const rkui_allocator& callbacks) noexcept {
    auto* meter = static_cast<MemoryMeter*>(callbacks.user_data);
    const rkui_allocator host = meter->host_;
    meter->~MemoryMeter();
    host.deallocate(host.user_data, meter, sizeof(MemoryMeter), alignof(MemoryMeter),
                    RKUI_MEMORY_TAG_CONTEXT);
}

const MemoryMeter* MemoryMeter::find(const rkui_allocator& callbacks) noexcept {
    if (callbacks.allocate != &MemoryMeter::allocate) {
        return nullptr;
    }
    return static_cast<const MemoryMeter*>(callbacks.user_data);
}

void* MemoryMeter::allocate(void* user_data, std::size_t size, std::size_t alignment,
                            rkui_memory_tag tag) noexcept {
    auto* meter = static_cast<MemoryMeter*>(user_data);
    void* memory = meter->host_.allocate(meter->host_.user_data, size, alignment, tag);
    if (memory != nullptr) {
        meter->add(tag, size);
    }
    return memory;
}

void MemoryMeter::deallocate(void* user_data, void* memory, std::size_t size, std::size_t alignment,
                             rkui_memory_tag tag) noexcept {
    auto* meter = static_cast<MemoryMeter*>(user_data);
    meter->remove(tag, size);
    meter->host_.deallocate(meter->host_.user_data, memory, size, alignment, tag);
}

void MemoryMeter::add(rkui_memory_tag tag, std::size_t size) noexcept {
    Stats& stats = std::span<Stats>(stats_)[tag];
    stats.current += size;
    stats.peak = std::max(stats.peak, stats.current);
}

void MemoryMeter::remove(rkui_memory_tag tag, std::size_t size) noexcept {
    std::span<Stats>(stats_)[tag].current -= size;
}

} // namespace rakit::ui
