#pragma once

#include "core/array.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/grid_tracks.hpp"
#include "core/host_allocator.hpp"
#include "core/inline_content.hpp"
#include "core/style.hpp"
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

// A grid container, with the places of its items and tracks in the plan.
struct Grid {
    NodeIndex node = no_node;
    GridSlice items;
    GridSlice columns;
    GridSlice rows;
    // The end of the last column and row from the start of the content box,
    // after the layout.
    float end_x = 0.0F;
    float end_y = 0.0F;
};

// The places of the items in the grids of one document (CSS Grid 1, section
// 8), and the memory that the layout of the grids needs. The layout itself
// allocates nothing.
class GridPlan {
  public:
    explicit GridPlan(const HostAllocator& allocator) noexcept
        : grids_(allocator, RKUI_MEMORY_TAG_DOCUMENT), items_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          tracks_(allocator, RKUI_MEMORY_TAG_DOCUMENT), order_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          areas_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          blockers_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          active_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          row_ends_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    // Finds the grids of a document and places their items. Keeps its memory
    // from an earlier call. After a failure, the plan has no grid.
    std::expected<void, Error> build(std::span<const Node> nodes, std::span<const Style> styles,
                                     const InlineContent* content) noexcept;

    [[nodiscard]] std::span<Grid> grids() noexcept { return grids_.span(); }
    [[nodiscard]] std::span<GridItem> items(const Grid& grid) noexcept {
        return items_.span().subspan(grid.items.first, grid.items.count);
    }
    [[nodiscard]] std::span<GridTrack> tracks(const Grid& grid, GridAxis axis) noexcept {
        const GridSlice& slice = axis == GridAxis::columns ? grid.columns : grid.rows;
        return tracks_.span().subspan(slice.first, slice.count);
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
    // The cells of an item.
    struct Area {
        Lines columns;
        Lines rows;
    };
    // The number of columns and rows of the grid, and how many of them are
    // before the explicit grid.
    struct Extent {
        std::int32_t count = 0;
        std::int32_t before = 0;
    };
    // The next cell for an item with no place.
    struct Cursor {
        std::int32_t column = 0;
        std::int32_t row = 0;
        // The first item of blockers_ that is not in active_ yet.
        std::size_t next_blocker = 0;
    };

    [[nodiscard]] static Lines lines_of(GridLine start, GridLine end,
                                        std::int32_t explicit_count) noexcept;
    [[nodiscard]] static Extent extent_of(std::span<Area> areas, Lines Area::* lines,
                                          std::int32_t explicit_count) noexcept;
    std::expected<void, Error> add_grid(NodeIndex node, std::span<const Node> nodes,
                                        std::span<const Style> styles,
                                        const InlineContent* content) noexcept;
    std::expected<void, Error> add_items(NodeIndex node, std::span<const Node> nodes,
                                         std::span<const Style> styles,
                                         const InlineContent* content,
                                         std::int32_t explicit_columns,
                                         std::int32_t explicit_rows) noexcept;
    [[nodiscard]] std::int32_t first_free_column(const Area& area,
                                                 std::int32_t start) const noexcept;
    std::expected<void, Error> place_in_rows(std::int32_t row_count) noexcept;
    std::expected<void, Error> place_others(std::int32_t column_count) noexcept;
    std::expected<void, Error> add_active(const Area& area) noexcept;
    std::expected<void, Error> update_active(Cursor& cursor, const Area& area) noexcept;
    [[nodiscard]] std::int32_t next_row(Area& area, std::int32_t column_count) const noexcept;
    std::expected<GridSlice, Error> add_tracks(const Style& style, Property explicit_list,
                                               Property automatic_list, Extent extent) noexcept;

    Array<Grid> grids_;
    Array<GridItem> items_;
    Array<GridTrack> tracks_;
    Array<std::uint32_t> order_;
    // Work space of the placement of one grid: the cells of its items; those
    // that already have their place; the ones among them that can be in the
    // rows from the cursor on, by their first column; and the next free column
    // of each row for the items that give only their row.
    Array<Area> areas_;
    Array<Area> blockers_;
    Array<Area> active_;
    Array<std::int32_t> row_ends_;
};

} // namespace rakit::ui
