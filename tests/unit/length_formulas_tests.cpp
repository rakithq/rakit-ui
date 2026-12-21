// Unit tests of the table of the length formulas of a document: steps in,
// numbers and px out.
#include "core/host_allocator.hpp"
#include "core/length_formulas.hpp"
#include "core/math_operations.hpp"
#include "rakit_test.hpp"
#include "test_host.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <utility>
#include <vector>

using rakit::test::CountingAllocator;
using rakit::ui::FormulaFailure;
using rakit::ui::FormulaStep;
using rakit::ui::FormulaUnit;
using rakit::ui::HostAllocator;
using rakit::ui::LengthFormulas;
using rakit::ui::MathFunction;

namespace {

constexpr double limit = 1e6;

FormulaStep length(double pixels, double percent = 0.0) {
    return FormulaStep{
        .kind = FormulaStep::Kind::constant,
        .unit = FormulaUnit::length,
        .value = pixels,
        .percent = percent,
    };
}

// The steps of min(`percent`%, `pixels`px).
std::array<FormulaStep, 3> smaller_of(double percent, double pixels) {
    return {
        length(0.0, percent),
        length(pixels),
        FormulaStep{
            .kind = FormulaStep::Kind::function,
            .function = MathFunction::min,
            .count = 2,
        },
    };
}

std::uint16_t add(LengthFormulas& formulas, double percent, double pixels) {
    const std::expected<std::uint16_t, FormulaFailure> number =
        formulas.add(smaller_of(percent, pixels));
    CHECK(number.has_value());
    return number.value_or(0);
}

} // namespace

TEST_CASE("the same formula gets the same number, and another one a new number") {
    CountingAllocator counting;
    LengthFormulas formulas{HostAllocator(counting.interface())};

    const std::uint16_t first = add(formulas, 100.0, 300.0);
    const std::uint16_t second = add(formulas, 100.0, 200.0);

    CHECK(first != 0);
    CHECK(second != first);
    CHECK(add(formulas, 100.0, 300.0) == first);
    CHECK(formulas.size() == 2);
    CHECK(formulas.resolve(first, 0.0, 400.0, limit) == 300.0);
    CHECK(formulas.resolve(first, 0.0, 250.0, limit) == 250.0);
    CHECK(formulas.resolve(second, 0.0, 400.0, limit) == 200.0);
    CHECK(formulas.resolve(0, 0.0, 400.0, limit) == 0.0);
}

TEST_CASE("a formula gives 0 for NaN and the limit for a larger size") {
    CountingAllocator counting;
    LengthFormulas formulas{HostAllocator(counting.interface())};
    constexpr double infinity = std::numeric_limits<double>::infinity();
    const std::array<FormulaStep, 3> quotient = {
        length(0.0, 100.0),
        length(0.0, 1.0),
        FormulaStep{.kind = FormulaStep::Kind::divide},
    };

    const auto large = formulas.add(smaller_of(1e300, infinity));
    const auto small = formulas.add(smaller_of(-1e300, 0.0));
    const auto divided = formulas.add(quotient);

    REQUIRE((large.has_value() && small.has_value() && divided.has_value()));
    CHECK(formulas.resolve(*large, 0.0, 1e300, limit) == limit);
    CHECK(formulas.resolve(*small, 0.0, 400.0, limit) == -limit);
    // 0 / 0.
    CHECK(formulas.resolve(*divided, 0.0, 0.0, limit) == 0.0);
}

TEST_CASE("a formula with no percentage does not change with an infinite basis") {
    CountingAllocator counting;
    LengthFormulas formulas{HostAllocator(counting.interface())};
    const std::uint16_t number = add(formulas, 0.0, -30.0);

    CHECK(formulas.resolve(number, 0.0, std::numeric_limits<double>::infinity(), limit) == -30.0);
}

TEST_CASE("a mix of two formulas goes from one to the other, and can start another mix") {
    CountingAllocator counting;
    LengthFormulas formulas{HostAllocator(counting.interface())};
    const std::uint16_t wide = add(formulas, 100.0, 300.0);
    const std::uint16_t narrow = add(formulas, 100.0, 100.0);

    const auto mixed =
        formulas.add_mix({.formula = wide, .progress = 0.0, .pixels = 0.0, .percent = 0.0},
                         {.formula = narrow, .progress = 0.0, .pixels = 0.0, .percent = 0.0});
    REQUIRE(mixed.has_value());
    CHECK(formulas.resolve(*mixed, 0.0, 400.0, limit) == 300.0);
    CHECK(formulas.resolve(*mixed, 0.25, 400.0, limit) == 250.0);
    CHECK(formulas.resolve(*mixed, 1.0, 400.0, limit) == 100.0);

    // From the mix at 0.5, which stays at 200 px, to 50 px plus 10%.
    const auto again =
        formulas.add_mix({.formula = *mixed, .progress = 0.5, .pixels = 0.0, .percent = 0.0},
                         {.formula = 0, .progress = 0.0, .pixels = 50.0, .percent = 10.0});
    REQUIRE(again.has_value());
    CHECK(formulas.resolve(*again, 0.0, 400.0, limit) == 200.0);
    CHECK(formulas.resolve(*again, 0.5, 400.0, limit) == 145.0);
    CHECK(formulas.resolve(*again, 1.0, 400.0, limit) == 90.0);
}

// Starts a transition to a new goal `count` times, each at the progress
// `progress` of the one before, and compares its start with the exact value.
// Gives the steps of the last formula.
static std::size_t restart(LengthFormulas& formulas, std::size_t count, double progress,
                           double (*goal_of)(std::size_t)) {
    constexpr double basis = 1000.0;
    LengthFormulas::Operand from{.formula = 0, .progress = 0.0, .pixels = 0.0, .percent = 0.0};
    double exact = 0.0;
    std::size_t wrong = 0;
    for (std::size_t index = 0; index < count; ++index) {
        const double goal = goal_of(index);
        const auto mixed = formulas.add_mix(from, {
                                                      .formula = add(formulas, 100.0, goal),
                                                      .progress = 0.0,
                                                      .pixels = 0.0,
                                                      .percent = 0.0,
                                                  });
        if (!mixed) {
            CHECK(mixed.has_value());
            return 0;
        }
        const double start = formulas.resolve(*mixed, 0.0, basis, limit);
        wrong += start < exact - 0.001 || start > exact + 0.001 ? 1 : 0;
        from = {.formula = *mixed, .progress = progress, .pixels = 0.0, .percent = 0.0};
        exact += (std::min(goal, basis) - exact) * progress;
    }
    CHECK(wrong == 0);
    return formulas.steps(from.formula).size();
}

TEST_CASE("a transition can start again and again to other formulas, with no jump") {
    for (const double progress : {0.03, 0.2, -0.001, 1.05}) {
        CountingAllocator counting;
        LengthFormulas formulas{HostAllocator(counting.interface())};

        const std::size_t steps = restart(formulas, 1000, progress, [](std::size_t index) {
            return 10.0 + static_cast<double>(index % 300);
        });

        CHECK(steps < LengthFormulas::max_steps * 2);
    }
}

TEST_CASE("a transition that starts again to formulas with different functions stays exact") {
    constexpr double basis = 400.0;
    constexpr std::array functions = {MathFunction::min, MathFunction::max, MathFunction::hypot};
    // How much of a transition runs before the next one starts: 16 ms of 0.5 s
    // and of 3 s.
    using Case = std::pair<double, double>;
    constexpr std::array<Case, 2> cases = {
        {
            {0.032, 0.1},
            {0.0053, 1.0},
        },
    };
    for (const auto& [progress, tolerance] : cases) {
        CountingAllocator counting;
        LengthFormulas formulas{HostAllocator(counting.interface())};
        LengthFormulas::Operand from{.formula = 0, .progress = 0.0, .pixels = 0.0, .percent = 0.0};
        double exact = 0.0;
        double error = 0.0;
        // A simple generator, so that each run has the same goals.
        std::uint32_t state = 1;
        const auto next = [&state](std::size_t count) {
            state = (state * 1103515245U) + 12345U;
            return static_cast<std::size_t>(state >> 16U) % count;
        };
        for (int index = 0; index < 1500; ++index) {
            const MathFunction function = functions.at(next(functions.size()));
            const auto percent = static_cast<double>(next(101));
            const auto pixels = static_cast<double>(next(401));
            std::array<FormulaStep, 3> steps = smaller_of(percent, pixels);
            steps[2].function = function;
            const auto goal = formulas.add(steps);
            REQUIRE(goal.has_value());
            const auto mixed = formulas.add_mix(
                from, {.formula = *goal, .progress = 0.0, .pixels = 0.0, .percent = 0.0});
            REQUIRE(mixed.has_value());
            const double start = formulas.resolve(*mixed, 0.0, basis, limit);
            error = std::max({error, start - exact, exact - start});
            from = {.formula = *mixed, .progress = progress, .pixels = 0.0, .percent = 0.0};
            const std::array<double, 2> sizes = {percent * 0.01 * basis, pixels};
            exact += (rakit::ui::apply_math(function, sizes) - exact) * progress;
            if (formulas.wants_sweep()) {
                formulas.start_sweep();
                formulas.keep(*mixed);
                formulas.finish_sweep();
            }
        }
        CHECK(error < tolerance);
    }
}

TEST_CASE("a transition can start again and again to formulas with an infinite number") {
    constexpr double basis = 1000.0;
    CountingAllocator counting;
    LengthFormulas formulas{HostAllocator(counting.interface())};
    LengthFormulas::Operand from{.formula = 0, .progress = 0.0, .pixels = 0.0, .percent = 0.0};
    double exact = 0.0;
    double error = 0.0;
    for (int index = 0; index < 1500; ++index) {
        const double percent = 10.0 + (0.05 * static_cast<double>(index % 1000));
        const double pixels = index % 2 == 0 ? std::numeric_limits<double>::infinity() : 300.0;
        const LengthFormulas::Operand goal{
            .formula = add(formulas, percent, pixels),
            .progress = 0.0,
            .pixels = 0.0,
            .percent = 0.0,
        };
        const auto mixed = formulas.add_mix(from, goal);
        REQUIRE(mixed.has_value());
        const double start = formulas.resolve(*mixed, 0.0, basis, limit);
        error = std::max({error, start - exact, exact - start});
        from = {.formula = *mixed, .progress = 0.0053, .pixels = 0.0, .percent = 0.0};
        exact += (std::min(percent * 0.01 * basis, pixels) - exact) * from.progress;
        if (formulas.wants_sweep()) {
            formulas.start_sweep();
            formulas.keep(*mixed);
            formulas.finish_sweep();
        }
    }
    CHECK(error < 1.0);
    CHECK(formulas.steps(from.formula).size() < LengthFormulas::max_steps * 2);
}

TEST_CASE("a transition that goes between two formulas keeps only these two") {
    CountingAllocator counting;
    LengthFormulas formulas{HostAllocator(counting.interface())};

    const std::size_t steps = restart(
        formulas, 1000, 0.01, [](std::size_t index) { return index % 2 == 0 ? 100.0 : 1500.0; });

    CHECK(steps < 20);
}

TEST_CASE("the start of a transition can have its largest formula in a sum") {
    CountingAllocator counting;
    LengthFormulas formulas{HostAllocator(counting.interface())};
    std::vector<FormulaStep> steps(LengthFormulas::max_stack - 1, length(50.0));
    steps.push_back(length(0.0, 10.0));
    steps.push_back(FormulaStep{
        .kind = FormulaStep::Kind::function,
        .function = MathFunction::max,
        .count = static_cast<std::uint32_t>(LengthFormulas::max_stack),
    });
    const auto largest = formulas.add(steps);
    REQUIRE(largest.has_value());
    const auto end = formulas.add_from_end(
        {.formula = *largest, .progress = 0.0, .pixels = 0.0, .percent = 0.0});
    REQUIRE(end.has_value());

    const auto once =
        formulas.add_mix({.formula = *end, .progress = 0.0, .pixels = 0.0, .percent = 0.0},
                         {.formula = *largest, .progress = 0.0, .pixels = 0.0, .percent = 0.0});
    REQUIRE(once.has_value());
    const auto twice =
        formulas.add_mix({.formula = *once, .progress = 0.5, .pixels = 0.0, .percent = 0.0},
                         {.formula = *end, .progress = 0.0, .pixels = 0.0, .percent = 0.0});
    REQUIRE(twice.has_value());

    CHECK(formulas.resolve(*twice, 0.0, 400.0, limit) == 200.0);
    CHECK(formulas.resolve(*twice, 0.5, 1000.0, limit) == 700.0);
}

TEST_CASE("an offset from the end becomes the rest of the basis") {
    CountingAllocator counting;
    LengthFormulas formulas{HostAllocator(counting.interface())};
    const std::uint16_t offset = add(formulas, 50.0, 20.0);

    const auto placed =
        formulas.add_from_end({.formula = offset, .progress = 0.0, .pixels = 0.0, .percent = 0.0});

    REQUIRE(placed.has_value());
    CHECK(formulas.resolve(*placed, 0.0, 400.0, limit) == 380.0);
    CHECK(formulas.resolve(*placed, 0.0, 30.0, limit) == 15.0);
}

TEST_CASE("a sweep frees the formulas that no length uses, and keeps the numbers of the others") {
    CountingAllocator counting;
    LengthFormulas formulas{HostAllocator(counting.interface())};
    std::vector<std::uint16_t> numbers;
    while (!formulas.wants_sweep()) {
        numbers.push_back(add(formulas, 100.0, static_cast<double>(numbers.size())));
    }
    const std::size_t count = numbers.size();
    const std::size_t steps = formulas.step_count();
    CHECK(count > 100);

    formulas.start_sweep();
    formulas.keep(numbers[3]);
    formulas.keep(numbers[count - 1]);
    formulas.finish_sweep();

    CHECK(formulas.size() == 2);
    CHECK(formulas.step_count() == steps / count * 2);
    CHECK(!formulas.wants_sweep());
    CHECK(formulas.resolve(numbers[3], 0.0, 1000.0, limit) == 3.0);
    CHECK(formulas.resolve(numbers[count - 1], 0.0, 1000.0, limit) ==
          static_cast<double>(count - 1));
    // A new formula takes a free number, and the others stay.
    const std::uint16_t added = add(formulas, 1.0, 7777.0);
    CHECK(added == numbers[0]);
    CHECK(formulas.resolve(added, 0.0, 100.0, limit) == 1.0);
    CHECK(formulas.resolve(numbers[3], 0.0, 1000.0, limit) == 3.0);

    // The steps of the second sweep are not in the order of the numbers.
    formulas.start_sweep();
    formulas.keep(added);
    formulas.keep(numbers[3]);
    formulas.keep(numbers[count - 1]);
    formulas.finish_sweep();
    CHECK(formulas.resolve(added, 0.0, 100.0, limit) == 1.0);
    CHECK(formulas.resolve(numbers[count - 1], 0.0, 1000.0, limit) ==
          static_cast<double>(count - 1));
    CHECK(formulas.resolve(numbers[3], 0.0, 1000.0, limit) == 3.0);

    // The next sweep comes after as many new formulas as the first one.
    std::size_t more = 0;
    while (!formulas.wants_sweep() && more < count * 2) {
        add(formulas, 2.0, static_cast<double>(more++));
    }
    CHECK(more <= count);
}

TEST_CASE("a table with many living formulas gets a sweep before it is full") {
    CountingAllocator counting;
    LengthFormulas formulas{HostAllocator(counting.interface())};
    constexpr std::uint16_t living = 33000;
    for (std::uint16_t number = 1; number <= living; ++number) {
        CHECK(add(formulas, 1.0, static_cast<double>(number)) == number);
    }
    const auto sweep = [&formulas] {
        formulas.start_sweep();
        for (std::uint16_t number = 1; number <= living; ++number) {
            formulas.keep(number);
        }
        formulas.finish_sweep();
    };
    sweep();
    CHECK(!formulas.wants_sweep());
    constexpr int room = std::numeric_limits<std::uint16_t>::max() - living;
    int added = 0;
    while (!formulas.wants_sweep() && added < room + 1) {
        add(formulas, 2.0, static_cast<double>(added));
        ++added;
    }
    CHECK(formulas.wants_sweep());
    CHECK(added <= room);
    sweep();
    CHECK(add(formulas, 3.0, 1.0) != 0);
}

TEST_CASE("a few long formulas also need a sweep") {
    CountingAllocator counting;
    LengthFormulas formulas{HostAllocator(counting.interface())};
    std::vector<FormulaStep> steps = {length(1.0)};
    steps.resize(LengthFormulas::max_steps, FormulaStep{.kind = FormulaStep::Kind::negate});
    std::size_t count = 0;
    while (!formulas.wants_sweep() && count < 20) {
        steps[0].value = static_cast<double>(++count);
        CHECK(formulas.add(steps).has_value());
    }
    CHECK(count < 20);

    formulas.start_sweep();
    formulas.finish_sweep();

    CHECK(!formulas.wants_sweep());
    CHECK(formulas.step_count() == 0);
}

TEST_CASE("a formula with too many steps or too many numbers on the stack is not valid") {
    CountingAllocator counting;
    LengthFormulas formulas{HostAllocator(counting.interface())};
    std::vector<FormulaStep> deep(LengthFormulas::max_stack + 1, length(1.0));
    deep.push_back(FormulaStep{
        .kind = FormulaStep::Kind::add,
        .count = static_cast<std::uint32_t>(deep.size()),
    });
    std::vector<FormulaStep> long_steps = {length(1.0)};
    long_steps.resize(LengthFormulas::max_steps + 1,
                      FormulaStep{.kind = FormulaStep::Kind::negate});

    CHECK(formulas.add(deep) == std::unexpected(FormulaFailure::too_complex));
    CHECK(formulas.add(long_steps) == std::unexpected(FormulaFailure::too_complex));
    long_steps.pop_back();
    CHECK(formulas.add(long_steps).has_value());
}

TEST_CASE("each failure of the host memory in the table is an error, and the table stays valid") {
    for (std::size_t allowed = 0; allowed < 3; ++allowed) {
        CountingAllocator counting;
        LengthFormulas formulas{HostAllocator(counting.interface())};
        counting.fail_after(allowed);
        const auto failed =
            formulas.add_mix({.formula = 0, .progress = 0.0, .pixels = 1.0, .percent = 0.0},
                             {.formula = 0, .progress = 0.0, .pixels = 2.0, .percent = 5.0});
        CHECK(failed == std::unexpected(FormulaFailure::out_of_memory));
        CHECK(formulas.size() == 0);

        counting.fail_after(100);
        const std::uint16_t number = add(formulas, 100.0, 300.0);
        CHECK(formulas.resolve(number, 0.0, 200.0, limit) == 200.0);
    }
}
