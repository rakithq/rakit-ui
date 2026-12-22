#pragma once

#include "core/animation.hpp"
#include "core/array.hpp"
#include "core/color_mixes.hpp"
#include "core/dom.hpp"
#include "core/easing.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/layout.hpp"
#include "core/length_formulas.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <cstddef>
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
        const Dom* dom = nullptr;
        // The boxes of the last layout, of the new nodes.
        std::span<const LayoutBox> boxes;
        // When not empty, only the styles of these nodes changed, in node
        // order: `before` has one style for each of them, in the same order,
        // and the nodes stay the same (`remap` is empty).
        std::span<const NodeIndex> nodes;
        // The properties that an animation changes before or after the change,
        // sorted: they start no transition, as in a browser.
        std::span<const NodeProperty> animated;
        // The formulas of the lengths of `before` and `after`. The
        // transitions add theirs.
        LengthFormulas* formulas = nullptr;
    };

    // Starts, changes and stops the transitions after a style change (CSS
    // Transitions 1, section 3). Gives true when a transition starts or
    // stops. Gives Error::out_of_memory when the host has no memory: then
    // the transitions that started are not there.
    std::expected<bool, Error> change_styles(const StyleChange& change) noexcept;

    // Writes the values of `below`, which are in node order, and the value of
    // each running transition at the time now into the
    // styles of their nodes, and gives the changed values of color,
    // text-shadow and accent-color to the children that inherit them.
    // `nodes` are the nodes of the styles, parents before children.
    // `mixes` has the color-mix() values of the styles, which follow the
    // color. Border widths snap to the device pixels of `pixel_ratio`.
    void apply(std::span<Style> styles, std::span<const Node> nodes, ColorMixResolver& mixes,
               float pixel_ratio, std::span<const StyleOverride> below = {}) const noexcept;

    // The values of `below`, which are in node order, and of the running
    // transitions, in node order, for the cascade. The transitions of a node
    // come last, so that they win. Gives Error::out_of_memory when the host
    // has no memory.
    [[nodiscard]] std::expected<Array<StyleOverride>, Error>
    overrides(std::span<const StyleOverride> below, const HostAllocator& allocator) const noexcept;

    // Keeps the formulas of the running transitions in a sweep.
    void keep_formulas(LengthFormulas& formulas) const noexcept;

    // True when a running transition changes a property for which
    // `test` is true.
    template <class Test> [[nodiscard]] bool any_property(Test test) const noexcept {
        return std::ranges::any_of(
            running_.span(), [&test](const Running& running) { return test(running.property); });
    }

    // The transitions that came to their end since the last call.
    [[nodiscard]] std::span<const EndedTransition> ended() const noexcept { return ended_.span(); }
    void clear_ended() noexcept { ended_.clear(); }

  private:
    struct Running {
        NodeIndex node = no_node;
        Property property = Property::font_size;
        // The values to mix, after prepare_interpolation().
        AnimatedValue from;
        AnimatedValue goal;
        // The end value as the style gives it, to find a changed target.
        AnimatedValue end;
        // The start value that a transition back goes to (CSS Transitions 1,
        // section 3: reversing-adjusted start value).
        AnimatedValue reversing_start;
        double shortening = 1.0;
        // In seconds. The time since the start includes the delay.
        double delay = 0.0;
        double duration = 0.0;
        double elapsed = 0.0;
        Easing easing;
        LinearPoints points;
        // A change of styles stopped it: it goes away at the end of the
        // change.
        bool stopped = false;
    };

    // The output of the timing function at the time now: its output at 0
    // during the delay.
    [[nodiscard]] static double eased_progress(const Running& running) noexcept;
    [[nodiscard]] static AnimatedValue value_now(const Running& running) noexcept;
    // During a change of styles: the index in running_ of the transition of
    // `property` of `node` that is not stopped, or running_.size().
    [[nodiscard]] std::size_t find(NodeIndex node, Property property) const noexcept;
    // During a change of styles: the index of the first transition of `node`
    // in the sorted transitions, or searchable_.
    [[nodiscard]] std::size_t first_of(NodeIndex node) const noexcept;
    // Removes the transitions whose node is no_node, and keeps the order of
    // the others.
    void remove_marked() noexcept;
    // Puts the transitions in node order.
    void sort() noexcept;
    std::expected<bool, Error> change(const StyleChange& change) noexcept;
    // Moves each transition to the new node of its node. Gives true when a
    // node went away with its transitions.
    bool follow_nodes(std::span<const NodeIndex> remap) noexcept;
    // One element of a style change.
    struct ElementChange {
        NodeIndex node = no_node;
        const Style* before = nullptr;
        const Style* after = nullptr;
        // True when the element has a box before the change and display is
        // not none after it.
        bool rendered = false;
        // The border box size of the last layout.
        float width = 0.0F;
        float height = 0.0F;
        std::span<const NodeProperty> animated;
        LengthFormulas* formulas = nullptr;
    };
    static ElementChange element_change(const StyleChange& change, const Style& before,
                                        NodeIndex node) noexcept;
    // Starts, keeps or stops the transitions of all animatable properties of
    // one element. Gives true when a transition starts or stops.
    std::expected<bool, Error> change_element(const ElementChange& element) noexcept;
    // Writes the values of `below` and of the transitions of one element into
    // its style.
    static void apply_node(std::span<const StyleOverride> below,
                           std::span<const Running> transitions, ColorMixResolver& mixes,
                           Style& style, float pixel_ratio) noexcept;
    // Starts, keeps or stops the transition of one property of an element.
    // Gives true when a transition starts or stops.
    std::expected<bool, Error> change_property(const ElementChange& element,
                                               Property property) noexcept;

    HostAllocator allocator_;
    // In node order, but during a change of styles.
    Array<Running> running_;
    // During a change of styles: the transitions before it, which are in
    // node order.
    std::size_t searchable_ = 0;
    Array<EndedTransition> ended_;
};

} // namespace rakit::ui
