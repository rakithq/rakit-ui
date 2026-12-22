#pragma once

#include "core/array.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/inline_content.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>

namespace rakit::ui {

// The kinds of form controls that the library supports.
enum class ControlType : std::uint8_t {
    // Not a form control that has a value.
    none,
    checkbox,
    range,
    text,
};

// The control type of a node: for an input element, the type from its type
// attribute in any ASCII case. An input with no type, or with a type that
// the library does not know, is a text input, as in HTML.
ControlType control_type(const Dom& dom, const Node& node) noexcept;

// True for the text of a password input (type="password" in any ASCII case):
// it must not show, so the inline content has a mask for each character.
bool is_password_text(const Dom& dom, const Node& node) noexcept;

// True for an input that the player must fill in: it has the required
// attribute, and its type can have it.
bool is_required(const Dom& dom, const Node& node) noexcept;

// True for an input whose value the player types, also when it is read-only
// or disabled: a text input, but not a button such as type="submit".
bool takes_typed_text(const Dom& dom, const Node& node) noexcept;

// True for an input with a text that the player can change.
bool is_read_write(const Dom& dom, const Node& node) noexcept;

// True for an input with the placeholder attribute, whose type can have it.
bool has_placeholder(const Dom& dom, const Node& node) noexcept;

// True when a form checks the value of a node, so that it is valid or not
// valid: an input or a submit button that the player can change. The library
// does not know the state of the types radio and file, so they are not.
bool has_validity(const Dom& dom, const Node& node) noexcept;

// The value rules of a range from its min, max and step attributes, as in
// HTML: min 0, max 100 and step 1 when an attribute is missing or not a
// valid number, max at least min, and a step that is not above 0 is 1.
struct RangeRules {
    double min;
    double max;
    // 0 for step="any": no steps.
    double step;

    static RangeRules of(const Dom& dom, const Node& node) noexcept;

    // The nearest value that the rules allow: in [min, max] and on a step
    // from min, the larger one of two at the same distance.
    [[nodiscard]] double sanitize(double value) const noexcept;
    // The value of the value attribute, or the middle of the range when it
    // is missing or not a valid number.
    [[nodiscard]] double default_value(const Dom& dom, const Node& node) const noexcept;
};

// The width of the thumb of a range in px, as in Chrome: the center of the
// thumb moves from half of it to the width of the range minus half of it.
constexpr float range_thumb_width = 16.0F;

// Why a text is not a number for parse_html_number().
enum class NotNumber : std::uint8_t {
    not_valid,
};

// The number of a valid floating-point number of HTML, such as "-1.5e3".
std::expected<double, NotNumber> parse_html_number(std::string_view text) noexcept;

// The intrinsic size of a form control, as in Chrome: 13 x 13 px for a
// checkbox and 129 x 16 px for a range, with the baseline at the bottom;
// for a text input, its size attribute (20 when it is not a valid number of
// 1 or more) in average characters of its font, and the height of one line,
// with the baseline of that line.
IntrinsicSize control_intrinsic_size(const Dom& dom, const Node& node, const Style& style,
                                     const FontBoxMetrics& metrics) noexcept;

// The texts of the text inputs that the player changed, with their carets.
// Each text has its own memory from the host allocator.
class ControlTexts {
  public:
    explicit ControlTexts(const HostAllocator& allocator) noexcept
        : allocator_(allocator), slots_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}
    ~ControlTexts();
    ControlTexts(const ControlTexts&) = delete;
    ControlTexts& operator=(const ControlTexts&) = delete;
    ControlTexts(ControlTexts&& other) noexcept = default;
    ControlTexts& operator=(ControlTexts&&) = delete;

    // A text that the player gave a text input.
    struct Entry {
        // The node of the input in the bound tree.
        NodeIndex node;
        char* data;
        std::uint32_t size;
        std::uint32_t capacity;
        // The input has data-value: the text shows only until the next
        // update, which reads the host value.
        bool pending;
    };

    // The entry of the input `node`, or null.
    [[nodiscard]] const Entry* find(NodeIndex node) const noexcept;
    // Sets the text of the input `node`. Gives Error::out_of_memory when the
    // host has no memory; then nothing changes.
    std::expected<void, Error> set(NodeIndex node, std::string_view text, bool pending) noexcept;
    // Moves each entry to the node that `remap` gives for its node, and
    // removes the entries of nodes that are gone (no_node).
    template <class Remap> void remap(Remap remap) noexcept {
        for (std::size_t index = slots_.size(); index-- > 0;) {
            const NodeIndex now = remap(slots_[index].node);
            if (now == no_node) {
                remove(index);
            } else {
                slots_[index].node = now;
            }
        }
    }
    // Calls `visit` with each entry.
    template <class Visit> void visit(Visit visit) const noexcept {
        for (const Entry& entry : slots_.span()) {
            visit(entry);
        }
    }
    // Removes the pending entries. Gives true when there was one.
    bool end_pending() noexcept;

  private:
    void remove(std::size_t index) noexcept;
    void release(const Entry& entry) const noexcept;

    HostAllocator allocator_;
    Array<Entry> slots_;
};

// A hash of a text (FNV-1a), to compare the text of a text input with its
// text at the last change event.
std::uint64_t text_hash(std::string_view text) noexcept;

// The state of a form control that its attributes do not give.
struct ControlState {
    // The player changed the check of a checkbox that has no data-value:
    // the checked attribute does not give it any more, as in HTML.
    bool dirty = false;
    // The player changed the value of a control with data-value, and the
    // next update reads the host value again. Until then the control shows
    // the change.
    bool pending = false;
    // The value of a range that the player changed, when `dirty` or
    // `pending`.
    double number = 0.0;
    // The byte offset of the caret in the text of a text input, when
    // `has_caret`; else the caret is at the end of the text.
    std::uint32_t caret = 0;
    bool has_caret = false;
    // A hash of the text of a text input at the focus or at the last change
    // event: Enter or blur gives change when the text is not the same.
    std::uint64_t change_base = 0;
    // A hash of the text of a text input that the host gave at the last
    // bind, or that the player wrote to the host value. A new text from the
    // host is not a change of the player, so it moves change_base too, as a
    // script change of the value does in a browser.
    std::uint64_t host_text = 0;
    // How far the text of a focused text input moves left, so that its
    // caret shows.
    float scroll = 0.0F;
    // A warning told the host that the player cannot change the bound
    // value.
    bool reported_write = false;
};

} // namespace rakit::ui
