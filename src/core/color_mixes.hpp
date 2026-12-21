#pragma once

#include "core/array.hpp"
#include "core/color.hpp"
#include "core/color_space.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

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

// Why ColorMixes did not keep a mix.
enum class ColorMixFailure : std::uint8_t {
    out_of_memory,
    // The table has max_mixes mixes.
    full,
};

// The color-mix() values with currentcolor of one cascade, each different
// one once. Such a value is not a color yet: an element that inherits it, or
// a transition of color, resolves it with another color. A style keeps the
// resolved color, and the number of its mix here to resolve it again.
//
// The number of a mix comes from its content, so that the same mix has the
// same number in the next cascade, where a transition compares the two
// styles. When two mixes have the same start number, the second one gets the
// next free number. Such a number depends on the mixes before it, so a
// cascade that gets numbers of another cascade starts with its mixes (see
// add_all()).
class ColorMixes {
  public:
    // The limit of one table: half of the numbers, so that a free number is
    // always near and a search is short.
    static constexpr std::size_t max_mixes = 32767;

    explicit ColorMixes(const HostAllocator& allocator) noexcept
        : steps_(allocator, RKUI_MEMORY_TAG_DOCUMENT), mixes_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {
    }

    [[nodiscard]] bool empty() const noexcept { return mixes_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return mixes_.size(); }

    // Adds the mixes of `other`, with the same numbers. This table is empty.
    std::expected<void, Error> add_all(const ColorMixes& other) noexcept;

    // Adds a step to the mix that the parser reads now.
    std::expected<void, Error> add_step(const ColorMixStep& step) noexcept;

    // Ends the mix that the parser reads now, which has a step, and gives its
    // number (1 or more). After a failure, the table does not have the mix.
    std::expected<std::uint16_t, ColorMixFailure> finish() noexcept;

    // Drops the steps of the mix that the parser reads now.
    void cancel() noexcept { steps_.truncate(finished_steps_); }

    // The color of the mix `number`, which finish() gave, for the color
    // `current` of the element.
    [[nodiscard]] Color resolve(std::uint16_t number, Color current) const noexcept;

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
};

// Resolves the mixes of one table, and keeps the last results. Many elements
// have the same mix with the same color, and a transition resolves the mixes
// of all elements in each frame: then each different one needs its
// conversions between the color spaces only once.
class ColorMixResolver {
  public:
    // `mixes` must live longer than the resolver, and keep the content of
    // each number.
    explicit ColorMixResolver(const ColorMixes& mixes) noexcept : mixes_(&mixes) {}

    // True when the table has no mix.
    [[nodiscard]] bool empty() const noexcept { return mixes_->empty(); }

    // The same as ColorMixes::resolve().
    Color resolve(std::uint16_t number, Color current) noexcept;

  private:
    // A result. The number 0 is no mix, so an empty place has no match.
    struct Entry {
        std::uint16_t number = 0;
        Color current;
        Color color;
    };

    static constexpr std::size_t entry_count = 64;

    const ColorMixes* mixes_;
    std::array<Entry, entry_count> entries_{};
};

} // namespace rakit::ui
