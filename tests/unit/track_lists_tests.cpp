// Unit tests of the table of the column and row lists of a document.
#include "core/host_allocator.hpp"
#include "core/length.hpp"
#include "core/track_lists.hpp"
#include "rakit_test.hpp"
#include "test_host.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <span>

using rakit::test::CountingAllocator;
using rakit::ui::HostAllocator;
using rakit::ui::Length;
using rakit::ui::pixels;
using rakit::ui::TrackListFailure;
using rakit::ui::TrackListItem;
using rakit::ui::TrackLists;
using rakit::ui::TrackSize;
using rakit::ui::TrackSizeKind;

namespace {

TrackListItem fixed_size(float size) {
    const Length length = pixels(size);
    return TrackListItem{
        .size = TrackSize{.kind = TrackSizeKind::single, .min = length, .max = length},
        .repeat_count = 0,
        .repeat_size = 0,
    };
}

// Adds a list with these sizes in px, and gives its number.
std::uint16_t add(TrackLists& lists, std::initializer_list<float> sizes) {
    lists.start();
    for (const float size : sizes) {
        CHECK(lists.add(fixed_size(size)).has_value());
    }
    const std::expected<std::uint16_t, TrackListFailure> number = lists.finish();
    CHECK(number.has_value());
    return number.value_or(0);
}

// The first size of a list, or -1 with no list.
float first_size(const TrackLists& lists, std::uint16_t number) {
    const std::span<const TrackListItem> items = lists.items(number);
    return items.empty() ? -1.0F : items.front().size.max.value;
}

} // namespace

TEST_CASE("the same list gets the same number, and another one a new number") {
    CountingAllocator counting;
    TrackLists lists{HostAllocator(counting.interface())};

    const std::uint16_t first = add(lists, {10.0F, 20.0F});
    const std::uint16_t second = add(lists, {10.0F});

    CHECK(first != 0);
    CHECK(second != 0);
    CHECK(second != first);
    CHECK(add(lists, {10.0F, 20.0F}) == first);
    CHECK(lists.size() == 2);
    CHECK(lists.items(first).size() == 2);
    CHECK(lists.items(second).size() == 1);
    CHECK(lists.items(0).empty());
    CHECK(lists.items(3).empty());
}

TEST_CASE("a list that did not end goes away when a new one starts") {
    CountingAllocator counting;
    TrackLists lists{HostAllocator(counting.interface())};

    lists.start();
    CHECK(lists.add(fixed_size(1.0F)).has_value());
    const std::uint16_t number = add(lists, {2.0F});

    CHECK(lists.items(number).size() == 1);
    CHECK(first_size(lists, number) == 2.0F);
}

TEST_CASE("a sweep removes the lists that no style uses, and the others keep their numbers") {
    CountingAllocator counting;
    TrackLists lists{HostAllocator(counting.interface())};
    const std::uint16_t first = add(lists, {1.0F, 2.0F, 3.0F});
    const std::uint16_t second = add(lists, {4.0F});
    const std::uint16_t third = add(lists, {5.0F, 6.0F});

    lists.start_sweep();
    CHECK(lists.keep(third));
    CHECK(!lists.keep(third));
    CHECK(lists.keep(second));
    CHECK(!lists.keep(0));
    lists.finish_sweep();

    CHECK(lists.size() == 2);
    CHECK(lists.items(first).empty());
    CHECK(first_size(lists, second) == 4.0F);
    CHECK(first_size(lists, third) == 5.0F);
    CHECK(lists.items(third).size() == 2);
    // A new list takes the free number.
    CHECK(add(lists, {7.0F}) == first);
    CHECK(first_size(lists, first) == 7.0F);
}

TEST_CASE("a table with many different lists asks for a sweep") {
    CountingAllocator counting;
    TrackLists lists{HostAllocator(counting.interface())};
    std::size_t count = 0;
    while (!lists.wants_sweep() && count < 10000) {
        ++count;
        add(lists, {static_cast<float>(count)});
    }
    CHECK(count == 256);
    lists.start_sweep();
    lists.finish_sweep();
    CHECK(lists.size() == 0);
    CHECK(!lists.wants_sweep());
}

TEST_CASE("a table with no number left gives an error for a new list, and finds the old ones") {
    CountingAllocator counting;
    TrackLists lists{HostAllocator(counting.interface())};
    // The number of a list has 16 bits. To compare a new list with all lists
    // takes time, so the test fills the table only one time.
    constexpr std::uint32_t most = 65535;
    for (std::uint32_t index = 1; index <= most; ++index) {
        lists.start();
        CHECK(lists.add(fixed_size(static_cast<float>(index))).has_value());
        CHECK(lists.finish().has_value());
    }
    lists.start();
    CHECK(lists.add(fixed_size(0.5F)).has_value());
    const std::expected<std::uint16_t, TrackListFailure> number = lists.finish();
    CHECK(!number.has_value());
    CHECK(number.error_or(TrackListFailure::out_of_memory) == TrackListFailure::full);
    CHECK(add(lists, {1.0F}) == 1);
}

TEST_CASE("a list with no memory gives an error and keeps the other lists") {
    CountingAllocator counting;
    TrackLists lists{HostAllocator(counting.interface())};
    const std::uint16_t number = add(lists, {1.0F});
    counting.fail_after(0);
    bool failed = false;
    lists.start();
    for (int index = 0; index < 100 && !failed; ++index) {
        failed = !lists.add(fixed_size(2.0F)).has_value();
    }
    CHECK(failed);
    lists.start();
    CHECK(first_size(lists, number) == 1.0F);
    CHECK(lists.size() == 1);
}
