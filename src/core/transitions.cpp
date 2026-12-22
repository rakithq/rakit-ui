#include "core/transitions.hpp"

#include "core/animation.hpp"
#include "core/array.hpp"
#include "core/color_mixes.hpp"
#include "core/dom.hpp"
#include "core/easing.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/length_formulas.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <array>
#include <cstddef>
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
    const ListTokens& targets = transition_tokens(style, Property::transition_property);
    const std::size_t count = list_item_count(targets);
    for (std::size_t index = count; index-- > 0;) {
        const TransitionItem item =
            read_transition_item(targets, Property::transition_property, index, nullptr);
        if (!names(item.target, property)) {
            continue;
        }
        const auto item_of = [&style, index](Property longhand) noexcept {
            return index % list_item_count(transition_tokens(style, longhand));
        };
        setting = Setting{
            .duration =
                read_transition_item(transition_tokens(style, Property::transition_duration),
                                     Property::transition_duration,
                                     item_of(Property::transition_duration), nullptr)
                    .duration,
            .delay = read_transition_item(transition_tokens(style, Property::transition_delay),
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
    return transition_tokens(style, Property::transition_duration).data != nullptr ||
           transition_tokens(style, Property::transition_delay).data != nullptr;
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
    if (const std::expected<void, Error> reserved = ended_.reserve_more(running_.size());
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

bool Transitions::follow_nodes(std::span<const NodeIndex> remap) noexcept {
    bool removed = false;
    for (Running& running : running_.span()) {
        running.node = running.node < remap.size() ? remap[running.node] : no_node;
        removed = removed || running.node == no_node;
    }
    remove_marked();
    return removed;
}

Transitions::ElementChange Transitions::element_change(const StyleChange& change,
                                                       const Style& before,
                                                       NodeIndex node) noexcept {
    const bool has_box = node < change.boxes.size();
    return ElementChange{
        .node = node,
        .before = &before,
        .after = &change.after[node],
        .rendered =
            has_box && change.boxes[node].displayed && is_rendered(*change.dom, change.after, node),
        .width = has_box ? change.boxes[node].width : 0.0F,
        .height = has_box ? change.boxes[node].height : 0.0F,
        .animated = change.animated,
        .formulas = change.formulas,
    };
}

std::expected<bool, Error> Transitions::change(const StyleChange& change) noexcept {
    // The transitions follow their nodes. A node that went away stops its
    // transitions.
    bool changed = !change.remap.empty() && follow_nodes(change.remap);
    sort();
    // find() searches the sorted transitions from before the change. The
    // change stops transitions with a mark and adds new ones at the end, so
    // that each step is quick also with many transitions.
    searchable_ = running_.size();
    const std::span<const Node> nodes = change.dom->nodes();
    if (!change.nodes.empty()) {
        for (std::size_t number = 0; number < change.nodes.size(); ++number) {
            const NodeIndex node = change.nodes[number];
            if (node >= change.after.size() || nodes[node].kind != NodeKind::element) {
                continue;
            }
            const std::expected<bool, Error> element_changed =
                change_element(element_change(change, change.before[number], node));
            if (!element_changed) {
                return std::unexpected(element_changed.error());
            }
            changed = changed || *element_changed;
        }
    }
    for (NodeIndex old_node = 0; change.nodes.empty() && old_node < change.before.size();
         ++old_node) {
        const NodeIndex node = change.remap.empty() ? old_node : change.remap[old_node];
        if (node == no_node || node >= change.after.size() ||
            nodes[node].kind != NodeKind::element) {
            continue;
        }
        const std::expected<bool, Error> element_changed =
            change_element(element_change(change, change.before[old_node], node));
        if (!element_changed) {
            return std::unexpected(element_changed.error());
        }
        changed = changed || *element_changed;
    }
    for (Running& running : running_.span()) {
        running.node = running.stopped ? no_node : running.node;
    }
    remove_marked();
    return changed;
}

std::expected<bool, Error> Transitions::change_element(const ElementChange& element) noexcept {
    if (first_of(element.node) == searchable_ && !has_settings(*element.after)) {
        return false;
    }
    bool changed = false;
    for (std::size_t number = 0; number < longhand_count; ++number) {
        const auto property = static_cast<Property>(number);
        if (!is_animatable(property)) {
            continue;
        }
        const std::expected<bool, Error> property_changed = change_property(element, property);
        if (!property_changed) {
            return std::unexpected(property_changed.error());
        }
        changed = changed || *property_changed;
    }
    return changed;
}

std::expected<bool, Error> Transitions::change_property(const ElementChange& element,
                                                        Property property) noexcept {
    const std::size_t index = find(element.node, property);
    const bool has_running = index != running_.size();
    if (!has_running && !has_settings(*element.after)) {
        return false;
    }
    const AnimatedValue before = read_animated(property, *element.before);
    const AnimatedValue after = read_animated(property, *element.after);
    if (!has_running && same_animated(property, before, after)) {
        return false;
    }
    Setting setting{};
    const bool matched = find_setting(*element.after, property, setting);
    const bool animated = std::ranges::binary_search(
        element.animated, NodeProperty{.node = element.node, .property = property});
    const bool can_start =
        matched && element.rendered && !animated && combined_duration(setting) > 0.0;
    double shortening = 1.0;
    AnimatedValue reversing_start = before;
    bool changed = false;
    if (has_running) {
        Running& running = running_[index];
        if (matched && element.rendered && same_animated(property, running.end, after)) {
            return false;
        }
        // Any other change stops the running transition. A transition back
        // to its start is shorter by the part it ran (CSS Transitions 1,
        // section 3, step 4).
        const bool reverses = same_animated(property, running.reversing_start, after);
        const double factor =
            (eased_progress(running) * running.shortening) + (1.0 - running.shortening);
        const AnimatedValue old_end = running.end;
        running.stopped = true;
        changed = true;
        if (reverses) {
            shortening = std::clamp(factor < 0.0 ? -factor : factor, 0.0, 1.0);
            reversing_start = old_end;
        }
    }
    if (!can_start || same_animated(property, before, after)) {
        return changed;
    }
    AnimatedValue from = before;
    AnimatedValue goal = after;
    const std::expected<bool, Error> prepared = prepare_interpolation(
        property, from, goal, element.width, element.height, *element.formulas);
    if (!prepared) {
        return std::unexpected(prepared.error());
    }
    if (!*prepared) {
        return changed;
    }
    if (const std::expected<void, Error> reserved = running_.reserve_one_more(); !reserved) {
        return std::unexpected(reserved.error());
    }
    // Room for its end record now, so that advance() needs no memory and
    // time never stops for a lack of it.
    if (const std::expected<void, Error> reserved = ended_.reserve_more(running_.size() + 1);
        !reserved) {
        return std::unexpected(reserved.error());
    }
    Running started{
        .node = element.node,
        .property = property,
        .from = from,
        .goal = goal,
        .end = after,
        .reversing_start = reversing_start,
        .shortening = shortening,
        .delay = static_cast<double>(setting.delay),
        .duration = static_cast<double>(setting.duration) * shortening,
        .elapsed = 0.0,
        .easing = Easing(),
        .points = LinearPoints(),
    };
    if (setting.delay < 0.0F) {
        started.delay *= shortening;
    }
    started.easing = read_transition_item(
                         transition_tokens(*element.after, Property::transition_timing_function),
                         Property::transition_timing_function, setting.timing_item, &started.points)
                         .easing;
    running_.push_back_within_capacity(started);
    return true;
}

namespace {

// Gives a child the values of color, text-shadow and accent-color of its
// parent that it inherits. A color-mix() with currentcolor in color uses
// the color of the parent.
void inherit_paint(const Style& parent, ColorMixResolver& mixes, Style& style) noexcept {
    constexpr std::array<Property, 3> inherited = {
        Property::color,
        Property::text_shadow,
        Property::accent_color,
    };
    for (const Property property : inherited) {
        if ((style.from_parent & inherited_bit(property)) != 0) {
            copy_value(property, parent, style);
        }
    }
    if (style.color_mix != 0) {
        style.color = mixes.resolve(style.color_mix, parent.color);
    }
}

// Gives background-color and accent-color of currentcolor, and each
// color-mix() with currentcolor, the color of the element now.
void follow_color(ColorMixResolver& mixes, Style& style) noexcept {
    resolve_mixes(mixes, style);
    if ((style.current_colors & current_background) != 0) {
        style.background_color = style.color;
    }
    if ((style.current_colors & current_accent) != 0) {
        style.accent_color = style.color;
    }
}

} // namespace

void Transitions::apply(std::span<Style> styles, std::span<const Node> nodes,
                        ColorMixResolver& mixes, float pixel_ratio,
                        std::span<const StyleOverride> below) const noexcept {
    bool inherits_changes = std::ranges::any_of(below, [](const StyleOverride& value) noexcept {
        return inherited_bit(value.property) != 0;
    });
    for (const Running& running : running_.span()) {
        inherits_changes = inherits_changes || inherited_bit(running.property) != 0;
    }
    std::size_t next = 0;
    for (NodeIndex node = 0; node < styles.size(); ++node) {
        // The parent has its final values: a child takes the inherited ones,
        // then its own transitions win over them.
        const NodeIndex parent = nodes[node].parent;
        if (inherits_changes && parent != no_node) {
            inherit_paint(styles[parent], mixes, styles[node]);
        }
        const std::size_t first = next;
        while (next < running_.size() && running_[next].node == node) {
            ++next;
        }
        std::size_t below_count = 0;
        while (below_count < below.size() && below[below_count].node == node) {
            ++below_count;
        }
        apply_node(below.first(below_count), running_.span().subspan(first, next - first), mixes,
                   styles[node], pixel_ratio);
        below = below.subspan(below_count);
    }
}

void Transitions::apply_node(std::span<const StyleOverride> below,
                             std::span<const Running> transitions, ColorMixResolver& mixes,
                             Style& style, float pixel_ratio) noexcept {
    // The color comes first: a mix with currentcolor in the other values
    // uses it.
    for (const bool color_pass : {true, false}) {
        for (const StyleOverride& value : below) {
            if ((value.property == Property::color) == color_pass) {
                write_animated(value.property, value.value, mixes, style, pixel_ratio);
            }
        }
        for (const Running& running : transitions) {
            if ((running.property == Property::color) == color_pass) {
                write_animated(running.property, value_now(running), mixes, style, pixel_ratio);
            }
        }
        if (color_pass) {
            follow_color(mixes, style);
        }
    }
}

std::expected<Array<StyleOverride>, Error>
Transitions::overrides(std::span<const StyleOverride> below,
                       const HostAllocator& allocator) const noexcept {
    Array<StyleOverride> list(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = list.reserve(below.size() + running_.size());
        !reserved) {
        return std::unexpected(reserved.error());
    }
    for (const Running& running : running_.span()) {
        while (!below.empty() && below.front().node <= running.node) {
            list.push_back_within_capacity(below.front());
            below = below.subspan(1);
        }
        list.push_back_within_capacity(StyleOverride{
            .node = running.node,
            .property = running.property,
            .value = value_now(running),
        });
    }
    list.append_within_capacity(below);
    return list;
}

void Transitions::keep_formulas(LengthFormulas& formulas) const noexcept {
    for (const Running& running : running_.span()) {
        for (const AnimatedValue* value :
             {&running.from, &running.goal, &running.end, &running.reversing_start}) {
            rakit::ui::keep_formulas(*value, formulas);
        }
    }
}

double Transitions::eased_progress(const Running& running) noexcept {
    const double active = running.elapsed - running.delay;
    if (active < 0.0) {
        // A transition fills backwards: the delay shows the output at 0, with
        // the before flag of steps() (CSS Easing 2, section 3.1), which
        // makes it 0.
        return running.easing.kind == EasingKind::steps
                   ? 0.0
                   : evaluate_easing(running.easing, running.points.span(), 0.0);
    }
    const double progress = running.duration > 0.0 ? std::min(active / running.duration, 1.0) : 1.0;
    return evaluate_easing(running.easing, running.points.span(), progress);
}

AnimatedValue Transitions::value_now(const Running& running) noexcept {
    return interpolate(running.property, running.from, running.goal, eased_progress(running));
}

std::size_t Transitions::first_of(NodeIndex node) const noexcept {
    const std::span<const Running> sorted = running_.span().first(searchable_);
    const auto found = std::ranges::lower_bound(sorted, node, {}, &Running::node);
    return found != sorted.end() && found->node == node
               ? static_cast<std::size_t>(found - sorted.begin())
               : searchable_;
}

std::size_t Transitions::find(NodeIndex node, Property property) const noexcept {
    for (std::size_t index = first_of(node); index < searchable_ && running_[index].node == node;
         ++index) {
        if (running_[index].property == property && !running_[index].stopped) {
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
