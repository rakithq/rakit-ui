#pragma once

#include "core/animation.hpp"
#include "core/array.hpp"
#include "core/dom.hpp"
#include "core/easing.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/layout.hpp"
#include "core/style.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

// A transition that came to its end.
struct EndedTransition {
    NodeIndex node;
    Property property;
    // The duration of the transition in seconds.
    float elapsed;
};

// The running CSS transitions of one document (CSS Transitions 1). Time
// moves only by advance(): the library has no clock.
class Transitions {
  public:
    explicit Transitions(const HostAllocator& allocator) noexcept
        : allocator_(allocator), running_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          ended_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    [[nodiscard]] bool empty() const noexcept { return running_.empty(); }

    // Moves the time of each transition forward by `seconds`. A transition
    // that comes to its end goes away and gives an ended record. Gives true
    // when a value changed. Gives Error::out_of_memory, with no change, when
    // the host has no memory.
    std::expected<bool, Error> advance(double seconds) noexcept;

    // The inputs of a style change of a document.
    struct StyleChange {
        // The shown styles before the change, of the nodes before the change.
        std::span<const Style> before;
        // The styles of the new nodes, with no transitions (the after-change
        // styles).
        std::span<const Style> after;
        // For each old node, its new node or no_node. Empty when the nodes
        // stay the same.
        std::span<const NodeIndex> remap;
        // The new tree.
        const Dom* dom;
        // The boxes of the last layout, of the new nodes.
        std::span<const LayoutBox> boxes;
    };

    // Starts, changes and stops the transitions after a style change (CSS
    // Transitions 1, section 3). Gives true when a transition starts or
    // stops. Gives Error::out_of_memory when the host has no memory: then
    // the transitions that started are not there.
    std::expected<bool, Error> change_styles(const StyleChange& change) noexcept;

    // Writes the value of each running transition at the time now into the
    // styles of their nodes, and gives the changed values of color,
    // text-shadow and accent-color to the children that inherit them.
    // `nodes` are the nodes of the styles, parents before children.
    // Border widths snap to the device pixels of `pixel_ratio`.
    void apply(std::span<Style> styles, std::span<const Node> nodes,
               float pixel_ratio) const noexcept;

    // The values of the running transitions in node order, for the cascade.
    // Gives Error::out_of_memory when the host has no memory.
    [[nodiscard]] std::expected<Array<StyleOverride>, Error>
    overrides(const HostAllocator& allocator) const noexcept;

    // True when a running transition changes a property for which
    // `test` is true.
    template <class Test> [[nodiscard]] bool any_property(Test test) const noexcept {
        for (const Running& running : running_.span()) {
            if (test(running.property)) {
                return true;
            }
        }
        return false;
    }

    // The transitions that came to their end since the last call.
    [[nodiscard]] std::span<const EndedTransition> ended() const noexcept { return ended_.span(); }
    void clear_ended() noexcept { ended_.clear(); }

  private:
    struct Running {
        NodeIndex node;
        Property property;
        // The values to mix, after prepare_interpolation().
        AnimatedValue from;
        AnimatedValue to;
        // The end value as the style gives it, to find a changed target.
        AnimatedValue end;
        // The start value that a transition back goes to (CSS Transitions 1,
        // section 3: reversing-adjusted start value).
        AnimatedValue reversing_start;
        double shortening;
        // In seconds. The time since the start includes the delay.
        double delay;
        double duration;
        double elapsed;
        Easing easing;
        LinearPoints points;
    };

    // The output of the timing function at the time now: 0 before the end
    // of the delay.
    [[nodiscard]] double eased_progress(const Running& running) const noexcept;
    [[nodiscard]] AnimatedValue value_now(const Running& running) const noexcept;
    // The index in running_ of the transition of `property` of `node`, or
    // running_.size().
    [[nodiscard]] std::size_t find(NodeIndex node, Property property) const noexcept;
    // Removes the transitions whose node is no_node, and keeps the order of
    // the others.
    void remove_marked() noexcept;
    // Puts the transitions in node order.
    void sort() noexcept;
    std::expected<bool, Error> change(const StyleChange& change) noexcept;

    HostAllocator allocator_;
    // In node order.
    Array<Running> running_;
    Array<EndedTransition> ended_;
};

} // namespace rakit::ui
