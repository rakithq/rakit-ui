#include "core/length_formulas.hpp"

#include "core/error.hpp"
#include "core/math.hpp"
#include "core/math_operations.hpp"
#include "core/track_lists.hpp"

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

// A hash of what have_same_functions() compares.
std::uint32_t shape_of(std::span<const FormulaStep> steps) noexcept {
    constexpr std::uint32_t start = 0x811C9DC5U;
    constexpr std::uint32_t prime = 0x01000193U;
    std::uint32_t key = start;
    for (const FormulaStep& step : steps) {
        key = (key ^ static_cast<std::uint32_t>(step.kind)) * prime;
        key = (key ^ static_cast<std::uint32_t>(step.function)) * prime;
        key = (key ^ static_cast<std::uint32_t>(step.unit)) * prime;
        key = (key ^ step.count) * prime;
    }
    return key;
}

// How far two numbers are from each other: 0 for the same infinite number.
double distance_of(double left, double right) noexcept {
    if (left == right) {
        return 0.0;
    }
    const double distance = size_of(left - right);
    return is_nan(distance) ? std::numeric_limits<double>::infinity() : distance;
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
        return 2;
    case Kind::add:
    case Kind::function:
        return count;
    }
    return 0;
}

std::size_t start_of_part(std::span<const FormulaStep> steps, std::size_t end) noexcept {
    std::size_t missing = 1;
    while (missing > 0) {
        --end;
        missing = missing - 1 + steps[end].operand_count();
    }
    return end;
}

bool LengthFormulas::fits(std::span<const FormulaStep> steps) noexcept {
    return fits(steps, max_steps, max_stack);
}

bool LengthFormulas::fits(std::span<const FormulaStep> steps, std::size_t step_limit,
                          std::size_t stack_limit) noexcept {
    if (steps.size() > step_limit) {
        return false;
    }
    std::size_t height = 0;
    for (const FormulaStep& step : steps) {
        height = height - step.operand_count() + 1;
        if (height > stack_limit) {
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
    return find_or_add(steps);
}

std::expected<std::uint16_t, FormulaFailure>
LengthFormulas::find_or_add(std::span<const FormulaStep> steps) noexcept {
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
    if (place >= max_formulas) {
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
    const std::span<const FormulaStep> all = steps(operand.formula);
    return all.back().kind == Kind::mix ? append_sum(operand) : scratch_.append(all);
}

// Appends the mix `operand` as px and a percentage plus each value times its
// weight.
std::expected<void, Error> LengthFormulas::append_sum(const Operand& operand) noexcept {
    terms_.clear();
    values_.clear();
    Constant constant;
    const std::span<const FormulaStep> all = steps(operand.formula);
    // From the last step to the first one, each step gives a weight to its
    // operands. The last operand is the next one to read.
    std::array<double, max_mix_stack> storage{};
    const std::span<double> weights(storage);
    std::size_t size = 0;
    weights[size++] = 1.0;
    std::size_t end = all.size();
    while (size > 0) {
        const double weight = weights[--size];
        const FormulaStep& step = all[--end];
        switch (step.kind) {
        case Kind::constant:
            constant.pixels += weight * step.value;
            constant.percent += weight * step.percent;
            break;
        case Kind::scale:
            weights[size++] = weight * step.value;
            break;
        case Kind::negate:
            weights[size++] = -weight;
            break;
        case Kind::add:
            for (std::uint32_t part = 0; part < step.count; ++part) {
                weights[size++] = weight;
            }
            break;
        case Kind::mix:
            weights[size++] = weight * (1.0 - operand.progress);
            weights[size++] = weight * operand.progress;
            break;
        case Kind::multiply:
        case Kind::divide:
        case Kind::function: {
            const std::size_t last = end + 1;
            end = start_of_part(all, last);
            if (const std::expected<void, Error> added =
                    add_term(all.subspan(end, last - end), weight);
                !added) {
                return added;
            }
            break;
        }
        }
    }
    while (sum_steps() > max_steps && join_nearest_terms()) {
    }

    if (const std::expected<void, Error> added = scratch_.push_back(FormulaStep{
            .kind = Kind::constant,
            .unit = FormulaUnit::length,
            .value = constant.pixels,
            .percent = constant.percent,
        });
        !added) {
        return added;
    }
    for (std::size_t index = terms_.size(); index-- > 0;) {
        const Term& term = terms_[index];
        if (!scratch_.append(values_.span().subspan(term.first, term.count)) ||
            !scratch_.push_back(FormulaStep{.kind = Kind::scale, .value = term.weight}) ||
            !scratch_.push_back(FormulaStep{.kind = Kind::add, .count = 2})) {
            return std::unexpected(Error::out_of_memory);
        }
    }
    return {};
}

// Adds a value to the terms, or its weight to the term of the same value.
std::expected<void, Error> LengthFormulas::add_term(std::span<const FormulaStep> value,
                                                    double weight) noexcept {
    // A smaller weight changes no pixel.
    constexpr double min_weight = 1e-9;
    if (weight > -min_weight && weight < min_weight) {
        return {};
    }
    for (Term& term : terms_.span()) {
        if (std::ranges::equal(values_.span().subspan(term.first, term.count), value)) {
            term.weight += weight;
            return {};
        }
    }
    const Term term{
        .first = values_.size(),
        .count = value.size(),
        .weight = weight,
        .shape = shape_of(value),
    };
    if (const std::expected<void, Error> added = values_.append(value); !added) {
        return added;
    }
    return terms_.push_back(term);
}

// The number of steps that append_sum() writes.
std::size_t LengthFormulas::sum_steps() const noexcept {
    std::size_t count = 1;
    for (const Term& term : terms_.span()) {
        count += term.count + 2;
    }
    return count;
}

// True when two values are different only in their numbers.
bool LengthFormulas::have_same_functions(const Term& first, const Term& second) const noexcept {
    if (first.shape != second.shape) {
        return false;
    }
    return std::ranges::equal(values_.span().subspan(first.first, first.count),
                              values_.span().subspan(second.first, second.count),
                              [](const FormulaStep& left, const FormulaStep& right) noexcept {
                                  return left.kind == right.kind &&
                                         left.function == right.function &&
                                         left.unit == right.unit && left.count == right.count;
                              });
}

// About how much the sum changes when two terms with the same functions become
// one, in px: more when their numbers are far from each other, and when both
// have a large weight.
double LengthFormulas::join_cost(const Term& first, const Term& second) const noexcept {
    // The size of the basis is not known here: 1% counts as 10px.
    constexpr double pixels_per_percent = 10.0;
    double distance = 0.0;
    for (std::size_t step = 0; step < first.count; ++step) {
        const FormulaStep& left = values_[first.first + step];
        const FormulaStep& right = values_[second.first + step];
        distance += distance_of(left.value, right.value) +
                    (distance_of(left.percent, right.percent) * pixels_per_percent);
    }
    return distance * first.weight * second.weight / size_of(first.weight + second.weight);
}

// Joins two terms with the same functions, the two that change the sum the
// least: they have small weights, or numbers that are almost the same. Gives
// false when there are no two such terms.
bool LengthFormulas::join_nearest_terms() noexcept {
    // Compares each term with only a few older ones, which keeps the work
    // small: the values of a movement are near the ones just before.
    constexpr int max_compared = 8;
    double least = std::numeric_limits<double>::infinity();
    std::size_t kept = 0;
    std::size_t joined = 0;
    for (std::size_t index = 0; index < terms_.size(); ++index) {
        const Term& newer = terms_[index];
        int compared = 0;
        for (std::size_t next = index + 1; next < terms_.size() && compared < max_compared;
             ++next) {
            const Term& older = terms_[next];
            if ((older.weight < 0.0) != (newer.weight < 0.0) ||
                !have_same_functions(newer, older)) {
                continue;
            }
            ++compared;
            const double cost = join_cost(newer, older);
            // At the same cost, the older terms.
            if (cost <= least) {
                least = cost;
                kept = index;
                joined = next;
            }
        }
    }
    if (joined == 0) {
        return false;
    }
    Term& term = terms_[kept];
    const Term other = terms_[joined];
    const double weight = term.weight + other.weight;
    const double share = other.weight / weight;
    for (std::size_t step = 0; step < term.count; ++step) {
        FormulaStep& value = values_[term.first + step];
        const FormulaStep& other_value = values_[other.first + step];
        value.value = mix(value.value, other_value.value, share);
        value.percent = mix(value.percent, other_value.percent, share);
    }
    term.weight = weight;
    const std::span<Term> rest = terms_.span().subspan(joined);
    std::ranges::copy(rest.subspan(1), rest.begin());
    terms_.truncate(terms_.size() - 1);
    return true;
}

std::expected<std::uint16_t, FormulaFailure> LengthFormulas::add_mix(const Operand& from,
                                                                     const Operand& goal) noexcept {
    scratch_.clear();
    if (!append(from) || !append(goal) || !scratch_.push_back(FormulaStep{.kind = Kind::mix})) {
        return std::unexpected(FormulaFailure::out_of_memory);
    }
    if (!fits(scratch_.span(), max_mix_steps, max_mix_stack)) {
        return std::unexpected(FormulaFailure::too_complex);
    }
    return find_or_add(scratch_.span());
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
    return find_or_add(scratch_.span());
}

double LengthFormulas::resolve(std::uint16_t number, double progress, double basis,
                               double limit) const noexcept {
    constexpr double hundred = 100.0;
    std::array<double, max_mix_stack> storage{};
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
    track_lists_.start_sweep();
}

void LengthFormulas::keep(std::uint16_t number) noexcept {
    if (number != 0 && number <= formulas_.size()) {
        formulas_[number - std::size_t{1}].kept = true;
    }
}

void LengthFormulas::keep_tracks(std::uint16_t number) noexcept {
    if (track_lists_.keep(number)) {
        for (const TrackListItem& item : track_lists_.items(number)) {
            keep(item.size.min.formula);
            keep(item.size.max.formula);
        }
    }
}

void LengthFormulas::finish_sweep() noexcept {
    track_lists_.finish_sweep();
    order_.clear();
    if (!order_.reserve(formulas_.size())) {
        // With no memory, all formulas stay until the next sweep.
        next_sweep_ = std::min(used_ * 2, max_formulas);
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
    next_sweep_ = std::clamp(used_ * 2, min_sweep, max_formulas);
    next_sweep_steps_ = std::max(min_sweep_steps, end * 2);
}

} // namespace rakit::ui
