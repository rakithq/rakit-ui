#pragma once

#include "core/array.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/grid_tracks.hpp"
#include "core/host_allocator.hpp"
#include "core/inline_content.hpp"
#include "core/style.hpp"
#include "core/track_lists.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

// A part of an array.
struct GridSlice {
    std::uint32_t first = 0;
    std::uint32_t count = 0;
};

// How many times the repeat() with auto-fill or auto-fit repeats on each axis.
// It has no effect on an axis with no such repeat().
struct GridRepeats {
    std::int32_t columns = 1;
    std::int32_t rows = 1;

    bool operator==(const GridRepeats&) const = default;
};

// A grid container, with the places of its items and tracks in the plan.
struct Grid {
    NodeIndex node = no_node;
    GridSlice items;
    GridSlice columns;
    GridSlice rows;
    // True for a grid with auto-fill or auto-fit. The number of its tracks
    // depends on its size, so the layout calls GridPlan::place() each time
    // before it uses the items and the tracks.
    bool repeats_to_fit = false;
    // The number of repeats of such a grid when its width comes from its
    // content.
    GridRepeats content_repeats;
    // The end of the part of the shared tracks of such a grid.
    std::uint32_t shared_end = 0;
    // The end of the last column and row from the start of the content box,
    // after the layout.
    float end_x = 0.0F;
    float end_y = 0.0F;
};

// The most times that the auto-fill or auto-fit of a list can repeat, so that
// the list has not more than max_grid_number tracks. 1 with no such repeat().
[[nodiscard]] std::int32_t max_repeats(std::span<const TrackListItem> list) noexcept;

// The places of the items in the grids of one document (CSS Grid 1, section
// 8), and the memory that the layout of the grids needs. The layout itself
// allocates nothing.
class GridPlan {
  public:
    explicit GridPlan(const HostAllocator& allocator) noexcept
        : grids_(allocator, RKUI_MEMORY_TAG_DOCUMENT), items_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          tracks_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          shared_tracks_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          order_(allocator, RKUI_MEMORY_TAG_DOCUMENT), areas_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          blockers_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          line_numbers_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    // Finds the grids of a document and places their items. Keeps its memory
    // from an earlier call. After a failure, the plan has no grid.
    std::expected<void, Error> build(std::span<const Node> nodes, std::span<const Style> styles,
                                     const InlineContent* content) noexcept;

    // Makes the tracks of a grid with `repeats_to_fit` and places its items,
    // with the nodes and styles of build(). Allocates nothing. The tracks are
    // valid until a call for a grid that is not in this one.
    void place(Grid& grid, GridRepeats repeats, std::span<const Node> nodes,
               std::span<const Style> styles) noexcept;

    [[nodiscard]] std::span<Grid> grids() noexcept { return grids_.span(); }
    [[nodiscard]] std::span<GridItem> items(const Grid& grid) noexcept {
        return items_.span().subspan(grid.items.first, grid.items.count);
    }
    [[nodiscard]] std::span<GridTrack> tracks(const Grid& grid, GridAxis axis) noexcept {
        const GridSlice& slice = axis == GridAxis::columns ? grid.columns : grid.rows;
        return (grid.repeats_to_fit ? shared_tracks_ : tracks_)
            .span()
            .subspan(slice.first, slice.count);
    }
    // One place for each item, for size_tracks().
    [[nodiscard]] std::span<std::uint32_t> order(const Grid& grid) noexcept {
        return order_.span().subspan(grid.items.first, grid.items.count);
    }

  private:
    // The lines of an item on one axis.
    struct Lines {
        // The first line: 0 is the start of the explicit grid. It can be
        // negative before the placement.
        std::int32_t first = 0;
        std::int32_t count = 1;
        // False when the placement finds the first line.
        bool fixed = false;

        [[nodiscard]] std::int32_t end() const noexcept { return first + count; }
    };
    // The cells of an item. The placement fills the minor axis first: for
    // grid-auto-flow: row, the minor axis has the columns and the major axis
    // the rows, and for column, the other way round.
    struct Area {
        Lines minor;
        Lines major;
    };
    // The number of tracks of the grid on an axis, and how many of them are
    // before the explicit grid.
    struct Extent {
        std::int32_t count = 0;
        std::int32_t before = 0;
    };
    // The next cell to try for an item with no place.
    struct Cursor {
        std::int32_t major = 0;
        std::int32_t minor = 0;

        [[nodiscard]] bool operator<(const Cursor& other) const noexcept {
            return major != other.major ? major < other.major : minor < other.minor;
        }
    };
    // Where the search for a place starts with dense: after the last item of
    // the same size, as no cell before it has space for one more.
    struct DenseStart {
        Lines minor;
        std::int32_t major_count = 0;
        Cursor cursor;
    };
    class DenseStarts;
    // The number of tracks that a grid can have on each axis.
    struct Capacity {
        std::size_t columns = 0;
        std::size_t rows = 0;
    };

    // An item in many major lines is in blockers_ as parts of at most this
    // size, so that only the blockers a few lines before a cell can cover it.
    static constexpr std::int32_t blocker_size = 4;

    [[nodiscard]] static Lines lines_of(GridLine start, GridLine end,
                                        std::int32_t explicit_count) noexcept;
    [[nodiscard]] static Extent extent_of(std::span<Area> areas, Lines Area::* lines,
                                          std::int32_t explicit_count) noexcept;
    [[nodiscard]] static std::size_t blocker_count(const Area& area) noexcept;
    std::expected<void, Error> add_grid(NodeIndex node, std::span<const Node> nodes,
                                        std::span<const Style> styles,
                                        const InlineContent* content) noexcept;
    std::expected<void, Error> add_items(NodeIndex node, std::span<const Node> nodes,
                                         std::span<const Style> styles,
                                         const InlineContent* content) noexcept;
    std::expected<Capacity, Error> reserve_for(const Grid& grid, std::span<const Node> nodes,
                                               std::span<const Style> styles) noexcept;
    std::expected<void, Error> share_tracks(Grid& grid, const Capacity& capacity,
                                            std::span<const Node> nodes) noexcept;
    void read_areas(const Grid& grid, GridRepeats repeats, std::span<const Node> nodes,
                    std::span<const Style> styles) noexcept;
    struct Extents {
        Extent columns;
        Extent rows;
    };
    Extents place_items(const Grid& grid, GridRepeats repeats, std::span<const Node> nodes,
                        std::span<const Style> styles) noexcept;
    void add_blocker(const Area& area) noexcept;
    [[nodiscard]] std::span<const Area> blockers_near(const Area& area) const noexcept;
    void move_to_free_minor(Area& area) const noexcept;
    void move_to_free_major(Area& area) const noexcept;
    void place_in_major(std::int32_t major_count, bool dense) noexcept;
    void place_others(std::int32_t minor_count, bool dense) noexcept;
    void find_place(Area& area, const Cursor& start, std::int32_t minor_count) const noexcept;
    static void fill_tracks(std::span<GridTrack> tracks, const Style& style, GridAxis axis,
                            const Extent& extent, std::int32_t repeats) noexcept;
    void remove_empty_tracks(Grid& grid, GridAxis axis, const Style& style, const Extent& extent,
                             std::int32_t repeats) noexcept;

    Array<Grid> grids_;
    Array<GridItem> items_;
    Array<GridTrack> tracks_;
    // The tracks of the grids with `repeats_to_fit`. The layout uses them only
    // while it works on the grid or on a grid in it, so two grids share a place
    // unless one is in the other.
    Array<GridTrack> shared_tracks_;
    Array<std::uint32_t> order_;
    // Work space of the placement of one grid: the cells of its items; the
    // items that have their place and can be in the way of others, by their
    // first major line; and a number for each line.
    Array<Area> areas_;
    Array<Area> blockers_;
    Array<std::int32_t> line_numbers_;
};

} // namespace rakit::ui
