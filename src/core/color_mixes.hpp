#pragma once

#include "core/array.hpp"
#include "core/color.hpp"
#include "core/color_space.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <utility>

namespace rakit::ui {

// One step of a color-mix() with currentcolor. The steps work on a stack of
// colors, so that a color-mix() can be inside another one. The parts with no
// currentcolor are in the steps as colors.
struct ColorMixStep {
    enum class Kind : std::uint8_t {
        // Puts currentcolor on the stack.
        current,
        // Mixes `color` with the last color of the stack.
        mix_color_first,
        // Mixes the last color of the stack with `color`.
        mix_color_second,
        // Mixes the last two colors of the stack.
        mix_stack,
    };

    Kind kind = Kind::current;
    SpaceColor color{};
    ColorMix mix{};

    bool operator==(const ColorMixStep&) const = default;
};

// The color-mix() values with currentcolor of one cascade, each different
// one once. Such a value is not a color yet: an element that inherits it, or
// a transition of color, resolves it with another color. A style keeps the
// resolved color, and the number of its mix here to resolve it again.
//
// The number of a mix comes from its content, so that the same mix has the
// same number in the next cascade, where a transition compares the two
// styles. When two mixes have the same start number, the second one gets the
// next free number.
class ColorMixes {
  public:
    explicit ColorMixes(const HostAllocator& allocator) noexcept
        : steps_(allocator, RKUI_MEMORY_TAG_DOCUMENT), mixes_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {
    }

    [[nodiscard]] bool empty() const noexcept { return mixes_.empty(); }

    // Adds a step to the mix that the parser reads now.
    void add_step(const ColorMixStep& step) noexcept;

    // Ends the mix that the parser reads now, and gives its number (1 or
    // more). Gives 0 when the mix has no steps, or when there is no memory
    // or no free number.
    std::uint16_t finish() noexcept;

    // Drops the steps of the mix that the parser reads now.
    void cancel() noexcept { steps_.truncate(finished_steps_); }

    // The color of the mix `number`, which finish() gave, for the color
    // `current` of the element.
    [[nodiscard]] Color resolve(std::uint16_t number, Color current) const noexcept;

    // True when the host had no memory for a mix since the last call: the
    // cascade then fails.
    [[nodiscard]] bool take_out_of_memory() noexcept {
        return std::exchange(out_of_memory_, false);
    }

    // The number of steps of all mixes.
    [[nodiscard]] std::size_t size() const noexcept { return steps_.size(); }

  private:
    struct Mix {
        std::uint16_t number;
        std::uint32_t first;
        std::uint32_t count;
    };

    // The place of the mix `number` in mixes_, or the place where it goes.
    [[nodiscard]] std::size_t place_of(std::uint16_t number) const noexcept;
    [[nodiscard]] std::span<const ColorMixStep> steps_of(const Mix& mix) const noexcept {
        return steps_.span().subspan(mix.first, mix.count);
    }

    // The steps of all mixes, and after finished_steps_ those of the mix
    // that the parser reads now.
    Array<ColorMixStep> steps_;
    std::size_t finished_steps_ = 0;
    // In the order of the numbers.
    Array<Mix> mixes_;
    bool out_of_memory_ = false;
};

} // namespace rakit::ui
