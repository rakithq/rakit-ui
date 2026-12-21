#include "core/length_formulas.hpp"

#include "core/error.hpp"
#include "core/math_operations.hpp"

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

using Kind = FormulaStep::Kind;

// FNV-1a over the parts of the steps.
std::uint32_t hash_of(std::span<const FormulaStep> steps) noexcept {
    constexpr std::uint64_t start = 0xCBF29CE484222325U;
    constexpr std::uint64_t prime = 0x100000001B3U;
    constexpr unsigned half = 32;
    std::uint64_t key = start;
    const auto add = [&key](std::uint64_t part) noexcept {
        key = (key ^ part) * prime;
        key ^= key >> half;
    };
    for (const FormulaStep& step : steps) {
        add(static_cast<std::uint64_t>(step.kind));
        add(static_cast<std::uint64_t>(step.function));
        add(static_cast<std::uint64_t>(step.unit));
        add(step.count);
        add(std::bit_cast<std::uint64_t>(step.value));
        add(std::bit_cast<std::uint64_t>(step.percent));
    }
    return static_cast<std::uint32_t>(key);
}

double mix(double from, double goal, double progress) noexcept {
    return (from * (1.0 - progress)) + (goal * progress);
}

} // namespace

// By the bits of the numbers, so that a NaN is the same as itself.
bool FormulaStep::operator==(const FormulaStep& other) const noexcept {
    return kind == other.kind && function == other.function && unit == other.unit &&
           count == other.count &&
           std::bit_cast<std::uint64_t>(value) == std::bit_cast<std::uint64_t>(other.value) &&
           std::bit_cast<std::uint64_t>(percent) == std::bit_cast<std::uint64_t>(other.percent);
}

std::size_t FormulaStep::operand_count() const noexcept {
    switch (kind) {
    case Kind::constant:
        return 0;
    case Kind::scale:
    case Kind::negate:
        return 1;
    case Kind::multiply:
    case Kind::divide:
    case Kind::mix:
    case Kind::fixed_mix:
        return 2;
    case Kind::add:
    case Kind::function:
        return count;
    }
    return 0;
}

bool LengthFormulas::fits(std::span<const FormulaStep> steps) noexcept {
    if (steps.size() > max_steps) {
        return false;
    }
    std::size_t height = 0;
    for (const FormulaStep& step : steps) {
        height = height - step.operand_count() + 1;
        if (height > max_stack) {
            return false;
        }
    }
    return true;
}

std::expected<std::uint16_t, FormulaFailure>
LengthFormulas::add(std::span<const FormulaStep> steps) noexcept {
    if (!fits(steps)) {
        return std::unexpected(FormulaFailure::too_complex);
    }
    const std::uint32_t hash = hash_of(steps);
    std::size_t place = formulas_.size();
    for (std::size_t index = 0; index < formulas_.size(); ++index) {
        const Formula& formula = formulas_[index];
        if (formula.count == 0) {
            place = std::min(place, index);
        } else if (formula.hash == hash &&
                   std::ranges::equal(steps_.span().subspan(formula.first, formula.count), steps)) {
            return static_cast<std::uint16_t>(index + 1);
        }
    }
    if (place >= std::numeric_limits<std::uint16_t>::max()) {
        return std::unexpected(FormulaFailure::full);
    }
    if (place == formulas_.size() &&
        !formulas_.push_back(Formula{.first = 0, .count = 0, .hash = 0, .kept = false})) {
        return std::unexpected(FormulaFailure::out_of_memory);
    }
    const std::size_t first = steps_.size();
    if (!steps_.append(steps)) {
        return std::unexpected(FormulaFailure::out_of_memory);
    }
    formulas_[place] = Formula{
        .first = static_cast<std::uint32_t>(first),
        .count = static_cast<std::uint32_t>(steps.size()),
        .hash = hash,
        .kept = false,
    };
    ++used_;
    return static_cast<std::uint16_t>(place + 1);
}

std::expected<void, Error> LengthFormulas::append(const Operand& operand) noexcept {
    if (operand.formula == 0) {
        return scratch_.push_back(FormulaStep{
            .kind = Kind::constant,
            .unit = FormulaUnit::length,
            .value = operand.pixels,
            .percent = operand.percent,
        });
    }
    // The progress of the length goes into the steps, because the new
    // formula has a progress of its own.
    for (FormulaStep step : steps(operand.formula)) {
        if (step.kind == Kind::mix) {
            step.kind = Kind::fixed_mix;
            step.value = operand.progress;
        }
        if (const std::expected<void, Error> added = scratch_.push_back(step); !added) {
            return added;
        }
    }
    return {};
}

std::expected<std::uint16_t, FormulaFailure> LengthFormulas::add_mix(const Operand& from,
                                                                     const Operand& goal) noexcept {
    scratch_.clear();
    if (!append(from) || !append(goal) || !scratch_.push_back(FormulaStep{.kind = Kind::mix})) {
        return std::unexpected(FormulaFailure::out_of_memory);
    }
    return add(scratch_.span());
}

std::expected<std::uint16_t, FormulaFailure>
LengthFormulas::add_from_end(const Operand& offset) noexcept {
    constexpr double hundred = 100.0;
    scratch_.clear();
    const Operand full{.formula = 0, .progress = 0.0, .pixels = 0.0, .percent = hundred};
    if (!append(full) || !append(offset) ||
        !scratch_.push_back(FormulaStep{.kind = Kind::negate}) ||
        !scratch_.push_back(FormulaStep{.kind = Kind::add, .count = 2})) {
        return std::unexpected(FormulaFailure::out_of_memory);
    }
    return add(scratch_.span());
}

double LengthFormulas::resolve(std::uint16_t number, double progress, double basis,
                               double limit) const noexcept {
    constexpr double hundred = 100.0;
    std::array<double, max_stack> storage{};
    const std::span<double> stack(storage);
    std::size_t size = 0;
    for (const FormulaStep& step : steps(number)) {
        size -= step.operand_count();
        const std::span<const double> taken = stack.subspan(size, step.operand_count());
        double result = 0.0;
        switch (step.kind) {
        case Kind::constant:
            // With no percentage, an infinite basis must not give NaN.
            result =
                step.percent == 0.0 ? step.value : step.value + (step.percent * basis / hundred);
            break;
        case Kind::scale:
            result = taken[0] * step.value;
            break;
        case Kind::negate:
            result = -taken[0];
            break;
        case Kind::add:
            for (const double part : taken) {
                result += part;
            }
            break;
        case Kind::multiply:
            result = taken[0] * taken[1];
            break;
        case Kind::divide:
            result = taken[0] / taken[1];
            break;
        case Kind::function:
            result = apply_math(step.function, taken);
            break;
        case Kind::mix:
            result = mix(taken[0], taken[1], progress);
            break;
        case Kind::fixed_mix:
            result = mix(taken[0], taken[1], step.value);
            break;
        }
        stack[size++] = result;
    }
    const double result = stack[0];
    if (result >= -limit && result <= limit) {
        return result;
    }
    // Also 0 for NaN.
    if (result > limit) {
        return limit;
    }
    return result < -limit ? -limit : 0.0;
}

std::span<const FormulaStep> LengthFormulas::steps(std::uint16_t number) const noexcept {
    if (number == 0 || number > formulas_.size()) {
        return {};
    }
    const Formula& formula = formulas_[number - std::size_t{1}];
    return steps_.span().subspan(formula.first, formula.count);
}

void LengthFormulas::start_sweep() noexcept {
    for (Formula& formula : formulas_.span()) {
        formula.kept = false;
    }
}

void LengthFormulas::keep(std::uint16_t number) noexcept {
    if (number != 0 && number <= formulas_.size()) {
        formulas_[number - std::size_t{1}].kept = true;
    }
}

void LengthFormulas::finish_sweep() noexcept {
    order_.clear();
    if (!order_.reserve(formulas_.size())) {
        // With no memory, all formulas stay until the next sweep.
        next_sweep_ = used_ * 2;
        next_sweep_steps_ = steps_.size() * 2;
        return;
    }
    for (std::size_t index = 0; index < formulas_.size(); ++index) {
        if (formulas_[index].kept) {
            order_.push_back_within_capacity(static_cast<std::uint16_t>(index));
        } else {
            formulas_[index] = Formula{.first = 0, .count = 0, .hash = 0, .kept = false};
        }
    }
    // The steps of the formulas that stay move to the start of the list, in
    // the order that they have there.
    std::ranges::sort(order_.span(), {},
                      [this](std::uint16_t index) noexcept { return formulas_[index].first; });
    std::size_t end = 0;
    for (const std::uint16_t index : order_.span()) {
        Formula& formula = formulas_[index];
        const std::span<const FormulaStep> steps =
            steps_.span().subspan(formula.first, formula.count);
        std::ranges::copy(steps, steps_.span().subspan(end).begin());
        formula.first = static_cast<std::uint32_t>(end);
        end += formula.count;
    }
    steps_.truncate(end);
    used_ = order_.size();
    next_sweep_ = std::max(min_sweep, used_ * 2);
    next_sweep_steps_ = std::max(min_sweep_steps, end * 2);
}

} // namespace rakit::ui
