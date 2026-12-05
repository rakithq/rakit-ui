#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>

using rakit::ui::Error;
using rakit::ui::HostAllocator;

namespace {

// A host allocator with one block of memory. It records the last call.
struct StubAllocator {
    std::array<std::max_align_t, 16> block{};
    bool give_memory = true;
    int allocations = 0;
    int deallocations = 0;
    void* last_memory = nullptr;
    std::size_t last_size = 0;
    std::size_t last_alignment = 0;
    rkui_memory_tag last_tag = 0;

    static void* allocate(void* user_data, std::size_t size, std::size_t alignment,
                          rkui_memory_tag tag) {
        auto* self = static_cast<StubAllocator*>(user_data);
        ++self->allocations;
        self->last_size = size;
        self->last_alignment = alignment;
        self->last_tag = tag;
        return self->give_memory ? self->block.data() : nullptr;
    }

    static void deallocate(void* user_data, void* memory, std::size_t size, std::size_t alignment,
                           rkui_memory_tag tag) {
        auto* self = static_cast<StubAllocator*>(user_data);
        ++self->deallocations;
        self->last_memory = memory;
        self->last_size = size;
        self->last_alignment = alignment;
        self->last_tag = tag;
    }

    HostAllocator host_allocator() {
        return HostAllocator(
            rkui_allocator{.user_data = this, .allocate = &allocate, .deallocate = &deallocate});
    }
};

// An object that counts its destructor calls.
class Object {
  public:
    explicit Object(int* destroyed) noexcept : destroyed_(destroyed) {}
    ~Object() { ++*destroyed_; }
    Object(const Object&) = delete;
    Object& operator=(const Object&) = delete;
    Object(Object&&) = delete;
    Object& operator=(Object&&) = delete;

    [[nodiscard]] int value() const noexcept { return value_; }

  private:
    int* destroyed_;
    int value_ = 7;
};

} // namespace

TEST_CASE("host allocator makes an object with the size, alignment and tag of the object") {
    StubAllocator stub;
    int destroyed = 0;

    const std::expected<Object*, Error> object =
        stub.host_allocator().create<Object>(RKUI_MEMORY_TAG_CONTEXT, &destroyed);

    REQUIRE(object);
    CHECK(static_cast<void*>(*object) == stub.block.data());
    CHECK((*object)->value() == 7);
    CHECK(stub.allocations == 1);
    CHECK(stub.last_size == sizeof(Object));
    CHECK(stub.last_alignment == alignof(Object));
    CHECK(stub.last_tag == RKUI_MEMORY_TAG_CONTEXT);
}

TEST_CASE("host allocator destroys an object and gives back the same size, alignment and tag") {
    StubAllocator stub;
    int destroyed = 0;
    const HostAllocator allocator = stub.host_allocator();
    const std::expected<Object*, Error> object =
        allocator.create<Object>(RKUI_MEMORY_TAG_CONTEXT, &destroyed);
    REQUIRE(object);

    allocator.destroy(*object, RKUI_MEMORY_TAG_CONTEXT);

    CHECK(destroyed == 1);
    CHECK(stub.deallocations == 1);
    CHECK(stub.last_memory == stub.block.data());
    CHECK(stub.last_size == sizeof(Object));
    CHECK(stub.last_alignment == alignof(Object));
    CHECK(stub.last_tag == RKUI_MEMORY_TAG_CONTEXT);
}

TEST_CASE("host allocator gives out_of_memory and makes no object when the host has no memory") {
    StubAllocator stub;
    stub.give_memory = false;
    int destroyed = 0;

    const std::expected<Object*, Error> object =
        stub.host_allocator().create<Object>(RKUI_MEMORY_TAG_CONTEXT, &destroyed);

    REQUIRE(!object);
    CHECK(object.error() == Error::out_of_memory);
    CHECK(stub.allocations == 1);
    CHECK(destroyed == 0);
}

TEST_CASE("host allocator gets memory for an array with the size and alignment of the array") {
    StubAllocator stub;

    const std::expected<std::uint32_t*, Error> array =
        stub.host_allocator().allocate_array<std::uint32_t>(5, RKUI_MEMORY_TAG_CONTEXT);

    REQUIRE(array);
    CHECK(static_cast<void*>(*array) == stub.block.data());
    CHECK(stub.allocations == 1);
    CHECK(stub.last_size == 5 * sizeof(std::uint32_t));
    CHECK(stub.last_alignment == alignof(std::uint32_t));
    CHECK(stub.last_tag == RKUI_MEMORY_TAG_CONTEXT);
}

TEST_CASE("host allocator releases an array with the same size, alignment and tag") {
    StubAllocator stub;
    const HostAllocator allocator = stub.host_allocator();
    const std::expected<std::uint32_t*, Error> array =
        allocator.allocate_array<std::uint32_t>(5, RKUI_MEMORY_TAG_CONTEXT);
    REQUIRE(array);

    allocator.deallocate_array(*array, 5, RKUI_MEMORY_TAG_CONTEXT);

    CHECK(stub.deallocations == 1);
    CHECK(stub.last_memory == stub.block.data());
    CHECK(stub.last_size == 5 * sizeof(std::uint32_t));
    CHECK(stub.last_alignment == alignof(std::uint32_t));
    CHECK(stub.last_tag == RKUI_MEMORY_TAG_CONTEXT);
}

TEST_CASE("host allocator gives out_of_memory for an array larger than memory can hold") {
    StubAllocator stub;

    const std::expected<std::uint32_t*, Error> array =
        stub.host_allocator().allocate_array<std::uint32_t>(SIZE_MAX / 2, RKUI_MEMORY_TAG_CONTEXT);

    REQUIRE(!array);
    CHECK(array.error() == Error::out_of_memory);
    CHECK(stub.allocations == 0);
}

TEST_CASE("host allocator gives out_of_memory for an array when the host has no memory") {
    StubAllocator stub;
    stub.give_memory = false;

    const std::expected<std::uint32_t*, Error> array =
        stub.host_allocator().allocate_array<std::uint32_t>(5, RKUI_MEMORY_TAG_CONTEXT);

    REQUIRE(!array);
    CHECK(array.error() == Error::out_of_memory);
}
