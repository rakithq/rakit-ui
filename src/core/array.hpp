#pragma once

#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstring>
#include <expected>
#include <span>
#include <type_traits>
#include <utility>

namespace rakit::ui {

// A growable array in memory from the host allocator. T must be trivial, so
// that the array can move its items with memcpy.
template <class T> class Array {
    static_assert(std::is_trivially_copyable_v<T> && std::is_trivially_destructible_v<T>);

  public:
    Array(const HostAllocator& allocator, rkui_memory_tag tag) noexcept
        : allocator_(allocator), tag_(tag) {}
    ~Array() { release(); }
    Array(const Array&) = delete;
    Array& operator=(const Array&) = delete;
    Array(Array&& other) noexcept
        : allocator_(other.allocator_), tag_(other.tag_),
          items_(std::exchange(other.items_, nullptr)), size_(std::exchange(other.size_, 0)),
          capacity_(std::exchange(other.capacity_, 0)) {}
    Array& operator=(Array&& other) noexcept {
        if (this != &other) {
            release();
            allocator_ = other.allocator_;
            tag_ = other.tag_;
            items_ = std::exchange(other.items_, nullptr);
            size_ = std::exchange(other.size_, 0);
            capacity_ = std::exchange(other.capacity_, 0);
        }
        return *this;
    }

    // Makes the capacity at least `capacity`. The items stay.
    std::expected<void, Error> reserve(std::size_t capacity) noexcept {
        if (capacity <= capacity_) {
            return {};
        }
        const std::expected<T*, Error> items = allocator_.allocate_array<T>(capacity, tag_);
        if (!items) {
            return std::unexpected(items.error());
        }
        if (size_ != 0) {
            std::memcpy(*items, items_, size_ * sizeof(T));
        }
        release();
        items_ = *items;
        capacity_ = capacity;
        return {};
    }

    // Makes room for one more item. Doubles the capacity when it is full, so
    // that a series of calls allocates only a few times.
    std::expected<void, Error> reserve_one_more() noexcept {
        if (size_ < capacity_) {
            return {};
        }
        return reserve(capacity_ == 0 ? minimum_capacity : capacity_ * 2);
    }

    // Makes room for `count` more items. When they do not fit, doubles the
    // capacity at least, so that a series of calls allocates only a few
    // times: a reserve() of the exact size each time copies all items again
    // at each call.
    std::expected<void, Error> reserve_more(std::size_t count) noexcept {
        const std::size_t needed = size_ + count;
        if (needed <= capacity_) {
            return {};
        }
        return reserve(needed > capacity_ * 2 ? needed : capacity_ * 2);
    }

    std::expected<void, Error> push_back(const T& item) noexcept {
        if (const std::expected<void, Error> reserved = reserve_one_more(); !reserved) {
            return reserved;
        }
        items_[size_] = item;
        ++size_;
        return {};
    }

    // Adds all `items` at the end.
    std::expected<void, Error> append(std::span<const T> items) noexcept {
        if (items.empty()) {
            return {};
        }
        if (const std::expected<void, Error> reserved = reserve_more(items.size()); !reserved) {
            return reserved;
        }
        std::memcpy(items_ + size_, items.data(), items.size() * sizeof(T));
        size_ += items.size();
        return {};
    }

    // Adds an item when the capacity has room for it, with no allocation.
    // Does nothing when it has no room: use it only where the caller reserved
    // enough room before.
    void push_back_within_capacity(const T& item) noexcept {
        if (size_ < capacity_) {
            items_[size_] = item;
            ++size_;
        }
    }

    // Adds all `items` when the capacity has room for them, with no
    // allocation. Does nothing when it has no room.
    void append_within_capacity(std::span<const T> items) noexcept {
        if (!items.empty() && items.size() <= capacity_ - size_) {
            std::memcpy(items_ + size_, items.data(), items.size() * sizeof(T));
            size_ += items.size();
        }
    }

    // Adds `count` items when the capacity has room for them, with no
    // allocation, and gives them. They have no value: the caller writes each
    // of them. Gives an empty span when it has no room.
    [[nodiscard]] std::span<T> add_within_capacity(std::size_t count) noexcept {
        if (count > capacity_ - size_) {
            return {};
        }
        const std::span<T> items(items_ + size_, count);
        size_ += count;
        return items;
    }

    // Removes the first item that is equal to `item`, and moves the items
    // after it one place to the front. Does nothing when no item is equal.
    void erase_first(const T& item) noexcept {
        for (std::size_t index = 0; index < size_; ++index) {
            if (items_[index] == item) {
                std::memmove(items_ + index, items_ + index + 1, (size_ - index - 1) * sizeof(T));
                --size_;
                return;
            }
        }
    }

    // Puts `items` in the place of the items from `first` to `last` (not
    // included), and moves the items after them. On failure, the array stays
    // as it was.
    std::expected<void, Error> replace(std::size_t first, std::size_t last,
                                       std::span<const T> items) noexcept {
        if (first > last || last > size_) {
            return std::unexpected(Error::invalid_argument);
        }
        const std::size_t removed = last - first;
        if (items.size() > removed) {
            if (const std::expected<void, Error> reserved = reserve_more(items.size() - removed);
                !reserved) {
                return reserved;
            }
        }
        if (items.size() != removed && last < size_) {
            std::memmove(items_ + first + items.size(), items_ + last, (size_ - last) * sizeof(T));
        }
        if (!items.empty()) {
            std::memcpy(items_ + first, items.data(), items.size() * sizeof(T));
        }
        size_ = size_ - removed + items.size();
        return {};
    }

    // Removes the items from `size` to the end. Does nothing when `size` is
    // not smaller than the size.
    void truncate(std::size_t size) noexcept { size_ = size < size_ ? size : size_; }

    // Removes all items, and keeps the memory for the next items.
    void clear() noexcept { size_ = 0; }

    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
    [[nodiscard]] T* data() noexcept { return items_; }
    [[nodiscard]] const T* data() const noexcept { return items_; }
    [[nodiscard]] T& operator[](std::size_t index) noexcept { return items_[index]; }
    [[nodiscard]] const T& operator[](std::size_t index) const noexcept { return items_[index]; }
    [[nodiscard]] std::span<T> span() noexcept { return {items_, size_}; }
    [[nodiscard]] std::span<const T> span() const noexcept { return {items_, size_}; }

  private:
    static constexpr std::size_t minimum_capacity = 8;

    void release() noexcept {
        if (items_ != nullptr) {
            allocator_.deallocate_array(items_, capacity_, tag_);
            items_ = nullptr;
        }
    }

    HostAllocator allocator_;
    rkui_memory_tag tag_;
    T* items_ = nullptr;
    std::size_t size_ = 0;
    std::size_t capacity_ = 0;
};

} // namespace rakit::ui
