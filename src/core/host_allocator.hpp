#pragma once

#include "core/error.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <expected>
#include <new> // IWYU pragma: keep (placement new in create())
#include <utility>

namespace rakit::ui {

// The memory source of a context: the allocator that the host gave. All
// memory of the library comes from here.
class HostAllocator {
  public:
    explicit HostAllocator(const rkui_allocator& allocator) noexcept : allocator_(allocator) {}

    // Makes a T in memory from this allocator. Gives Error::out_of_memory when
    // the host has no memory.
    template <class T, class... Args>
    [[nodiscard]] std::expected<T*, Error> create(rkui_memory_tag tag,
                                                  Args&&... args) const noexcept {
        void* memory = allocate(sizeof(T), alignof(T), tag);
        if (memory == nullptr) {
            return std::unexpected(Error::out_of_memory);
        }
        return ::new (memory) T(std::forward<Args>(args)...);
    }

    // Destroys a T from create() and releases its memory. Takes a copy of
    // this allocator first, so that T can own the allocator it came from.
    template <class T> void destroy(T* object, rkui_memory_tag tag) const noexcept {
        const HostAllocator self = *this;
        object->~T();
        self.deallocate(object, sizeof(T), alignof(T), tag);
    }

  private:
    // The host callbacks give null when there is no memory. Only create() and
    // destroy() call them, and create() changes null to an Error.
    [[nodiscard]] void* allocate(std::size_t size, std::size_t alignment,
                                 rkui_memory_tag tag) const noexcept {
        return allocator_.allocate(allocator_.user_data, size, alignment, tag);
    }

    void deallocate(void* memory, std::size_t size, std::size_t alignment,
                    rkui_memory_tag tag) const noexcept {
        allocator_.deallocate(allocator_.user_data, memory, size, alignment, tag);
    }

    rkui_allocator allocator_;
};

} // namespace rakit::ui
