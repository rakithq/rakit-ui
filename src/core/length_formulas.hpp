#pragma once

#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/math_operations.hpp"
#include "core/track_lists.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <utility>

namespace rakit::ui {

// The unit of a constant in a formula, for its text only: the value is in
// px, degrees or seconds.
enum class FormulaUnit : std::uint8_t {
    number,
    // px and a percentage of the basis.
    length,
    // Only a percentage, so that 0% is not 0px.
    percent,
    angle,
    time,
};

// One step of a formula. The steps work on a stack of numbers.
struct FormulaStep {
    enum class Kind : std::uint8_t {
        // Puts `value` and `percent` percent of the basis on the stack.
        constant,
        // Multiplies the last number by `value`.
        scale,
        // Changes the sign of the last number, for a subtraction.
        negate,
        // Adds the last `count` numbers.
        add,
        // Multiplies the last two numbers.
        multiply,
        // Divides the second last number by the last one.
        divide,
        // Gives the last `count` numbers to `function`.
        function,
        // Mixes the last two numbers: the start and the end of a transition
        // at the progress of the length.
        mix,
    };

    Kind kind = Kind::constant;
    MathFunction function = MathFunction::min;
    FormulaUnit unit = FormulaUnit::number;
    std::uint32_t count = 0;
    double value = 0.0;
    double percent = 0.0;

    bool operator==(const FormulaStep& other) const noexcept;

    // How many numbers the step takes from the stack. It puts one back.
    [[nodiscard]] std::size_t operand_count() const noexcept;
};

// The first step of the part whose last step is before `end`: its operands,
// and then the last step.
std::size_t start_of_part(std::span<const FormulaStep> steps, std::size_t end) noexcept;

// Why LengthFormulas did not keep a formula.
enum class FormulaFailure : std::uint8_t {
    out_of_memory,
    // Each number has a formula.
    full,
    // The formula has more steps, or needs more numbers on the stack, than
    // the limits.
    too_complex,
};

// The formulas of the lengths of one document, each different one once. A
// formula is a length that needs its percentage basis and is not px plus a
// percentage, for example min(100%, 300px) or a mix of two of these in a
// transition. The layout and the paint compute it when they know the basis.
//
// A length has the number of its formula (1 or more). The number stays until
// a sweep finds no length that uses it, so the styles before and after a
// change, and the transitions between them, can use the same table.
//
// The table also has the column and row lists of the grids of the document:
// they live as long as the formulas of their lengths.
class LengthFormulas {
  public:
    // The limits of the formula of a value: they keep the stack of resolve()
    // small, and the time to compute a formula.
    static constexpr std::size_t max_steps = 1024;
    static constexpr std::size_t max_stack = 64;

    explicit LengthFormulas(const HostAllocator& allocator) noexcept
        : steps_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          formulas_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          scratch_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          terms_(allocator, RKUI_MEMORY_TAG_DOCUMENT), values_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          order_(allocator, RKUI_MEMORY_TAG_DOCUMENT), track_lists_(allocator) {}

    [[nodiscard]] TrackLists& track_lists() noexcept { return track_lists_; }
    [[nodiscard]] const TrackLists& track_lists() const noexcept { return track_lists_; }

    // True when `steps` is in the limits of one formula.
    static bool fits(std::span<const FormulaStep> steps) noexcept;

    // Gives the number of the formula with these steps, which are not steps
    // of this table. Each step has its numbers on the stack, and one number
    // stays at the end.
    std::expected<std::uint16_t, FormulaFailure> add(std::span<const FormulaStep> steps) noexcept;

    // A length: a formula at a progress, or px plus a percentage when
    // `formula` is 0.
    struct Operand {
        std::uint16_t formula;
        double progress;
        double pixels;
        double percent;
    };

    // Gives the number of the formula that mixes two ends at the progress of
    // its length. An end that is such a mix itself, because a transition
    // started before the last one ended, becomes a sum of values with a
    // weight. The sum has each different value one time, so a transition can
    // start again and again: when the sum has more than max_steps steps, its
    // oldest values with the same functions become one value with their
    // average numbers.
    std::expected<std::uint16_t, FormulaFailure> add_mix(const Operand& from,
                                                         const Operand& goal) noexcept;

    // Gives the number of the formula of 100% less the length `offset`: the
    // place of an offset from the right or bottom side.
    std::expected<std::uint16_t, FormulaFailure> add_from_end(const Operand& offset) noexcept;

    // The px of a formula for a percentage basis in px: 0 for NaN, and
    // -`limit` to `limit` for a larger size. `progress` is for a formula of
    // add_mix(). The number 0 gives 0.
    [[nodiscard]] double resolve(std::uint16_t number, double progress, double basis,
                                 double limit) const noexcept;

    // The steps of a formula. None for the number 0.
    [[nodiscard]] std::span<const FormulaStep> steps(std::uint16_t number) const noexcept;

    // True when the table grew so much after the last sweep that a sweep is
    // useful. The time of the sweeps is then a small part of the time of the
    // changes.
    [[nodiscard]] bool wants_sweep() const noexcept {
        return used_ >= next_sweep_ || steps_.size() >= next_sweep_steps_ ||
               track_lists_.wants_sweep();
    }

    // A sweep: start_sweep(), then keep() with the number of each length
    // that lives, then finish_sweep(), which removes the other formulas. The
    // lengths keep their numbers.
    void start_sweep() noexcept;
    void keep(std::uint16_t number) noexcept;
    // Keeps the list `number` of track_lists() and the formulas of its sizes.
    void keep_tracks(std::uint16_t number) noexcept;
    void finish_sweep() noexcept;

    // The number of formulas in the table.
    [[nodiscard]] std::size_t size() const noexcept { return used_; }
    // The number of steps of all formulas.
    [[nodiscard]] std::size_t step_count() const noexcept { return steps_.size(); }

  private:
    // The formula with the number of its index plus one. A place with no
    // steps is free.
    struct Formula {
        std::uint32_t first;
        std::uint32_t count;
        std::uint32_t hash;
        bool kept;
    };

    // The table keeps at least this many formulas and steps before a sweep.
    // The numbers of a length go from 1 to 65535.
    static constexpr std::size_t max_formulas = std::numeric_limits<std::uint16_t>::max();
    static constexpr std::size_t min_sweep = 256;
    static constexpr std::size_t min_sweep_steps = 4096;

    // The limits of the formulas of add_mix() and add_from_end(), which are
    // larger than the values that they have.
    static constexpr std::size_t max_mix_steps = 4 * max_steps;
    static constexpr std::size_t max_mix_stack = max_stack + 4;

    // A value of the sum of add_mix(): its steps in values_, and its weight.
    struct Term {
        std::size_t first;
        std::size_t count;
        double weight;
        // The same for all values with the same functions.
        std::uint32_t shape;
    };

    // The sum of add_mix() with no steps: px and a percentage.
    struct Constant {
        double pixels = 0.0;
        double percent = 0.0;
    };

    static bool fits(std::span<const FormulaStep> steps, std::size_t step_limit,
                     std::size_t stack_limit) noexcept;
    std::expected<std::uint16_t, FormulaFailure>
    find_or_add(std::span<const FormulaStep> steps) noexcept;

    // Appends the steps of a length to the scratch list.
    std::expected<void, Error> append(const Operand& operand) noexcept;
    std::expected<void, Error> append_sum(const Operand& operand) noexcept;
    std::expected<void, Error> add_term(std::span<const FormulaStep> value, double weight) noexcept;
    [[nodiscard]] std::size_t sum_steps() const noexcept;
    [[nodiscard]] bool have_same_functions(const Term& first, const Term& second) const noexcept;
    [[nodiscard]] double join_cost(const Term& first, const Term& second) const noexcept;
    bool join_nearest_terms() noexcept;

    Array<FormulaStep> steps_;
    Array<Formula> formulas_;
    // The steps of the formula that add_mix() or add_from_end() makes.
    Array<FormulaStep> scratch_;
    // The values of append_sum(), the newest one first, and their steps.
    Array<Term> terms_;
    Array<FormulaStep> values_;
    // During a sweep: the places of the formulas that stay.
    Array<std::uint16_t> order_;
    TrackLists track_lists_;
    std::size_t used_ = 0;
    std::size_t next_sweep_ = min_sweep;
    std::size_t next_sweep_steps_ = min_sweep_steps;
};

// The LengthFormulas of a document. It has a fixed address, which the styles
// point to.
class OwnedLengthFormulas {
  public:
    // Gives Error::out_of_memory when the host has no memory.
    static std::expected<OwnedLengthFormulas, Error>
    create(const HostAllocator& allocator) noexcept {
        const std::expected<LengthFormulas*, Error> formulas =
            allocator.create<LengthFormulas>(RKUI_MEMORY_TAG_DOCUMENT, allocator);
        if (!formulas) {
            return std::unexpected(formulas.error());
        }
        return OwnedLengthFormulas(*formulas, allocator);
    }
    ~OwnedLengthFormulas() {
        if (formulas_ != nullptr) {
            allocator_.destroy(formulas_, RKUI_MEMORY_TAG_DOCUMENT);
        }
    }
    OwnedLengthFormulas(const OwnedLengthFormulas&) = delete;
    OwnedLengthFormulas& operator=(const OwnedLengthFormulas&) = delete;
    OwnedLengthFormulas(OwnedLengthFormulas&& other) noexcept
        : formulas_(std::exchange(other.formulas_, nullptr)), allocator_(other.allocator_) {}
    OwnedLengthFormulas& operator=(OwnedLengthFormulas&&) = delete;

    [[nodiscard]] LengthFormulas* get() const noexcept { return formulas_; }

  private:
    OwnedLengthFormulas(LengthFormulas* formulas, const HostAllocator& allocator) noexcept
        : formulas_(formulas), allocator_(allocator) {}

    LengthFormulas* formulas_;
    HostAllocator allocator_;
};

} // namespace rakit::ui
