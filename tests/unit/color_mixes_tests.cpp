// Unit tests of the table of the color-mix() values with currentcolor: steps
// in, numbers and colors out.
#include "core/color.hpp"
#include "core/color_mixes.hpp"
#include "core/color_space.hpp"
#include "core/host_allocator.hpp"
#include "rakit_test.hpp"
#include "test_host.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <vector>

using rakit::test::CountingAllocator;
using rakit::ui::Color;
using rakit::ui::ColorMix;
using rakit::ui::ColorMixes;
using rakit::ui::ColorMixFailure;
using rakit::ui::ColorMixResolver;
using rakit::ui::ColorMixStep;
using rakit::ui::ColorSpace;
using rakit::ui::HostAllocator;
using rakit::ui::HueMethod;
using rakit::ui::MixMethod;

namespace {

constexpr MixMethod srgb_mix{.space = ColorSpace::srgb, .hue = HueMethod::shorter};
constexpr Color white{.red = 255, .green = 255, .blue = 255, .alpha = 255};

// Adds color-mix(in srgb, currentcolor, color) with a color that is
// different for each `number` up to 2^16.
std::expected<std::uint16_t, ColorMixFailure> add_mix(ColorMixes& mixes, std::size_t number) {
    const Color color{
        .red = static_cast<std::uint8_t>(number / 256),
        .green = static_cast<std::uint8_t>(number % 256),
        .blue = 0,
        .alpha = 255,
    };
    const bool added =
        mixes.add_step(ColorMixStep()) && mixes.add_step(ColorMixStep{
                                              .kind = ColorMixStep::Kind::mix_color_second,
                                              .color = to_space_color(color),
                                              .mix =
                                                  ColorMix{
                                                      .method = srgb_mix,
                                                      // Only the second color.
                                                      .progress = 1.0,
                                                      .alpha = 1.0,
                                                  },
                                          });
    if (!added) {
        return std::unexpected(ColorMixFailure::out_of_memory);
    }
    return mixes.finish();
}

bool has_color_of(Color color, std::size_t number) {
    return color.red == number / 256 && color.green == number % 256 && color.blue == 0;
}

} // namespace

TEST_CASE("each color-mix() of a full table keeps its number and its color") {
    // A full table has many mixes with the same start number, and one that
    // goes from the last number to the first one.
    CountingAllocator memory;
    ColorMixes mixes{HostAllocator(memory.interface())};
    std::vector<std::uint16_t> numbers;
    for (std::size_t index = 0; index < ColorMixes::max_mixes; ++index) {
        const std::expected<std::uint16_t, ColorMixFailure> number = add_mix(mixes, index);
        REQUIRE(number);
        numbers.push_back(*number);
    }

    const std::expected<std::uint16_t, ColorMixFailure> one_more =
        add_mix(mixes, ColorMixes::max_mixes);

    REQUIRE(!one_more);
    CHECK(one_more.error() == ColorMixFailure::full);
    std::size_t wrong = 0;
    for (std::size_t index = 0; index < numbers.size(); ++index) {
        const std::expected<std::uint16_t, ColorMixFailure> again = add_mix(mixes, index);
        const bool right = again == numbers.at(index) && numbers.at(index) != 0 &&
                           has_color_of(mixes.resolve(numbers.at(index), white), index);
        wrong += right ? 0U : 1U;
    }
    CHECK(wrong == 0);
}

TEST_CASE("a table with the mixes of another table has the same numbers") {
    CountingAllocator memory;
    ColorMixes first{HostAllocator(memory.interface())};
    std::vector<std::uint16_t> numbers;
    for (std::size_t index = 0; index < 2000; ++index) {
        const std::expected<std::uint16_t, ColorMixFailure> number = add_mix(first, index);
        REQUIRE(number);
        numbers.push_back(*number);
    }
    ColorMixes second{HostAllocator(memory.interface())};

    REQUIRE(second.add_all(first));

    // The other direction: the numbers do not come from the order.
    std::size_t wrong = 0;
    for (std::size_t index = numbers.size(); index-- > 0;) {
        wrong += add_mix(second, index) == numbers.at(index) ? 0U : 1U;
    }
    CHECK(wrong == 0);
}

TEST_CASE("a color-mix() resolver gives the colors of its table") {
    // More different results than the resolver keeps, two times.
    CountingAllocator memory;
    ColorMixes mixes{HostAllocator(memory.interface())};
    std::vector<std::uint16_t> numbers;
    for (std::size_t index = 0; index < 100; ++index) {
        REQUIRE(mixes.add_step(ColorMixStep()));
        REQUIRE(mixes.add_step(ColorMixStep{
            .kind = ColorMixStep::Kind::mix_color_second,
            .color = to_space_color(white),
            .mix =
                ColorMix{
                    .method = srgb_mix,
                    .progress = static_cast<double>(index) / 100.0,
                    .alpha = 1.0,
                },
        }));
        const std::expected<std::uint16_t, ColorMixFailure> number = mixes.finish();
        REQUIRE(number);
        numbers.push_back(*number);
    }
    ColorMixResolver resolver(mixes);

    std::size_t wrong = 0;
    for (int round = 0; round < 2; ++round) {
        for (const std::uint8_t red : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{200}}) {
            // The same sum of the channels must not give the same result.
            for (const Color current : {
                     Color{.red = red, .green = 0, .blue = 0, .alpha = 255},
                     Color{.red = 0, .green = red, .blue = 0, .alpha = 255},
                     Color{.red = 0, .green = red, .blue = 0, .alpha = 100},
                 }) {
                for (const std::uint16_t number : numbers) {
                    wrong += resolver.resolve(number, current) == mixes.resolve(number, current)
                                 ? 0U
                                 : 1U;
                }
            }
        }
    }
    CHECK(wrong == 0);
}
