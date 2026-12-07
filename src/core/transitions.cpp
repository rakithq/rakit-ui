#include "core/transitions.hpp"

#include "core/animation.hpp"
#include "core/array.hpp"
#include "core/dom.hpp"
#include "core/easing.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/layout.hpp"
#include "core/style.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <utility>

namespace rakit::ui {
namespace {

// The transition settings of one property of an element: the last item of
// transition-property that names the property, and the items of the other
// longhands at the same place (a shorter list repeats).
struct Setting {
    float duration;
    float delay;
    // The item of transition-timing-function, read with its points when a
    // transition starts.
    std::size_t timing_item;
};

const TransitionTokens& longhand_value(const Style& style, Property longhand) noexcept {
    return std::span(style.transitions)[static_cast<std::size_t>(longhand) -
                                        static_cast<std::size_t>(Property::transition_property)];
}

// True when an item of transition-property names `property`.
bool names(const TransitionTarget& target, Property property) noexcept {
    switch (target.kind) {
    case TransitionTargetKind::all:
        return true;
    case TransitionTargetKind::property:
        for (const Property longhand : longhands_of(target.property)) {
            if (longhand == property) {
                return true;
            }
        }
        return false;
    case TransitionTargetKind::none:
    case TransitionTargetKind::unknown:
        return false;
    }
    return false;
}

// Finds the setting of `property` in `style`. Gives false when no item of
// transition-property names it.
bool find_setting(const Style& style, Property property, Setting& setting) noexcept {
    const TransitionTokens& targets = longhand_value(style, Property::transition_property);
    const std::size_t count = transition_item_count(targets);
    for (std::size_t index = count; index-- > 0;) {
        const TransitionItem item =
            read_transition_item(targets, Property::transition_property, index, nullptr);
        if (!names(item.target, property)) {
            continue;
        }
        const auto item_of = [&style, index](Property longhand) noexcept {
            return index % transition_item_count(longhand_value(style, longhand));
        };
        setting = Setting{
            .duration = read_transition_item(longhand_value(style, Property::transition_duration),
                                             Property::transition_duration,
                                             item_of(Property::transition_duration), nullptr)
                            .duration,
            .delay = read_transition_item(longhand_value(style, Property::transition_delay),
                                          Property::transition_delay,
                                          item_of(Property::transition_delay), nullptr)
                         .delay,
            .timing_item = item_of(Property::transition_timing_function),
        };
        return true;
    }
    return false;
}

// True when the style can give a transition: a duration or a delay that is
// not the initial 0s.
bool has_settings(const Style& style) noexcept {
    return longhand_value(style, Property::transition_duration).data != nullptr ||
           longhand_value(style, Property::transition_delay).data != nullptr;
}

// True when the element and each of its parents have a display other than
// none in the after-change styles: only such an element can have
// transitions.
bool is_rendered(const Dom& dom, std::span<const Style> styles, NodeIndex node) noexcept {
    for (NodeIndex index = node; index != no_node; index = dom.nodes()[index].parent) {
        if (styles[index].display == Display::none) {
            return false;
        }
    }
    return true;
}

// The time from the start to the end of a transition: the delay can be
// negative.
double combined_duration(const Setting& setting) noexcept {
    return static_cast<double>(setting.duration < 0.0F ? 0.0F : setting.duration) +
           static_cast<double>(setting.delay);
}

} // namespace

std::expected<bool, Error> Transitions::advance(double seconds) noexcept {
    if (seconds == 0.0 || running_.empty()) {
        return false;
    }
    if (const std::expected<void, Error> reserved = ended_.reserve(ended_.size() + running_.size());
        !reserved) {
        return std::unexpected(reserved.error());
    }
    for (Running& running : running_.span()) {
        running.elapsed += seconds;
        if (running.elapsed >= running.delay + running.duration) {
            ended_.push_back_within_capacity(EndedTransition{
                .node = running.node,
                .property = running.property,
                .elapsed = static_cast<float>(running.duration),
            });
            running.node = no_node;
        }
    }
    remove_marked();
    return true;
}

std::expected<bool, Error> Transitions::change_styles(const StyleChange& change) noexcept {
    // The change works on a copy, so that a failure leaves the transitions
    // as they were.
    Array<Running> saved(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> copied = saved.append(running_.span()); !copied) {
        return std::unexpected(copied.error());
    }
    const std::expected<bool, Error> changed = this->change(change);
    if (!changed) {
        running_ = std::move(saved);
    }
    sort();
    return changed;
}

std::expected<bool, Error> Transitions::change(const StyleChange& change) noexcept {
    bool changed = false;
    // The transitions follow their nodes. A node that went away stops its
    // transitions.
    if (!change.remap.empty()) {
        for (Running& running : running_.span()) {
            running.node =
                running.node < change.remap.size() ? change.remap[running.node] : no_node;
            changed = changed || running.node == no_node;
        }
        remove_marked();
    }
    const std::span<const Node> nodes = change.dom->nodes();
    for (NodeIndex old_node = 0; old_node < change.before.size(); ++old_node) {
        const NodeIndex node = change.remap.empty() ? old_node : change.remap[old_node];
        if (node == no_node || node >= change.after.size() ||
            nodes[node].kind != NodeKind::element) {
            continue;
        }
        const Style& before_style = change.before[old_node];
        const Style& after_style = change.after[node];
        bool has_running = false;
        for (const Running& running : running_.span()) {
            has_running = has_running || running.node == node;
        }
        if (!has_running && !has_settings(after_style)) {
            continue;
        }
        const bool rendered = node < change.boxes.size() && change.boxes[node].displayed &&
                              is_rendered(*change.dom, change.after, node);
        const float width = node < change.boxes.size() ? change.boxes[node].width : 0.0F;
        const float height = node < change.boxes.size() ? change.boxes[node].height : 0.0F;
        for (std::size_t number = 0; number < longhand_count; ++number) {
            const auto property = static_cast<Property>(number);
            if (!is_animatable(property)) {
                continue;
            }
            const std::size_t index = find(node, property);
            if (index == running_.size() && !has_settings(after_style)) {
                continue;
            }
            const AnimatedValue before = read_animated(property, before_style);
            const AnimatedValue after = read_animated(property, after_style);
            Setting setting{};
            const bool matched = find_setting(after_style, property, setting);
            const bool can_start = matched && rendered && combined_duration(setting) > 0.0;
            double shortening = 1.0;
            AnimatedValue reversing_start = before;
            if (index != running_.size()) {
                Running& running = running_[index];
                if (matched && rendered && same_animated(property, running.end, after)) {
                    continue;
                }
                // Any other change stops the running transition. A transition
                // back to its start is shorter by the part it ran (CSS
                // Transitions 1, section 3, step 4).
                const bool reverses = same_animated(property, running.reversing_start, after);
                const double factor =
                    (eased_progress(running) * running.shortening) + (1.0 - running.shortening);
                const AnimatedValue old_end = running.end;
                running.node = no_node;
                remove_marked();
                changed = true;
                if (!can_start || same_animated(property, before, after)) {
                    continue;
                }
                if (reverses) {
                    shortening = std::clamp(factor < 0.0 ? -factor : factor, 0.0, 1.0);
                    reversing_start = old_end;
                }
            } else if (!can_start || same_animated(property, before, after)) {
                continue;
            }
            AnimatedValue from = before;
            AnimatedValue to = after;
            if (!prepare_interpolation(property, from, to, width, height)) {
                continue;
            }
            if (const std::expected<void, Error> reserved = running_.reserve_one_more();
                !reserved) {
                return std::unexpected(reserved.error());
            }
            Running started{
                .node = node,
                .property = property,
                .from = from,
                .to = to,
                .end = after,
                .reversing_start = reversing_start,
                .shortening = shortening,
                .delay = static_cast<double>(setting.delay),
                .duration = static_cast<double>(setting.duration) * shortening,
                .elapsed = 0.0,
                .easing = {},
                .points = {},
            };
            if (setting.delay < 0.0F) {
                started.delay *= shortening;
            }
            started.easing =
                read_transition_item(
                    longhand_value(after_style, Property::transition_timing_function),
                    Property::transition_timing_function, setting.timing_item, &started.points)
                    .easing;
            running_.push_back_within_capacity(started);
            changed = true;
        }
    }
    return changed;
}

void Transitions::apply(std::span<Style> styles, std::span<const Node> nodes,
                        float pixel_ratio) const noexcept {
    constexpr std::array<Property, 3> inherited = {
        Property::color,
        Property::text_shadow,
        Property::accent_color,
    };
    bool inherits_changes = false;
    for (const Running& running : running_.span()) {
        inherits_changes = inherits_changes || inherited_bit(running.property) != 0;
    }
    std::size_t next = 0;
    for (NodeIndex node = 0; node < styles.size(); ++node) {
        // The parent has its final values: a child takes the inherited ones,
        // then its own transitions win over them.
        const NodeIndex parent = nodes[node].parent;
        if (inherits_changes && parent != no_node && styles[node].from_parent != 0) {
            for (const Property property : inherited) {
                if ((styles[node].from_parent & inherited_bit(property)) != 0) {
                    copy_value(property, styles[parent], styles[node]);
                }
            }
        }
        for (; next < running_.size() && running_[next].node == node; ++next) {
            write_animated(running_[next].property, value_now(running_[next]), styles[node],
                           pixel_ratio);
        }
    }
}

std::expected<Array<StyleOverride>, Error>
Transitions::overrides(const HostAllocator& allocator) const noexcept {
    Array<StyleOverride> list(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = list.reserve(running_.size()); !reserved) {
        return std::unexpected(reserved.error());
    }
    for (const Running& running : running_.span()) {
        list.push_back_within_capacity(StyleOverride{
            .node = running.node,
            .property = running.property,
            .value = value_now(running),
        });
    }
    return list;
}

double Transitions::eased_progress(const Running& running) const noexcept {
    const double active = running.elapsed - running.delay;
    if (active < 0.0) {
        return 0.0;
    }
    const double progress = running.duration > 0.0 ? std::min(active / running.duration, 1.0) : 1.0;
    return evaluate_easing(running.easing, running.points.span(), progress);
}

AnimatedValue Transitions::value_now(const Running& running) const noexcept {
    return interpolate(running.property, running.from, running.to, eased_progress(running));
}

std::size_t Transitions::find(NodeIndex node, Property property) const noexcept {
    for (std::size_t index = 0; index < running_.size(); ++index) {
        if (running_[index].node == node && running_[index].property == property) {
            return index;
        }
    }
    return running_.size();
}

void Transitions::sort() noexcept {
    std::sort(running_.span().begin(), running_.span().end(),
              [](const Running& first, const Running& second) noexcept {
                  return first.node < second.node;
              });
}

void Transitions::remove_marked() noexcept {
    std::size_t kept = 0;
    for (std::size_t index = 0; index < running_.size(); ++index) {
        if (running_[index].node != no_node) {
            if (kept != index) {
                running_[kept] = running_[index];
            }
            ++kept;
        }
    }
    running_.truncate(kept);
}

} // namespace rakit::ui
