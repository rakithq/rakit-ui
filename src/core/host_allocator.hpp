#pragma once

#include "rakit_ui.h"

#include <cstddef>
#include <new> // IWYU pragma: keep (placement new in create())
#include <utility>

namespace rakit::ui {

// The memory source of a context: the allocator that the host gave. All
// memory of the library comes from here.
class HostAllocator {
  public:
    explicit HostAllocator(const rkui_allocator& allocator) noexcept : allocator_(allocator) {}

    [[nodiscard]] void* allocate(std::size_t size, std::size_t alignment,
                                 rkui_memory_tag tag) const noexcept {
        return allocator_.allocate(allocator_.user_data, size, alignment, tag);
    }

    void deallocate(void* memory, std::size_t size, std::size_t alignment,
                    rkui_memory_tag tag) const noexcept {
        allocator_.deallocate(allocator_.user_data, memory, size, alignment, tag);
    }

    // Makes a T in memory from this allocator. Returns null when there is no
    // memory.
    template <class T, class... Args>
    [[nodiscard]] T* create(rkui_memory_tag tag, Args&&... args) const noexcept {
        void* memory = allocate(sizeof(T), alignof(T), tag);
        if (memory == nullptr) {
            return nullptr;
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
    rkui_allocator allocator_;
};

} // namespace rakit::ui
