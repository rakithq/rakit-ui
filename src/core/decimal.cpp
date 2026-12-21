#include "core/decimal.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>

namespace rakit::ui {
namespace {

// The bits of a double: 52 bits of mantissa, 11 bits of exponent and the
// exponent bias.
constexpr unsigned mantissa_bits = 52U;
constexpr unsigned exponent_bits = 11U;
constexpr int exponent_bias = -1023;
// The largest shift of one step: a digit shifted by it fits in 64 bits.
constexpr int max_shift = 60;
constexpr std::uint64_t ten = 10;
// The largest move of the point that the digits of a text can make: the
// digits of a text of 64 MB. With the exponent limit, the point stays in
// an int.
constexpr int max_point_move = 67'108'864;
// The first digit of one half.
constexpr std::uint8_t half_digit = 5;

// A decimal number 0.d[0]d[1]...d[count-1] x 10^point, with the digits as
// numbers from 0 to 9. The conversion shifts it by powers of two until it
// is a mantissa: the simple decimal conversion of Go's strconv package,
// which is exact for each input. Digits after the first 800 only set
// `truncated`, which is enough to round the result.
class Decimal {
  public:
    explicit Decimal(std::string_view text) noexcept {
        bool saw_point = false;
        // The digits after the zeros at the start, also the ones that do not
        // fit.
        int significant_digits = 0;
        std::size_t index = 0;
        for (; index < text.size(); ++index) {
            const char character = text[index];
            if (character == '.') {
                saw_point = true;
                point_ = significant_digits;
                continue;
            }
            if (character < '0' || character > '9') {
                break;
            }
            if (character == '0' && count_ == 0) {
                // A zero before the first other digit only moves the point.
                if (point_ > -max_point_move) {
                    --point_;
                }
                continue;
            }
            // A digit after the first 800 still moves the point, up to the
            // limit.
            if (significant_digits < max_point_move) {
                ++significant_digits;
            }
            if (count_ < digits_.size()) {
                digits()[count_++] = static_cast<std::uint8_t>(character - '0');
            } else if (character != '0') {
                truncated_ = true;
            }
        }
        if (!saw_point) {
            point_ = significant_digits;
        }
        if (index < text.size()) {
            read_exponent(text.substr(index + 1));
        }
        trim();
    }

    // The exact value of mantissa x 2^binary_exponent.
    Decimal(std::uint64_t mantissa, int binary_exponent) noexcept {
        std::array<std::uint8_t, max_integer_digits> reversed{};
        std::size_t size = 0;
        for (; mantissa > 0; mantissa /= ten) {
            reversed.at(size++) = static_cast<std::uint8_t>(mantissa % ten);
        }
        for (std::size_t index = 0; index < size; ++index) {
            digits()[index] = reversed.at(size - 1 - index);
        }
        count_ = size;
        point_ = static_cast<int>(size);
        trim();
        shift(binary_exponent);
    }

    // Keeps the first `count` digits, rounded half to even.
    void round_to(std::size_t count) noexcept {
        if (count >= count_) {
            return;
        }
        const bool round_digit_up = round_up(count);
        count_ = count;
        truncated_ = false;
        if (round_digit_up) {
            std::size_t index = count;
            while (index > 0 && digits()[index - 1] == max_digit) {
                --index;
            }
            if (index == 0) {
                // All digits were 9: the number is 1 with the point one
                // place further.
                digits()[0] = 1;
                count_ = 1;
                ++point_;
            } else {
                ++digits()[index - 1];
                count_ = index;
            }
        }
        trim();
    }

    [[nodiscard]] std::span<const std::uint8_t> significant_digits() const noexcept {
        return digits().first(count_);
    }
    [[nodiscard]] int point() const noexcept { return point_; }

    // The bits of the nearest double.
    [[nodiscard]] std::uint64_t to_bits() noexcept {
        constexpr int max_point = 310;
        constexpr int min_point = -330;
        constexpr std::uint64_t max_exponent = (std::uint64_t{1} << exponent_bits) - 1;
        if (count_ == 0 || point_ < min_point) {
            return 0;
        }
        if (point_ > max_point) {
            return max_exponent << mantissa_bits;
        }
        // Shifts that bring the point near 0, for each point up to 8.
        constexpr std::array<int, 9> point_shifts = {1, 3, 6, 9, 13, 16, 19, 23, 26};
        constexpr int large_shift = 27;
        const auto shift_for = [&](int point) noexcept {
            const auto index = static_cast<std::size_t>(point);
            return index < point_shifts.size() ? std::span(point_shifts)[index] : large_shift;
        };
        int exponent = 0;
        while (point_ > 0) {
            const int shift = shift_for(point_);
            this->shift(-shift);
            exponent += shift;
        }
        while (point_ < 0 || (point_ == 0 && digits()[0] < half_digit)) {
            const int shift = shift_for(-point_);
            this->shift(shift);
            exponent -= shift;
        }
        // The number is in [0.5, 1) now: the mantissa is in [1, 2).
        --exponent;
        if (exponent < exponent_bias + 1) {
            const int shift = exponent_bias + 1 - exponent;
            this->shift(-shift);
            exponent += shift;
        }
        if (exponent - exponent_bias >= static_cast<int>(max_exponent)) {
            return max_exponent << mantissa_bits;
        }
        shift(1 + static_cast<int>(mantissa_bits));
        std::uint64_t mantissa = rounded_integer();
        if (mantissa == std::uint64_t{2} << mantissa_bits) {
            mantissa >>= 1U;
            ++exponent;
            if (exponent - exponent_bias >= static_cast<int>(max_exponent)) {
                return max_exponent << mantissa_bits;
            }
        }
        if ((mantissa & (std::uint64_t{1} << mantissa_bits)) == 0) {
            // A subnormal number.
            exponent = exponent_bias;
        }
        const auto biased = static_cast<std::uint64_t>(exponent - exponent_bias);
        return (mantissa & ((std::uint64_t{1} << mantissa_bits) - 1)) |
               ((biased & max_exponent) << mantissa_bits);
    }

  private:
    void read_exponent(std::string_view text) noexcept {
        // Larger than each move of the point by the digits, so that the
        // exponent can bring such a point back into range. Ten times it
        // still fits in an int.
        constexpr int max_exponent = 2 * max_point_move;
        int sign = 1;
        std::size_t index = 0;
        if (index < text.size() && (text[index] == '+' || text[index] == '-')) {
            sign = text[index] == '-' ? -1 : 1;
            ++index;
        }
        int exponent = 0;
        for (; index < text.size() && text[index] >= '0' && text[index] <= '9'; ++index) {
            if (exponent < max_exponent) {
                exponent = (exponent * static_cast<int>(ten)) + (text[index] - '0');
            }
        }
        point_ += sign * exponent;
    }

    void trim() noexcept {
        while (count_ > 0 && digits()[count_ - 1] == 0) {
            --count_;
        }
        if (count_ == 0) {
            point_ = 0;
        }
    }

    // Multiplies by 2^shift, or divides by 2^-shift.
    void shift(int shift) noexcept {
        if (count_ == 0) {
            return;
        }
        for (; shift > max_shift; shift -= max_shift) {
            left_shift(max_shift);
        }
        for (; shift < -max_shift; shift += max_shift) {
            right_shift(max_shift);
        }
        if (shift > 0) {
            left_shift(static_cast<unsigned>(shift));
        } else if (shift < 0) {
            right_shift(static_cast<unsigned>(-shift));
        }
    }

    void left_shift(unsigned shift) noexcept {
        // The number of new digits is the number of digits of the carry out
        // of the first digit.
        std::uint64_t carry = 0;
        for (std::size_t read = count_; read-- > 0;) {
            carry = (carry + (std::uint64_t{digits()[read]} << shift)) / ten;
        }
        std::size_t added = 0;
        for (; carry > 0; carry /= ten) {
            ++added;
        }
        std::size_t write = count_ + added;
        std::uint64_t value = 0;
        for (std::size_t read = count_; read-- > 0;) {
            value += std::uint64_t{digits()[read]} << shift;
            store(--write, value % ten);
            value /= ten;
        }
        for (; value > 0; value /= ten) {
            store(--write, value % ten);
        }
        count_ = std::min(count_ + added, digits_.size());
        point_ += static_cast<int>(added);
        trim();
    }

    // Writes a digit at `index`, or marks the number as truncated when the
    // index is past the digits.
    void store(std::size_t index, std::uint64_t digit) noexcept {
        if (index < digits_.size()) {
            digits()[index] = static_cast<std::uint8_t>(digit);
        } else if (digit != 0) {
            truncated_ = true;
        }
    }

    void right_shift(unsigned shift) noexcept {
        std::size_t read = 0;
        std::size_t write = 0;
        std::uint64_t value = 0;
        for (; (value >> shift) == 0; ++read) {
            if (read >= count_) {
                if (value == 0) {
                    count_ = 0;
                    return;
                }
                for (; (value >> shift) == 0; ++read) {
                    value *= ten;
                }
                break;
            }
            value = (value * ten) + digits()[read];
        }
        point_ -= static_cast<int>(read) - 1;
        const std::uint64_t mask = (std::uint64_t{1} << shift) - 1;
        for (; read < count_; ++read) {
            digits()[write++] = static_cast<std::uint8_t>(value >> shift);
            value = ((value & mask) * ten) + digits()[read];
        }
        for (; value > 0; value = (value & mask) * ten) {
            const std::uint64_t digit = value >> shift;
            if (write < digits_.size()) {
                digits()[write++] = static_cast<std::uint8_t>(digit);
            } else if (digit > 0) {
                truncated_ = true;
            }
        }
        count_ = write;
        trim();
    }

    // The integer part, rounded half to even.
    [[nodiscard]] std::uint64_t rounded_integer() const noexcept {
        // A number below 0.1 rounds to 0.
        if (point_ < 0) {
            return 0;
        }
        std::uint64_t value = 0;
        std::size_t index = 0;
        const auto point = static_cast<std::size_t>(point_);
        for (; index < point && index < count_; ++index) {
            value = (value * ten) + digits()[index];
        }
        for (; index < point; ++index) {
            value *= ten;
        }
        if (round_up(point)) {
            ++value;
        }
        return value;
    }

    [[nodiscard]] bool round_up(std::size_t index) const noexcept {
        if (index >= count_) {
            return false;
        }
        if (digits()[index] == half_digit && index + 1 == count_) {
            // Exactly half: round to even, unless digits were dropped.
            return truncated_ || (index > 0 && digits()[index - 1] % 2 == 1);
        }
        return digits()[index] >= half_digit;
    }

    [[nodiscard]] std::span<std::uint8_t> digits() noexcept { return digits_; }
    [[nodiscard]] std::span<const std::uint8_t> digits() const noexcept { return digits_; }

    static constexpr std::size_t max_digits = 800;
    static constexpr std::uint8_t max_digit = 9;
    // The digits of the largest uint64_t.
    static constexpr std::size_t max_integer_digits = 20;
    std::array<std::uint8_t, max_digits> digits_{};
    std::size_t count_ = 0;
    int point_ = 0;
    bool truncated_ = false;
};

} // namespace

namespace {

// The value of a short decimal, which most numbers in a file are: its digits
// and the power of ten are exact doubles, so one division gives the nearest
// double. Gives a negative number for another decimal.
double short_decimal(std::string_view text) noexcept {
    constexpr std::size_t max_characters = 16;
    if (text.size() > max_characters) {
        return -1.0;
    }
    std::uint64_t digits = 0;
    std::uint64_t scale = 1;
    bool saw_point = false;
    for (const char character : text) {
        if (character == '.' && !saw_point) {
            saw_point = true;
            continue;
        }
        if (character < '0' || character > '9') {
            return -1.0;
        }
        digits = (digits * ten) + static_cast<std::uint64_t>(character - '0');
        scale *= saw_point ? ten : 1;
    }
    constexpr std::uint64_t max_exact = std::uint64_t{1} << 53U;
    return digits > max_exact ? -1.0 : static_cast<double>(digits) / static_cast<double>(scale);
}

} // namespace

double decimal_to_double(std::string_view text) noexcept {
    const double value = short_decimal(text);
    return value >= 0.0 ? value : std::bit_cast<double>(Decimal(text).to_bits());
}

namespace {

// Text with room for the digits of a decimal and an exponent.
class DigitText {
  public:
    void add(char character) noexcept {
        if (size_ < text_.size()) {
            text_.at(size_++) = character;
        }
    }
    void add_digits(std::span<const std::uint8_t> digits) noexcept {
        for (const std::uint8_t digit : digits) {
            add(static_cast<char>('0' + digit));
        }
    }
    void add_integer(int value) noexcept {
        if (value < 0) {
            add('-');
            value = -value;
        }
        std::array<char, max_integer_text> reversed{};
        std::size_t size = 0;
        reversed.at(size++) = static_cast<char>('0' + (value % static_cast<int>(ten)));
        for (value /= static_cast<int>(ten); value > 0; value /= static_cast<int>(ten)) {
            reversed.at(size++) = static_cast<char>('0' + (value % static_cast<int>(ten)));
        }
        while (size > 0) {
            add(reversed.at(--size));
        }
    }
    [[nodiscard]] std::string_view view() const noexcept { return {text_.data(), size_}; }

  private:
    static constexpr std::size_t max_integer_text = 12;
    std::array<char, max_number_text> text_{};
    std::size_t size_ = 0;
};

// The value of the digits of `decimal`, as a decimal text that
// decimal_to_double reads.
double value_of(const Decimal& decimal) noexcept {
    DigitText text;
    text.add_digits(decimal.significant_digits());
    text.add('e');
    text.add_integer(decimal.point() - static_cast<int>(decimal.significant_digits().size()));
    return decimal_to_double(text.view());
}

// The exact value of a positive, finite double.
Decimal exact_decimal(double value) noexcept {
    constexpr int exponent_offset = 1075;
    constexpr std::uint64_t max_exponent = (std::uint64_t{1} << exponent_bits) - 1;
    const auto bits = std::bit_cast<std::uint64_t>(value);
    const std::uint64_t biased = (bits >> mantissa_bits) & max_exponent;
    std::uint64_t mantissa = bits & ((std::uint64_t{1} << mantissa_bits) - 1);
    if (biased != 0) {
        mantissa |= std::uint64_t{1} << mantissa_bits;
    }
    // A subnormal number has the exponent of the smallest normal number.
    const int exponent = static_cast<int>(biased == 0 ? 1 : biased) - exponent_offset;
    return {mantissa, exponent};
}

// The shortest decimal of at most `max_count` digits that `same` accepts.
template <class Same> Decimal shortest(double value, std::size_t max_count, Same same) noexcept {
    const Decimal exact = exact_decimal(value);
    for (std::size_t count = 1; count < max_count; ++count) {
        Decimal rounded = exact;
        rounded.round_to(count);
        if (same(value_of(rounded))) {
            return rounded;
        }
    }
    Decimal rounded = exact;
    rounded.round_to(max_count);
    return rounded;
}

} // namespace

namespace {

// Writes the digits of a positive, finite double in the form of JavaScript.
void write_decimal(DigitText& text, double value) noexcept {
    // The limits of the plain form of JavaScript: a point from -6 to 21.
    constexpr int max_plain_point = 21;
    constexpr int min_plain_point = -6;
    constexpr std::size_t max_double_digits = 17;
    const Decimal decimal =
        shortest(value, max_double_digits, [value](double back) noexcept { return back == value; });
    const std::span<const std::uint8_t> digits = decimal.significant_digits();
    const int count = static_cast<int>(digits.size());
    const int point = decimal.point();
    if (count <= point && point <= max_plain_point) {
        text.add_digits(digits);
        for (int index = count; index < point; ++index) {
            text.add('0');
        }
        return;
    }
    if (point > 0 && point <= max_plain_point) {
        text.add_digits(digits.first(static_cast<std::size_t>(point)));
        text.add('.');
        text.add_digits(digits.subspan(static_cast<std::size_t>(point)));
        return;
    }
    if (point > min_plain_point && point <= 0) {
        text.add('0');
        text.add('.');
        for (int index = point; index < 0; ++index) {
            text.add('0');
        }
        text.add_digits(digits);
        return;
    }
    text.add_digits(digits.first(1));
    if (count > 1) {
        text.add('.');
        text.add_digits(digits.subspan(1));
    }
    text.add('e');
    text.add(point - 1 < 0 ? '-' : '+');
    text.add_integer(point - 1 < 0 ? 1 - point : point - 1);
}

void add_word(DigitText& text, std::string_view word) noexcept {
    for (const char character : word) {
        text.add(character);
    }
}

} // namespace

std::size_t double_to_text(double value, std::span<char, max_number_text> out) noexcept {
    DigitText text;
    if (value != value) {
        add_word(text, "NaN");
    } else if (value == 0.0) {
        // Also -0, as in JavaScript.
        text.add('0');
    } else {
        if (value < 0.0) {
            text.add('-');
            value = -value;
        }
        if (value > std::numeric_limits<double>::max()) {
            add_word(text, "Infinity");
        } else {
            write_decimal(text, value);
        }
    }
    const std::string_view view = text.view();
    view.copy(out.data(), view.size());
    return view.size();
}

double shortest_float_value(float value) noexcept {
    constexpr std::size_t max_float_digits = 9;
    const auto wide = static_cast<double>(value);
    if (wide != wide || wide == 0.0 || wide > std::numeric_limits<double>::max() ||
        wide < -std::numeric_limits<double>::max()) {
        return wide;
    }
    const double size = wide < 0.0 ? -wide : wide;
    const Decimal decimal = shortest(size, max_float_digits, [size](double back) noexcept {
        return static_cast<float>(back) == static_cast<float>(size);
    });
    const double result = value_of(decimal);
    return wide < 0.0 ? -result : result;
}

} // namespace rakit::ui
