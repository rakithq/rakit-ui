#pragma once

#include "core/animation.hpp"
#include "core/array.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/keyframes.hpp"
#include "core/layout.hpp"
#include "core/length_formulas.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {

// An animation that came to its end.
struct EndedAnimation {
    NodeIndex node;
    // The place of the name of its @keyframes rule (see
    // Animations::ended_name()).
    std::uint32_t first_character;
    std::uint32_t name_length;
    // The duration of all its iterations in seconds.
    float elapsed;
};

// The CSS animations of the elements of one document (CSS Animations 1). An
// animation stays here after its end, as long as its element has it. Time
// moves only by advance(): the library has no clock.
class Animations {
  public:
    explicit Animations(const HostAllocator& allocator) noexcept
        : allocator_(allocator), list_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          values_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          used_boxes_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          ended_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          ended_names_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    // The time of one animation of an element.
    struct Animation {
        NodeIndex node = no_node;
        // The place in animation-name.
        std::uint32_t item = 0;
        std::string_view name;
        // In seconds since its start, with the delay.
        double elapsed = 0.0;
        // It is after its end, and gave its ended record.
        bool ended = false;
    };

    [[nodiscard]] bool empty() const noexcept { return list_.empty(); }

    // The animations after a style change: the ones of `keyframes` whose
    // element and parents have a display other than none in `styles`. An
    // animation that the element had before, with the same name, keeps its
    // time (CSS Animations 1, section 3.1); the others start. `remap` gives
    // for each old node its new node or no_node, and is empty when the nodes
    // stay the same. Gives Error::out_of_memory when the host has no memory.
    [[nodiscard]] std::expected<Array<Animation>, Error>
    after_change(const KeyframeSet& keyframes, std::span<const Style> styles, const Dom& dom,
                 std::span<const NodeIndex> remap) const noexcept;
    // Uses the list of after_change().
    void take(Array<Animation> list) noexcept { list_ = std::move(list); }
    // The first advance() moves no time, so that the animations of a new
    // document show their start in its first frame, also after a long load.
    void start_at_next_advance() noexcept { holds_time_ = true; }

    // Moves the time of each animation that is not paused forward by
    // `seconds`. An animation that comes to its end gives an ended record.
    // Gives true when a value can have changed. Gives Error::out_of_memory,
    // with no change, when the host has no memory.
    std::expected<bool, Error> advance(double seconds, const KeyframeSet& keyframes) noexcept;

    // Computes values() for the time now. `boxes` are the boxes of the last
    // layout. Gives Error::out_of_memory when the host has no memory.
    std::expected<void, Error> sample(const KeyframeSet& keyframes,
                                      std::span<const LayoutBox> boxes,
                                      LengthFormulas& formulas) noexcept;
    // True when an element with an animated transform has another size in
    // `boxes` than at the last sample(): a mix of two different transforms
    // uses the size, so it needs a new sample().
    [[nodiscard]] bool uses_other_boxes(std::span<const LayoutBox> boxes) const noexcept;
    // The values that the animations gave at the last sample(), in node
    // order, one for each property of a node. They are valid until the next
    // sweep of the formulas.
    [[nodiscard]] std::span<const StyleOverride> values() const noexcept { return values_.span(); }

    // Adds each property that an animation of `list` changes now to
    // `properties`. Gives Error::out_of_memory when the host has no memory.
    static std::expected<void, Error> add_properties(std::span<const Animation> list,
                                                     const KeyframeSet& keyframes,
                                                     Array<NodeProperty>& properties) noexcept;

    // The animations that came to their end since the last clear_ended().
    [[nodiscard]] std::span<const EndedAnimation> ended() const noexcept { return ended_.span(); }
    [[nodiscard]] std::string_view ended_name(const EndedAnimation& ended) const noexcept {
        return std::string_view(ended_names_.data(), ended_names_.size())
            .substr(ended.first_character, ended.name_length);
    }
    void clear_ended() noexcept {
        ended_.clear();
        ended_names_.clear();
    }

  private:
    // The size of an element at the last sample().
    struct UsedBox {
        NodeIndex node;
        float width;
        float height;
    };

    // Notes the size of an element whose animation has `values`, when they have
    // a transform.
    std::expected<void, Error> note_box(NodeIndex node, const LayoutBox& box,
                                        std::span<const KeyframeValue> values) noexcept;

    HostAllocator allocator_;
    // In the order of the nodes and their items.
    Array<Animation> list_;
    Array<StyleOverride> values_;
    Array<UsedBox> used_boxes_;
    Array<EndedAnimation> ended_;
    // Copies of the names, which can live longer than the style sheets.
    Array<char> ended_names_;
    bool holds_time_ = false;
};

} // namespace rakit::ui
