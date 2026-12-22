#include "core/grid_tracks.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace rakit::ui {
namespace {

// The steps that make the tracks as large as their items need (CSS Grid 1,
// section 12.5), in their order. The first three change the sizes, the others
// the growth limits.
enum class Step : std::uint8_t {
    intrinsic_minimums,
    content_minimums,
    max_content_minimums,
    intrinsic_maximums,
    max_content_maximums,
};
constexpr std::array all_steps{
    Step::intrinsic_minimums, Step::content_minimums,     Step::max_content_minimums,
    Step::intrinsic_maximums, Step::max_content_maximums,
};

// The value of `planned` and `room` for a track that does not take part.
constexpr float none = -1.0F;

// How much smaller than its content a track can be from the rounding of its
// part, in px.
constexpr float rounding = 1.0F / 64.0F;

bool changes_limits(Step step) noexcept {
    return step == Step::intrinsic_maximums || step == Step::max_content_maximums;
}

bool has_content_max(const GridTrack& track) noexcept {
    return track.max != TrackMax::fixed && track.max != TrackMax::fraction;
}

bool has_max_content_max(const GridTrack& track) noexcept {
    return has_content_max(track) && track.max != TrackMax::min_content;
}

// True when the items of a step make the track larger.
bool takes_part(const GridTrack& track, Step step) noexcept {
    switch (step) {
    case Step::intrinsic_minimums:
        return track.min != TrackMin::fixed;
    case Step::content_minimums:
        return track.min == TrackMin::min_content || track.min == TrackMin::max_content;
    case Step::max_content_minimums:
        return track.min == TrackMin::max_content;
    case Step::intrinsic_maximums:
        return has_content_max(track);
    case Step::max_content_maximums:
        return has_max_content_max(track);
    }
    return false;
}

// True when a track comes first for the space after all tracks have their
// growth limit.
bool grows_past_limit(const GridTrack& track, Step step) noexcept {
    switch (step) {
    case Step::intrinsic_minimums:
    case Step::content_minimums:
        return has_content_max(track);
    case Step::max_content_minimums:
        return has_max_content_max(track);
    default:
        return false;
    }
}

float size_for(const GridItem& item, Step step) noexcept {
    switch (step) {
    case Step::intrinsic_minimums:
        return item.minimum;
    case Step::content_minimums:
    case Step::intrinsic_maximums:
        return item.min_content;
    default:
        return item.max_content;
    }
}

// The growth limit, or the size when the limit is endless.
float known_limit(const GridTrack& track) noexcept {
    return track.limit == endless ? track.base : track.limit;
}

// How much more fit-content() lets a growth limit grow.
float limit_room(const GridTrack& track) noexcept {
    return track.max == TrackMax::fit_content
               ? std::max(track.max_value - known_limit(track) - track.increase, 0.0F)
               : endless;
}

// Gives `space` in equal parts to the tracks with a room, up to their rooms.
// Gives the space that stays.
float share_equally(std::span<GridTrack> tracks, float space) noexcept {
    std::uint32_t open = 0;
    for (const GridTrack& track : tracks) {
        open += track.room > 0.0F ? 1U : 0U;
    }
    // Each round fills at least one track, or gives all of the space.
    while (open != 0 && space > 0.0F) {
        const float share = space / static_cast<float>(open);
        std::uint32_t filled = 0;
        for (GridTrack& track : tracks) {
            if (track.room > 0.0F && track.room <= share) {
                track.increase += track.room;
                space -= track.room;
                track.room = 0.0F;
                ++filled;
            }
        }
        if (filled == 0) {
            for (GridTrack& track : tracks) {
                if (track.room > 0.0F) {
                    track.increase += share;
                    track.room -= share;
                }
            }
            return 0.0F;
        }
        open -= filled;
    }
    return std::max(space, 0.0F);
}

// Gives `space` to the fr tracks that take part, in the ratio of their factors.
void share_by_factor(std::span<GridTrack> tracks, float space) noexcept {
    float factors = 0.0F;
    std::uint32_t count = 0;
    for (const GridTrack& track : tracks) {
        if (track.room >= 0.0F) {
            factors += track.max_value;
            ++count;
        }
    }
    for (GridTrack& track : tracks) {
        if (track.room >= 0.0F) {
            track.increase = factors > 0.0F ? space * (track.max_value / factors)
                                            : space / static_cast<float>(count);
        }
    }
}

// Which tracks of an item can grow.
struct Growth {
    bool any = false;
    // True when some of them come first after all have their growth limit.
    bool past_limit = false;
};

// Finds the tracks of an item that can grow in a step, and sets their `room`.
Growth start_item(std::span<GridTrack> tracks, Step step, bool by_factor) noexcept {
    Growth growth;
    for (GridTrack& track : tracks) {
        track.increase = 0.0F;
        track.room = none;
        if ((by_factor && !track.is_fraction()) || !takes_part(track, step)) {
            continue;
        }
        growth.any = true;
        growth.past_limit = growth.past_limit || grows_past_limit(track, step);
        track.planned = std::max(track.planned, 0.0F);
        if (!changes_limits(step)) {
            track.room = track.limit - track.base;
        } else {
            track.room = track.limit == endless || track.growable ? limit_room(track) : 0.0F;
        }
    }
    return growth;
}

// Shares the part of the size of an item that its tracks do not have yet (CSS
// Grid 1, section 12.5.1). `by_factor` is for an item in an fr track: then only
// the fr tracks grow.
void add_item(std::span<GridTrack> tracks, float size, float gap, Step step,
              bool by_factor) noexcept {
    const bool limits = changes_limits(step);
    float space = size - (gap * static_cast<float>(tracks.size() - 1));
    for (const GridTrack& track : tracks) {
        space -= limits ? known_limit(track) : track.base;
    }
    const Growth growth = start_item(tracks, step, by_factor);
    if (!growth.any || !(space > 0.0F)) {
        return;
    }
    if (by_factor) {
        share_by_factor(tracks, space);
    } else if (const float rest = share_equally(tracks, space); rest > 0.0F) {
        for (GridTrack& track : tracks) {
            const bool grows_on =
                track.room >= 0.0F && (!growth.past_limit || grows_past_limit(track, step));
            const float room = limits ? limit_room(track) : endless;
            track.room = grows_on ? room : none;
        }
        (void)share_equally(tracks, rest);
    }
    for (GridTrack& track : tracks) {
        if (track.increase > 0.0F) {
            track.planned = std::max(track.planned, track.increase);
        }
    }
}

// Applies the increases of a step.
void apply_step(std::span<GridTrack> tracks, Step step) noexcept {
    for (GridTrack& track : tracks) {
        if (track.planned >= 0.0F) {
            if (changes_limits(step)) {
                const bool was_endless = track.limit == endless;
                track.limit = known_limit(track) + track.planned;
                track.growable = step == Step::intrinsic_maximums && was_endless;
            } else {
                track.base += track.planned;
                track.limit = std::max(track.limit, track.base);
            }
        }
        if (step == Step::max_content_maximums) {
            track.growable = false;
        }
        track.planned = none;
    }
}

bool in_fraction(std::span<const GridTrack> tracks) noexcept {
    return std::ranges::any_of(tracks,
                               [](const GridTrack& track) noexcept { return track.is_fraction(); });
}

// Makes the tracks as large as their items need (CSS Grid 1, section 12.5):
// the items in one track first, then those in two tracks and so on, and last
// the items in an fr track.
void size_to_items(std::span<GridTrack> tracks, std::span<const GridItem> items,
                   std::span<std::uint32_t> order, const TrackSizing& sizing) noexcept {
    // The number of tracks, or 0 for an item in an fr track.
    const auto group_of = [&](std::uint32_t index) noexcept -> std::uint32_t {
        const GridRange& range = items[index].range(sizing.axis);
        return in_fraction(tracks_of(tracks, range)) ? 0 : range.count;
    };
    for (std::size_t index = 0; index < order.size(); ++index) {
        order[index] = static_cast<std::uint32_t>(index);
    }
    // The order of the items of one group does not matter. 0 comes last.
    std::ranges::sort(order, {},
                      [&](std::uint32_t index) noexcept { return group_of(index) - 1U; });
    for (GridTrack& track : tracks) {
        track.planned = none;
    }
    for (std::size_t first = 0; first < order.size();) {
        const std::uint32_t group = group_of(order[first]);
        std::size_t end = first + 1;
        while (end < order.size() && group_of(order[end]) == group) {
            ++end;
        }
        for (const Step step : all_steps) {
            for (const std::uint32_t index : order.subspan(first, end - first)) {
                const GridItem& item = items[index];
                add_item(tracks_of(tracks, item.range(sizing.axis)), size_for(item, step),
                         sizing.gap, step, group == 0);
            }
            apply_step(tracks, step);
        }
        first = end;
    }
}

// The size of 1fr when the tracks fill `space` (CSS Grid 1, section 12.7.1).
float fraction_size(std::span<GridTrack> tracks, float space, float gap) noexcept {
    space -= tracks.empty() ? 0.0F : gap * static_cast<float>(tracks.size() - 1);
    float factors = 0.0F;
    // `room` is 0 or more for a track that is still flexible.
    for (GridTrack& track : tracks) {
        const bool flexible = track.is_fraction() && track.max_value > 0.0F;
        track.room = flexible ? 0.0F : none;
        factors += flexible ? track.max_value : 0.0F;
        space -= flexible ? 0.0F : track.base;
    }
    // Each round takes out the tracks whose part is smaller than their size.
    for (std::size_t round = 0; round < tracks.size() && space > 0.0F; ++round) {
        const float size = space / std::max(factors, 1.0F);
        bool changed = false;
        float open_factors = 0.0F;
        for (GridTrack& track : tracks) {
            if (track.room < 0.0F) {
                continue;
            }
            if (size * track.max_value < track.base - rounding) {
                track.room = none;
                space -= track.base;
                changed = true;
            } else {
                open_factors += track.max_value;
            }
        }
        if (!changed) {
            return factors > 0.0F ? size : 0.0F;
        }
        factors = open_factors;
    }
    return 0.0F;
}

float total_with_fraction(std::span<const GridTrack> tracks, float gap, float fraction) noexcept {
    float total = tracks.empty() ? 0.0F : gap * static_cast<float>(tracks.size() - 1);
    for (const GridTrack& track : tracks) {
        total +=
            track.is_fraction() ? std::max(track.base, fraction * track.max_value) : track.base;
    }
    return total;
}

// The size of 1fr when the size of the container comes from its tracks: no
// item is then larger than its tracks.
float content_fraction(std::span<GridTrack> tracks, std::span<const GridItem> items,
                       const TrackSizing& sizing) noexcept {
    float fraction = 0.0F;
    for (const GridTrack& track : tracks) {
        if (track.is_fraction()) {
            fraction = std::max(fraction, track.base / std::max(track.max_value, 1.0F));
        }
    }
    for (const GridItem& item : items) {
        const std::span<GridTrack> spanned = tracks_of(tracks, item.range(sizing.axis));
        if (in_fraction(spanned)) {
            fraction = std::max(fraction, fraction_size(spanned, item.max_content, sizing.gap));
        }
    }
    const float total = total_with_fraction(tracks, sizing.gap, fraction);
    if (total < sizing.min_size) {
        return fraction_size(tracks, sizing.min_size, sizing.gap);
    }
    return total > sizing.max_size ? fraction_size(tracks, sizing.max_size, sizing.gap) : fraction;
}

// Gives the fr tracks their size (CSS Grid 1, section 12.7).
void expand_fractions(std::span<GridTrack> tracks, std::span<const GridItem> items,
                      const TrackSizing& sizing) noexcept {
    if (sizing.space == GridSpace::min_content || !in_fraction(tracks)) {
        return;
    }
    const float fraction = sizing.space == GridSpace::definite
                               ? fraction_size(tracks, sizing.available, sizing.gap)
                               : content_fraction(tracks, items, sizing);
    for (GridTrack& track : tracks) {
        if (track.is_fraction()) {
            track.base = std::max(track.base, fraction * track.max_value);
        }
    }
}

// Gives the free space to the tracks up to their growth limits (CSS Grid 1,
// section 12.6).
void grow_to_limits(std::span<GridTrack> tracks, const TrackSizing& sizing) noexcept {
    if (sizing.space == GridSpace::min_content) {
        return;
    }
    for (GridTrack& track : tracks) {
        track.increase = 0.0F;
        track.room = track.limit - track.base;
        if (sizing.space != GridSpace::definite) {
            track.base = track.limit;
        }
    }
    if (sizing.space == GridSpace::definite) {
        (void)share_equally(tracks, sizing.available - total_size(tracks, sizing.gap));
        for (GridTrack& track : tracks) {
            // The exact limit: a sum of parts can be a little smaller, and then
            // the content does not fit.
            track.base = track.increase > 0.0F && track.room == 0.0F ? track.limit
                                                                     : track.base + track.increase;
        }
    }
}

// Gives the rest of the free space to the auto tracks (CSS Grid 1, section
// 12.8).
void stretch_tracks(std::span<GridTrack> tracks, const TrackSizing& sizing) noexcept {
    if (!sizing.stretch || sizing.space == GridSpace::min_content ||
        sizing.space == GridSpace::max_content) {
        return;
    }
    const float space = sizing.space == GridSpace::definite ? sizing.available : sizing.min_size;
    const float free = space - total_size(tracks, sizing.gap);
    const auto count = std::ranges::count(tracks, TrackMax::automatic, &GridTrack::max);
    if (free <= 0.0F || count == 0) {
        return;
    }
    for (GridTrack& track : tracks) {
        track.base += track.max == TrackMax::automatic ? free / static_cast<float>(count) : 0.0F;
    }
}

} // namespace

void set_track(GridTrack& track, TrackMin min, float min_value, TrackMax max,
               float max_value) noexcept {
    track.min = min;
    track.max = max;
    track.max_value = max_value;
    track.base = min == TrackMin::fixed ? min_value : 0.0F;
    track.limit = max == TrackMax::fixed ? std::max(max_value, track.base) : endless;
    track.first_baseline = no_track_baseline;
    track.last_baseline = no_track_baseline;
    track.growable = false;
}

NeededSizes needed_sizes(std::span<const GridTrack> spanned, GridSpace space) noexcept {
    const bool by_factor = in_fraction(spanned);
    NeededSizes needed;
    needed.max_content =
        by_factor && space != GridSpace::definite && space != GridSpace::min_content;
    for (const GridTrack& track : spanned) {
        if (by_factor && !track.is_fraction()) {
            continue;
        }
        const bool content_max = has_content_max(track);
        needed.minimum = needed.minimum || track.min != TrackMin::fixed;
        needed.min_content = needed.min_content || content_max ||
                             track.min == TrackMin::min_content ||
                             track.min == TrackMin::max_content;
        needed.max_content =
            needed.max_content || has_max_content_max(track) || track.min == TrackMin::max_content;
    }
    return needed;
}

float total_size(std::span<const GridTrack> tracks, float gap) noexcept {
    return total_with_fraction(tracks, gap, 0.0F);
}

void size_tracks(std::span<GridTrack> tracks, std::span<const GridItem> items,
                 std::span<std::uint32_t> order, const TrackSizing& sizing) noexcept {
    size_to_items(tracks, items, order, sizing);
    // A track with no item has no limit yet, and no reason to grow.
    for (GridTrack& track : tracks) {
        track.limit = known_limit(track);
    }
    grow_to_limits(tracks, sizing);
    expand_fractions(tracks, items, sizing);
    stretch_tracks(tracks, sizing);
}

} // namespace rakit::ui
