#include "core/animations.hpp"

#include "core/animation.hpp"
#include "core/array.hpp"
#include "core/dom.hpp"
#include "core/easing.hpp"
#include "core/error.hpp"
#include "core/keyframes.hpp"
#include "core/layout.hpp"
#include "core/length_formulas.hpp"
#include "core/math.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <utility>

namespace rakit::ui {
namespace {

// The phases of an animation (Web Animations 1, section 4.5.5).
enum class Phase : std::uint8_t {
    before,
    active,
    after,
};

// The duration of all iterations: 0 for a duration of 0s, also with infinite
// iterations.
double active_duration(const AnimationItem& settings) noexcept {
    return settings.duration == 0.0F || settings.iterations == 0.0F
               ? 0.0
               : static_cast<double>(settings.duration) * static_cast<double>(settings.iterations);
}

// The error that the floats of times, durations and offsets can give, as a part
// of an iteration: a time this near to a step, a keyframe or the start or end
// of an iteration is at it.
constexpr double tolerance = 1e-6;

Phase phase_at(const AnimationItem& settings, double elapsed) noexcept {
    const double active = elapsed - static_cast<double>(settings.delay) +
                          (tolerance * static_cast<double>(settings.duration));
    if (active < 0.0) {
        return Phase::before;
    }
    return active >= active_duration(settings) ? Phase::after : Phase::active;
}

// Where an animation is in its keyframes.
struct Progress {
    // From 0 to 1.
    double place;
    // The before flag of steps() (CSS Easing 2, section 2.3.1).
    bool before;
};

// True when the animation gives values at the time `elapsed`.
bool has_effect(const AnimationItem& settings, double elapsed) noexcept {
    switch (phase_at(settings, elapsed)) {
    case Phase::before:
        return settings.fill == AnimationFill::backwards || settings.fill == AnimationFill::both;
    case Phase::after:
        return settings.fill == AnimationFill::forwards || settings.fill == AnimationFill::both;
    case Phase::active:
        break;
    }
    return true;
}

// The progress of an animation with an effect (Web Animations 1, sections
// 4.8 to 4.10).
Progress progress_at(const AnimationItem& settings, double elapsed) noexcept {
    const Phase phase = phase_at(settings, elapsed);
    const double whole = active_duration(settings);
    const double active =
        std::clamp(elapsed - static_cast<double>(settings.delay), 0.0, std::max(whole, 0.0));
    const auto iterations = static_cast<double>(settings.iterations);
    double overall = 0.0;
    if (settings.duration == 0.0F) {
        overall = phase == Phase::before ? 0.0 : iterations;
    } else {
        overall = active / static_cast<double>(settings.duration);
        // Frames that add up to the end of an iteration show the start of the
        // next one, never the last keyframe for one frame.
        constexpr double half = 0.5;
        const double nearest = floor_of(overall + half);
        overall = size_of(overall - nearest) <= tolerance ? nearest : overall;
    }
    const bool never_ends = overall == std::numeric_limits<double>::infinity();
    double place = never_ends ? 0.0 : overall - floor_of(overall);
    if (place == 0.0 && phase == Phase::after && iterations != 0.0) {
        // The end of the last iteration, not the start of the next one.
        place = 1.0;
    }
    const double iteration = place == 1.0 ? floor_of(overall) - 1.0 : floor_of(overall);
    const bool odd = !never_ends && iteration != 2.0 * floor_of(iteration / 2.0);
    const bool reversed = settings.direction == AnimationDirection::reverse ||
                          (settings.direction == AnimationDirection::alternate && odd) ||
                          (settings.direction == AnimationDirection::alternate_reverse && !odd);
    return Progress{
        .place = reversed ? 1.0 - place : place,
        .before = reversed ? phase == Phase::after : phase == Phase::before,
    };
}

// The output of a timing function. `timing` and `item` have the points of
// linear().
double ease(const Easing& easing, const ListTokens& timing, std::size_t item, double input,
            bool before) noexcept {
    if (easing.kind == EasingKind::linear_points) {
        LinearPoints points;
        (void)read_animation_item(timing, Property::animation_timing_function, item, &points);
        return evaluate_easing(easing, points.span(), input);
    }
    if (easing.kind == EasingKind::steps) {
        // With the before flag, the step before still counts at the start of
        // a step.
        if (before) {
            return input <= tolerance ? 0.0 : evaluate_easing(easing, {}, input - tolerance);
        }
        return evaluate_easing(easing, {}, std::min(input + tolerance, 1.0));
    }
    return evaluate_easing(easing, {}, input);
}

// Calls `use` with the values of each property of `values`, which are in the
// order of the properties, until it gives an error.
template <class Use>
std::expected<void, Error> for_each_property(std::span<const KeyframeValue> values,
                                             Use use) noexcept {
    while (!values.empty()) {
        const Property property = values.front().property;
        const auto end =
            std::ranges::find_if(values, [property](const KeyframeValue& value) noexcept {
                return value.property != property;
            });
        const auto count = static_cast<std::size_t>(end - values.begin());
        if (const std::expected<void, Error> used = use(property, values.first(count)); !used) {
            return used;
        }
        values = values.subspan(count);
    }
    return {};
}

// Gives `animation` the time of the animation with its name in `old`, which
// starts with the old animations of its element.
void continue_time(std::span<Animations::Animation> old, const AnimationItem& settings,
                   Animations::Animation& animation) noexcept {
    for (Animations::Animation& before : old) {
        if (before.node != animation.node) {
            return;
        }
        // An old animation that is in the new list has no name any more.
        if (before.name == animation.name) {
            animation.elapsed = before.elapsed;
            // New settings can give an ended animation a new end.
            animation.ended = before.ended && phase_at(settings, animation.elapsed) == Phase::after;
            before.name = {};
            return;
        }
    }
}

} // namespace

std::expected<Array<Animations::Animation>, Error>
Animations::after_change(const KeyframeSet& keyframes, std::span<const Style> styles,
                         const Dom& dom, std::span<const NodeIndex> remap) const noexcept {
    Array<Animation> list(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    Array<Animation> old(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    if (keyframes.animations.empty()) {
        return list;
    }
    if (const std::expected<void, Error> reserved = list.reserve(keyframes.animations.size());
        !reserved) {
        return std::unexpected(reserved.error());
    }
    if (const std::expected<void, Error> reserved = old.reserve(list_.size()); !reserved) {
        return std::unexpected(reserved.error());
    }
    for (Animation animation : list_.span()) {
        if (!remap.empty()) {
            animation.node = animation.node < remap.size() ? remap[animation.node] : no_node;
        }
        if (animation.node != no_node) {
            old.push_back_within_capacity(animation);
        }
    }
    const auto place = [](const Animation& each) noexcept {
        return std::pair(each.node, each.item);
    };
    std::ranges::sort(old.span(), {}, place);
    std::span<Animation> left = old.span();
    for (const ElementAnimation& each : keyframes.animations.span()) {
        if (!is_rendered(dom, styles, each.node)) {
            continue;
        }
        while (!left.empty() && left.front().node < each.node) {
            left = left.subspan(1);
        }
        Animation animation{.node = each.node, .item = each.item, .name = each.settings.name};
        continue_time(left, each.settings, animation);
        list.push_back_within_capacity(animation);
    }
    return list;
}

std::expected<bool, Error> Animations::advance(double seconds,
                                               const KeyframeSet& keyframes) noexcept {
    if (list_.empty()) {
        holds_time_ = false;
        return false;
    }
    // Room for all end records first, so that a failure changes nothing.
    if (const std::expected<void, Error> reserved = ended_.reserve_more(list_.size()); !reserved) {
        return std::unexpected(reserved.error());
    }
    std::size_t name_bytes = 0;
    for (const Animation& animation : list_.span()) {
        name_bytes += animation.name.size();
    }
    if (const std::expected<void, Error> reserved = ended_names_.reserve_more(name_bytes);
        !reserved) {
        return std::unexpected(reserved.error());
    }
    const double step = holds_time_ ? 0.0 : seconds;
    holds_time_ = false;
    bool changed = false;
    for (Animation& animation : list_.span()) {
        const ElementAnimation* const each = keyframes.find(animation.node, animation.item);
        if (each == nullptr) {
            continue;
        }
        const Phase before = phase_at(each->settings, animation.elapsed);
        animation.elapsed += each->settings.paused ? 0.0 : step;
        const Phase now = phase_at(each->settings, animation.elapsed);
        const bool moved = step != 0.0 && !each->settings.paused;
        changed = changed || (moved && (now != before || now == Phase::active));
        if (now == Phase::after && !animation.ended) {
            ended_.push_back_within_capacity(EndedAnimation{
                .node = animation.node,
                .first_character = static_cast<std::uint32_t>(ended_names_.size()),
                .name_length = static_cast<std::uint32_t>(animation.name.size()),
                .elapsed = static_cast<float>(active_duration(each->settings)),
            });
            ended_names_.append_within_capacity(animation.name);
        }
        animation.ended = now == Phase::after;
    }
    return changed;
}

namespace {

// The value of a property at a place of an animation. `values` are its
// keyframes, with one at 0 and one at 1. `below` is the value that the
// animations before this one give, or null.
std::expected<AnimatedValue, Error> value_at(const ElementAnimation& animation,
                                             std::span<const KeyframeValue> values,
                                             const AnimatedValue* below, const Progress& progress,
                                             const LayoutBox& box,
                                             LengthFormulas& formulas) noexcept {
    std::size_t next = 1;
    while (next + 1 < values.size() &&
           static_cast<double>(values[next].offset) <= progress.place + tolerance) {
        ++next;
    }
    const KeyframeValue& first = values[next - 1];
    const KeyframeValue& second = values[next];
    const auto start = static_cast<double>(first.offset);
    const double input = std::clamp(
        (progress.place - start) / (static_cast<double>(second.offset) - start), 0.0, 1.0);
    const bool own_timing = !first.timing.tokens().empty();
    const double output = own_timing ? ease(first.easing, first.timing, 0, input, progress.before)
                                     : ease(animation.settings.easing, animation.timing,
                                            animation.timing_item, input, progress.before);
    const auto value_of = [below](const KeyframeValue& value) noexcept -> const AnimatedValue& {
        return value.keyframe == 0 && below != nullptr ? *below : value.value;
    };
    // An exact end needs no mix: a mix can change the form of the value, for
    // example of a transform.
    if (output == 0.0) {
        return value_of(first);
    }
    if (output == 1.0) {
        return value_of(second);
    }
    AnimatedValue from = value_of(first);
    AnimatedValue goal = value_of(second);
    const std::expected<bool, Error> prepared =
        prepare_interpolation(first.property, from, goal, box.width, box.height, formulas);
    if (!prepared) {
        return std::unexpected(prepared.error());
    }
    if (!*prepared) {
        // The values cannot mix: the change comes in the middle.
        constexpr double middle = 0.5;
        return output < middle ? value_of(first) : value_of(second);
    }
    return interpolate(first.property, from, goal, output);
}

} // namespace

std::expected<void, Error> Animations::sample(const KeyframeSet& keyframes,
                                              std::span<const LayoutBox> boxes,
                                              LengthFormulas& formulas) noexcept {
    values_.clear();
    used_boxes_.clear();
    std::size_t first = 0;
    NodeIndex node = no_node;
    for (const Animation& animation : list_.span()) {
        const ElementAnimation* const each = keyframes.find(animation.node, animation.item);
        if (each == nullptr || !has_effect(each->settings, animation.elapsed)) {
            continue;
        }
        if (animation.node != node) {
            node = animation.node;
            first = values_.size();
        }
        const Progress progress = progress_at(each->settings, animation.elapsed);
        const LayoutBox box = node < boxes.size() ? boxes[node] : LayoutBox{};
        const auto add =
            [&](Property property,
                std::span<const KeyframeValue> values) noexcept -> std::expected<void, Error> {
            const std::span<StyleOverride> of_node = values_.span().subspan(first);
            const auto known = std::ranges::find(of_node, property, &StyleOverride::property);
            const bool has_below = known != of_node.end();
            const std::expected<AnimatedValue, Error> value = value_at(
                *each, values, has_below ? &known->value : nullptr, progress, box, formulas);
            if (!value) {
                return std::unexpected(value.error());
            }
            if (has_below) {
                known->value = *value;
                return {};
            }
            return values_.push_back(
                StyleOverride{.node = node, .property = property, .value = *value});
        };
        if (const std::expected<void, Error> added =
                for_each_property(keyframes.values_of(*each), add).and_then([&] noexcept {
                    return note_box(node, box, keyframes.values_of(*each));
                });
            !added) {
            values_.clear();
            return added;
        }
    }
    return {};
}

std::expected<void, Error> Animations::add_properties(std::span<const Animation> list,
                                                      const KeyframeSet& keyframes,
                                                      Array<NodeProperty>& properties) noexcept {
    for (const Animation& animation : list) {
        const ElementAnimation* const each = keyframes.find(animation.node, animation.item);
        if (each == nullptr || !has_effect(each->settings, animation.elapsed)) {
            continue;
        }
        const auto add = [&](Property property,
                             std::span<const KeyframeValue> /*values*/) noexcept {
            return properties.push_back(NodeProperty{.node = animation.node, .property = property});
        };
        if (const std::expected<void, Error> added =
                for_each_property(keyframes.values_of(*each), add);
            !added) {
            return added;
        }
    }
    return {};
}

std::expected<void, Error> Animations::note_box(NodeIndex node, const LayoutBox& box,
                                                std::span<const KeyframeValue> values) noexcept {
    if (!std::ranges::contains(values, Property::transform, &KeyframeValue::property)) {
        return {};
    }
    return used_boxes_.push_back(UsedBox{.node = node, .width = box.width, .height = box.height});
}

bool Animations::uses_other_boxes(std::span<const LayoutBox> boxes) const noexcept {
    return std::ranges::any_of(used_boxes_.span(), [boxes](const UsedBox& used) noexcept {
        return used.node < boxes.size() &&
               (boxes[used.node].width != used.width || boxes[used.node].height != used.height);
    });
}

} // namespace rakit::ui
