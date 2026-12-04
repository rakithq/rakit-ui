#pragma once

#include "core/host_allocator.hpp"

namespace rakit::ui {

// All state of the library for one host. There is no global state.
class Context {
  public:
    // Makes a context in memory from `allocator`. Returns null when there is
    // no memory.
    static Context* create(const HostAllocator& allocator) noexcept;
    // Destroys a context and releases its memory.
    static void destroy(Context* context) noexcept;

    // Use create() and destroy(), so that the memory comes from the host.
    explicit Context(const HostAllocator& allocator) noexcept : allocator_(allocator) {}
    ~Context() = default;
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
    Context(Context&&) = delete;
    Context& operator=(Context&&) = delete;

    [[nodiscard]] const HostAllocator& allocator() const noexcept { return allocator_; }

  private:
    HostAllocator allocator_;
};

} // namespace rakit::ui
