#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace rakit::ui {

// Writes text into a buffer of the host. Counts the full length also when
// the buffer is too small, so that a caller can ask with a size of 0 first.
class TextWriter {
  public:
    TextWriter(char* buffer, std::size_t capacity) noexcept
        : buffer_(buffer), capacity_(capacity) {}

    void append(std::string_view text) noexcept {
        if (length_ <= capacity_ && text.size() <= capacity_ - length_) {
            text.copy(buffer_ + length_, text.size());
        }
        length_ += text.size();
    }

    [[nodiscard]] std::size_t length() const noexcept { return length_; }

  private:
    char* buffer_;
    std::size_t capacity_;
    std::size_t length_ = 0;
};

// Writes a number with no sign and no exponent: the digits of `whole`, then
// a point and the `decimals` digits of `fraction` with the zeros at the end
// removed. For example 10, 10.5 or 0.333333.
template <class Writer>
void write_decimal(Writer& writer, std::uint64_t whole, std::uint64_t fraction,
                   std::uint32_t decimals) noexcept {
    // A uint64_t has at most 20 digits, so the text fits in 20 + 1 + 20.
    constexpr std::size_t max_part_digits = 20;
    constexpr std::uint64_t base = 10;
    std::array<char, (max_part_digits * 2) + 1> storage{};
    const std::span<char> text(storage);
    std::size_t size = 0;
    std::array<char, max_part_digits> reversed_storage{};
    const std::span<char> reversed(reversed_storage);
    std::size_t reversed_size = 0;
    while (reversed_size == 0 || whole != 0) {
        reversed[reversed_size++] = static_cast<char>('0' + (whole % base));
        whole /= base;
    }
    while (reversed_size != 0) {
        text[size++] = reversed[--reversed_size];
    }
    decimals = decimals < max_part_digits ? decimals : static_cast<std::uint32_t>(max_part_digits);
    std::array<char, max_part_digits> fraction_storage{};
    const std::span<char> fraction_digits(fraction_storage);
    for (std::uint32_t index = decimals; index != 0; --index) {
        fraction_digits[index - 1] = static_cast<char>('0' + (fraction % base));
        fraction /= base;
    }
    while (decimals != 0 && fraction_digits[decimals - 1] == '0') {
        --decimals;
    }
    if (decimals != 0) {
        text[size++] = '.';
        for (std::uint32_t index = 0; index < decimals; ++index) {
            text[size++] = fraction_digits[index];
        }
    }
    writer.append(std::string_view(text.data(), size));
}

} // namespace rakit::ui
