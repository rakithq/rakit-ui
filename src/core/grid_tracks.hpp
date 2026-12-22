#pragma once

#include "core/dom.hpp"
#include "core/track_lists.hpp"

#include <cstdint>
#include <limits>
#include <span>

namespace rakit::ui {

// The sizes of the columns or of the rows of a grid ("tracks"; CSS Grid 1,
// section 12). The steps and their order are as in Chrome.

// A growth limit or a room with no end.
constexpr float endless = std::numeric_limits<float>::infinity();

// The baselines of a track with no item that aligns to them.
constexpr float no_track_baseline = std::numeric_limits<float>::lowest();

// What the smallest size of a track comes from.
enum class TrackMin : std::uint8_t { fixed, automatic, min_content, max_content };

// What the largest size of a track comes from.
enum class TrackMax : std::uint8_t {
    fixed,
    automatic,
    min_content,
    max_content,
    // max-content, but not more than a limit.
    fit_content,
    // A part of the free space, as 1fr.
    fraction,
};

// A column or a row of a grid.
struct GridTrack {
    // The size as the author wrote it.
    TrackSize size;
    // The size with its percentages in px. The caller of size_tracks() sets
    // these, and `base` and `limit` with set_track().
    TrackMin min = TrackMin::automatic;
    TrackMax max = TrackMax::automatic;
    // The factor of fr, or the limit of fit-content().
    float max_value = 0.0F;
    // The size, and how large it can become. After size_tracks(), `base` is
    // the size of the track.
    float base = 0.0F;
    float limit = endless;
    // The place of the track from the start of the content box.
    float position = 0.0F;
    // The working state of one step: how much the items make the track larger,
    // or a negative value when no item is in it.
    float planned = 0.0F;
    // The working state of one item: how much the track can grow, or a
    // negative value when it does not grow, and how much it grows.
    float room = 0.0F;
    float increase = 0.0F;
    // For a row: the largest distance from its top to the baseline of an item
    // with align-self: baseline that starts in it, and from its bottom to the
    // baseline of an item with last baseline that ends in it. A negative value
    // is over the top or under the bottom.
    float first_baseline = no_track_baseline;
    float last_baseline = no_track_baseline;
    // True between two steps when the limit was endless before the first one.
    bool growable = false;

    [[nodiscard]] bool is_fraction() const noexcept { return max == TrackMax::fraction; }
};

// The tracks that an item covers on one axis.
struct GridRange {
    std::uint32_t first = 0;
    std::uint32_t count = 1;

    [[nodiscard]] std::uint32_t end() const noexcept { return first + count; }
};

enum class GridAxis : std::uint8_t { columns, rows };

// An item of a grid: a child of its container.
struct GridItem {
    NodeIndex node = no_node;
    GridRange columns;
    GridRange rows;
    // How large the item is with its margins on the axis that size_tracks()
    // works on: its smallest size, its min-content size and its max-content
    // size (CSS Grid 1, section 12.5).
    float minimum = 0.0F;
    float min_content = 0.0F;
    float max_content = 0.0F;
    // For an item that aligns its baseline: the distance from the top or the
    // bottom of its margin box to the baseline.
    float baseline = 0.0F;
    // True when it aligns its baseline with the other items of its row.
    bool aligns_baseline = false;

    [[nodiscard]] const GridRange& range(GridAxis axis) const noexcept {
        return axis == GridAxis::columns ? columns : rows;
    }
};

// What the tracks have to fill.
enum class GridSpace : std::uint8_t {
    // The size `available`.
    definite,
    // The size comes from the tracks.
    indefinite,
    // The smallest and the largest size of the content, for a container whose
    // size comes from its content.
    min_content,
    max_content,
};

struct TrackSizing {
    GridAxis axis = GridAxis::columns;
    GridSpace space = GridSpace::definite;
    float available = 0.0F;
    // The min and max sizes of the container, for an indefinite space.
    float min_size = 0.0F;
    float max_size = endless;
    float gap = 0.0F;
    // True when auto tracks take the free space that stays.
    bool stretch = false;
};

// Sets the sizes of a track before size_tracks(). `min_value` is for
// TrackMin::fixed, and `max_value` for the values of TrackMax that have one.
void set_track(GridTrack& track, TrackMin min, float min_value, TrackMax max,
               float max_value) noexcept;

// The tracks in the range of an item.
inline std::span<GridTrack> tracks_of(std::span<GridTrack> tracks,
                                      const GridRange& range) noexcept {
    return tracks.subspan(range.first, range.count);
}

// The sizes of an item that size_tracks() reads. It costs time to find them.
struct NeededSizes {
    bool minimum = false;
    bool min_content = false;
    bool max_content = false;
};
[[nodiscard]] NeededSizes needed_sizes(std::span<const GridTrack> spanned,
                                       GridSpace space) noexcept;

// Finds `base` of each track. `order` has one place for each item; its values
// do not matter.
void size_tracks(std::span<GridTrack> tracks, std::span<const GridItem> items,
                 std::span<std::uint32_t> order, const TrackSizing& sizing) noexcept;

// The sum of the sizes of the tracks and of the gaps between them.
[[nodiscard]] float total_size(std::span<const GridTrack> tracks, float gap) noexcept;

} // namespace rakit::ui
