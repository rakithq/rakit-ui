#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace rakit::ui {

enum class Severity : std::uint8_t {
    // The library continues, but the result can be different from what the
    // author wants.
    warning,
    // The library cannot use the file.
    error,
};

// A place in a source file. Line and column start at 1. The column counts
// Unicode code points, as a text editor shows them.
struct SourcePosition {
    std::uint32_t line;
    std::uint32_t column;
};

struct Diagnostic {
    Severity severity;
    SourcePosition position;
    std::string_view message;
};

// Gets the warnings and errors of a parser. The message text is valid only
// during the call.
class DiagnosticSink {
  public:
    using ReportFunction = void (*)(void* user_data, const Diagnostic& diagnostic) noexcept;

    DiagnosticSink(ReportFunction report_function, void* user_data) noexcept
        : report_(report_function), user_data_(user_data) {}

    void report(Severity severity, SourcePosition position,
                std::string_view message) const noexcept {
        report_(user_data_,
                Diagnostic{.severity = severity, .position = position, .message = message});
    }

  private:
    ReportFunction report_;
    void* user_data_;
};

// Makes a message from parts, with no heap memory. A message that is too long
// is cut at the end.
class MessageBuilder {
  public:
    MessageBuilder& append(std::string_view text) noexcept {
        std::size_t count = text.size() < text_.size() - size_ ? text.size() : text_.size() - size_;
        // Cut before a code point, not in it, so that the message stays UTF-8:
        // a UTF-8 continuation byte is 10xxxxxx.
        constexpr unsigned continuation_mask = 0xC0U;
        constexpr unsigned continuation_tag = 0x80U;
        while (count > 0 && count < text.size() &&
               (static_cast<unsigned char>(text[count]) & continuation_mask) == continuation_tag) {
            --count;
        }
        text.copy(text_.data() + size_, count);
        size_ += count;
        return *this;
    }

    [[nodiscard]] std::string_view view() const noexcept { return {text_.data(), size_}; }

  private:
    static constexpr std::size_t capacity = 256;

    std::array<char, capacity> text_{};
    std::size_t size_ = 0;
};

} // namespace rakit::ui
