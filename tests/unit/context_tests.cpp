#include "core/context.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"

#include <array>
#include <cstddef>
#include <expected>

using rakit::ui::Context;
using rakit::ui::Error;
using rakit::ui::HostAllocator;

namespace {

// A host allocator with memory for one context, or with no memory.
struct OneBlockAllocator {
    std::array<std::max_align_t, 8> block{};
    bool give_memory = true;
    int live_allocations = 0;

    static void* allocate(void* user_data, std::size_t size, std::size_t /*alignment*/,
                          rkui_memory_tag /*tag*/) {
        auto* self = static_cast<OneBlockAllocator*>(user_data);
        if (!self->give_memory || size > sizeof(self->block)) {
            return nullptr;
        }
        ++self->live_allocations;
        return self->block.data();
    }

    static void deallocate(void* user_data, void* /*memory*/, std::size_t /*size*/,
                           std::size_t /*alignment*/, rkui_memory_tag /*tag*/) {
        --static_cast<OneBlockAllocator*>(user_data)->live_allocations;
    }

    HostAllocator host_allocator() {
        return HostAllocator(
            rkui_allocator{.user_data = this, .allocate = &allocate, .deallocate = &deallocate});
    }
};

} // namespace

TEST_CASE("core context create gives out_of_memory when the host has no memory") {
    OneBlockAllocator host;
    host.give_memory = false;

    const std::expected<Context*, Error> context = Context::create(host.host_allocator());

    REQUIRE(!context);
    CHECK(context.error() == Error::out_of_memory);
    CHECK(host.live_allocations == 0);
}
