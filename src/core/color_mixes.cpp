#include "core/color_mixes.hpp"

#include "core/color.hpp"
#include "core/color_space.hpp"
#include "core/error.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>

namespace rakit::ui {
namespace {

// FNV-1a over 64-bit parts, then the end of SplitMix64, which spreads each
// bit to the low 16 bits.
class Hash {
  public:
    void add(std::uint64_t part) noexcept {
        constexpr std::uint64_t prime = 0x100000001B3U;
        constexpr unsigned half = 32;
        key_ = (key_ ^ part) * prime;
        key_ ^= key_ >> half;
    }
    void add(double part) noexcept { add(std::bit_cast<std::uint64_t>(part)); }

    // A number from 1 to 65535.
    [[nodiscard]] std::uint16_t number() const noexcept {
        constexpr std::uint64_t first = 0xBF58476D1CE4E5B9U;
        constexpr std::uint64_t second = 0x94D049BB133111EBU;
        constexpr unsigned shift_one = 30;
        constexpr unsigned shift_two = 27;
        constexpr unsigned shift_three = 31;
        std::uint64_t key = key_;
        key = (key ^ (key >> shift_one)) * first;
        key = (key ^ (key >> shift_two)) * second;
        key ^= key >> shift_three;
        return static_cast<std::uint16_t>((key % std::numeric_limits<std::uint16_t>::max()) + 1);
    }

  private:
    std::uint64_t key_ = 0xCBF29CE484222325U;
};

std::uint16_t number_of(std::span<const ColorMixStep> steps) noexcept {
    Hash hash;
    for (const ColorMixStep& step : steps) {
        hash.add(std::uint64_t{static_cast<std::uint8_t>(step.kind)});
        hash.add(std::uint64_t{static_cast<std::uint8_t>(step.color.space)});
        for (const double value : step.color.values) {
            hash.add(value);
        }
        hash.add(step.color.alpha);
        for (const bool missing : step.color.missing) {
            hash.add(std::uint64_t{missing ? 1U : 0U});
        }
        hash.add(std::uint64_t{static_cast<std::uint8_t>(step.mix.method.space)});
        hash.add(std::uint64_t{static_cast<std::uint8_t>(step.mix.method.hue)});
        hash.add(step.mix.progress);
        hash.add(step.mix.alpha);
    }
    return hash.number();
}

} // namespace

std::size_t ColorMixes::place_of(std::uint16_t number) const noexcept {
    const std::span<const Mix> mixes = mixes_.span();
    return static_cast<std::size_t>(std::ranges::lower_bound(mixes, number, {}, &Mix::number) -
                                    mixes.begin());
}

std::expected<void, Error> ColorMixes::add_all(const ColorMixes& other) noexcept {
    if (const std::expected<void, Error> steps =
            steps_.append(other.steps_.span().first(other.finished_steps_));
        !steps) {
        return steps;
    }
    finished_steps_ = steps_.size();
    return mixes_.append(other.mixes_.span());
}

std::expected<void, Error> ColorMixes::add_step(const ColorMixStep& step) noexcept {
    return steps_.push_back(step);
}

std::expected<std::uint16_t, ColorMixFailure> ColorMixes::finish() noexcept {
    const std::span<const ColorMixStep> steps = steps_.span().subspan(finished_steps_);
    constexpr std::uint16_t last_number = std::numeric_limits<std::uint16_t>::max();
    std::uint16_t number = number_of(steps);
    std::size_t place = place_of(number);
    while (place < mixes_.size() && mixes_[place].number == number) {
        if (std::ranges::equal(steps_of(mixes_[place]), steps)) {
            cancel();
            return number;
        }
        number = number == last_number ? std::uint16_t{1} : static_cast<std::uint16_t>(number + 1);
        place = place_of(number);
    }
    if (mixes_.size() >= max_mixes) {
        cancel();
        return std::unexpected(ColorMixFailure::full);
    }
    if (!mixes_.push_back(Mix{
            .number = number,
            .first = static_cast<std::uint32_t>(finished_steps_),
            .count = static_cast<std::uint32_t>(steps.size()),
        })) {
        cancel();
        return std::unexpected(ColorMixFailure::out_of_memory);
    }
    const std::span<Mix> mixes = mixes_.span().subspan(place);
    std::ranges::rotate(mixes, mixes.end() - 1);
    finished_steps_ = steps_.size();
    return number;
}

Color ColorMixes::resolve(std::uint16_t number, Color current) const noexcept {
    const Mix& mix = mixes_[place_of(number)];
    // Each color-mix() inside another one needs one place at most.
    std::array<SpaceColor, max_mix_depth + 1> stack{};
    std::size_t count = 0;
    for (const ColorMixStep& step : steps_of(mix)) {
        if (step.kind == ColorMixStep::Kind::current) {
            stack.at(count++) = to_space_color(current);
            continue;
        }
        const SpaceColor last = stack.at(count - 1);
        switch (step.kind) {
        case ColorMixStep::Kind::mix_color_first:
            stack.at(count - 1) = mix_colors(step.color, last, step.mix);
            break;
        case ColorMixStep::Kind::mix_color_second:
            stack.at(count - 1) = mix_colors(last, step.color, step.mix);
            break;
        default:
            --count;
            stack.at(count - 1) = mix_colors(stack.at(count - 1), last, step.mix);
            break;
        }
    }
    Color color = to_color(stack[0]);
    color.legacy = false;
    return color;
}

Color ColorMixResolver::resolve(std::uint16_t number, Color current) noexcept {
    const std::size_t place =
        (std::size_t{number} + current.red + current.green + current.blue) % entry_count;
    Entry& entry = entries_.at(place);
    if (entry.number != number || entry.current != current) {
        entry = Entry{
            .number = number,
            .current = current,
            .color = mixes_->resolve(number, current),
        };
    }
    return entry.color;
}

} // namespace rakit::ui
