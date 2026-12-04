// Headless test host: the host side of the C API, for tests.
//
// It gives a context description with a counting allocator. Later tickets add
// files from memory, a fake texture interface and scripted input.
#pragma once

#include "rakit_ui.h"

#include <cstddef>

namespace rakit::test {

// A host allocator that counts allocations and checks each deallocation.
class CountingAllocator {
  public:
    CountingAllocator() noexcept = default;
    CountingAllocator(const CountingAllocator&) = delete;
    CountingAllocator& operator=(const CountingAllocator&) = delete;
    CountingAllocator(CountingAllocator&&) = delete;
    CountingAllocator& operator=(CountingAllocator&&) = delete;
    ~CountingAllocator();

    // The C API view of this allocator.
    rkui_allocator interface() noexcept;

    // Allocations that are not released yet.
    [[nodiscard]] std::size_t live_allocations() const noexcept { return live_allocations_; }
    [[nodiscard]] std::size_t live_bytes() const noexcept { return live_bytes_; }
    // All allocations since this allocator was made.
    [[nodiscard]] std::size_t total_allocations() const noexcept { return total_allocations_; }
    // Deallocations that did not match an allocation (wrong size, alignment
    // or tag, or a block that this allocator did not give), and allocations
    // with an alignment that is not a power of two.
    [[nodiscard]] std::size_t errors() const noexcept { return errors_; }

    // After `count` more successful allocations, each allocation returns null.
    void fail_after(std::size_t count) noexcept;

  private:
    static void* allocate(void* user_data, std::size_t size, std::size_t alignment,
                          rkui_memory_tag tag) noexcept;
    static void deallocate(void* user_data, void* memory, std::size_t size, std::size_t alignment,
                           rkui_memory_tag tag) noexcept;

    std::size_t live_allocations_ = 0;
    std::size_t live_bytes_ = 0;
    std::size_t total_allocations_ = 0;
    std::size_t errors_ = 0;
    bool fail_enabled_ = false;
    std::size_t allocations_before_failure_ = 0;
};

// A host for tests: owns the host side objects that a context uses.
class TestHost {
  public:
    CountingAllocator allocator;

    // A valid context description that uses the objects of this host.
    rkui_context_desc context_desc() noexcept;
};

// The number of calls to the global operator new in this program so far.
// The library must not call it: it must use the host allocator.
std::size_t global_new_calls() noexcept;

} // namespace rakit::test
