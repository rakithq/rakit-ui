#include "core/grid.hpp"

#include "core/array.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/grid_tracks.hpp"
#include "core/inline_content.hpp"
#include "core/style.hpp"
#include "core/track_lists.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>

namespace rakit::ui {
namespace {

// The number of columns or rows that a list makes.
std::int32_t count_tracks(std::span<const TrackListItem> list) noexcept {
    std::int32_t count = 0;
    for (std::size_t index = 0; index < list.size();) {
        const TrackListItem& item = list[index];
        const std::int32_t size = std::max<std::int32_t>(item.repeat_size, 1);
        count += item.repeat_size == 0 ? 1 : item.repeat_count * size;
        index += static_cast<std::size_t>(size);
    }
    return count;
}

// True for a child of a grid container that has a place in the grid. A text is
// an item when it has a run of its own.
bool is_grid_item(NodeIndex child, std::span<const Node> nodes, std::span<const Style> styles,
                  const InlineContent* content) noexcept {
    if (nodes[child].kind == NodeKind::element) {
        return styles[child].display != Display::none &&
               styles[child].position != Positioning::absolute;
    }
    const std::uint32_t run = content != nullptr ? content->run_at(child) : no_run;
    return run != no_run && content->runs()[run].container == child;
}

bool overlap(std::int32_t first, std::int32_t end, std::int32_t other_first,
             std::int32_t other_end) noexcept {
    return first < other_end && other_first < end;
}

} // namespace

std::expected<void, Error> GridPlan::build(std::span<const Node> nodes,
                                           std::span<const Style> styles,
                                           const InlineContent* content) noexcept {
    grids_.clear();
    items_.clear();
    tracks_.clear();
    for (NodeIndex node = 0; node < nodes.size(); ++node) {
        if (nodes[node].kind != NodeKind::element || !is_grid_container(styles[node].display)) {
            continue;
        }
        if (const std::expected<void, Error> added = add_grid(node, nodes, styles, content);
            !added) {
            grids_.clear();
            return added;
        }
    }
    order_.clear();
    if (const std::expected<void, Error> reserved = order_.reserve(items_.size()); !reserved) {
        grids_.clear();
        return reserved;
    }
    for (std::size_t index = 0; index < items_.size(); ++index) {
        order_.push_back_within_capacity(0);
    }
    return {};
}

std::expected<void, Error> GridPlan::add_grid(NodeIndex node, std::span<const Node> nodes,
                                              std::span<const Style> styles,
                                              const InlineContent* content) noexcept {
    const Style& style = styles[node];
    const std::int32_t explicit_columns =
        count_tracks(track_list(Property::grid_template_columns, style));
    const std::int32_t explicit_rows =
        count_tracks(track_list(Property::grid_template_rows, style));
    Grid grid;
    grid.node = node;
    grid.items.first = static_cast<std::uint32_t>(items_.size());
    if (const std::expected<void, Error> added =
            add_items(node, nodes, styles, content, explicit_columns, explicit_rows);
        !added) {
        return added;
    }
    grid.items.count = static_cast<std::uint32_t>(items_.size()) - grid.items.first;

    // The items that give a line on both axes have their place. Then those
    // that give their row, then the others (CSS Grid 1, section 8.5).
    Extent rows = extent_of(areas_.span(), &Area::rows, explicit_rows);
    const std::int32_t columns_before =
        extent_of(areas_.span(), &Area::columns, explicit_columns).before;
    if (const std::expected<void, Error> placed = place_in_rows(rows.count); !placed) {
        return placed;
    }
    Extent columns = extent_of(areas_.span(), &Area::columns, explicit_columns + columns_before);
    columns.before = columns_before;
    if (const std::expected<void, Error> placed = place_others(columns.count); !placed) {
        return placed;
    }
    // With no explicit track, the grid ends after its last item, as in Chrome.
    columns.count = explicit_columns == 0 ? 0 : columns.count;
    rows.count = explicit_rows == 0 ? 0 : rows.count;
    for (std::size_t index = 0; index < areas_.size(); ++index) {
        const Area& area = areas_[index];
        GridItem& item = items_[grid.items.first + index];
        item.columns = GridRange{
            .first = static_cast<std::uint32_t>(area.columns.first),
            .count = static_cast<std::uint32_t>(area.columns.count),
        };
        item.rows = GridRange{
            .first = static_cast<std::uint32_t>(area.rows.first),
            .count = static_cast<std::uint32_t>(area.rows.count),
        };
        columns.count = std::max(columns.count, area.columns.end());
        rows.count = std::max(rows.count, area.rows.end());
    }
    const std::expected<GridSlice, Error> column_tracks =
        add_tracks(style, Property::grid_template_columns, Property::grid_auto_columns, columns);
    if (!column_tracks) {
        return std::unexpected(column_tracks.error());
    }
    const std::expected<GridSlice, Error> row_tracks =
        add_tracks(style, Property::grid_template_rows, Property::grid_auto_rows, rows);
    if (!row_tracks) {
        return std::unexpected(row_tracks.error());
    }
    grid.columns = *column_tracks;
    grid.rows = *row_tracks;
    return grids_.push_back(grid);
}

// Adds the items of a grid with the lines from their styles.
std::expected<void, Error> GridPlan::add_items(NodeIndex node, std::span<const Node> nodes,
                                               std::span<const Style> styles,
                                               const InlineContent* content,
                                               std::int32_t explicit_columns,
                                               std::int32_t explicit_rows) noexcept {
    areas_.clear();
    for (NodeIndex child = nodes[node].first_child; child != no_node;
         child = nodes[child].next_sibling) {
        if (!is_grid_item(child, nodes, styles, content)) {
            continue;
        }
        Area area;
        // The style of a text is the one of its parent.
        if (nodes[child].kind == NodeKind::element) {
            const Style& style = styles[child];
            area.columns = lines_of(grid_line(style, Property::grid_column_start),
                                    grid_line(style, Property::grid_column_end), explicit_columns);
            area.rows = lines_of(grid_line(style, Property::grid_row_start),
                                 grid_line(style, Property::grid_row_end), explicit_rows);
        }
        if (const std::expected<void, Error> added = areas_.push_back(area); !added) {
            return added;
        }
        GridItem item;
        item.node = child;
        if (const std::expected<void, Error> added = items_.push_back(item); !added) {
            return added;
        }
    }
    return {};
}

// The lines of an item from its two properties for an axis (CSS Grid 1,
// section 8.3.1).
GridPlan::Lines GridPlan::lines_of(GridLine start, GridLine end,
                                   std::int32_t explicit_count) noexcept {
    // Line 1 is the start of the explicit grid, and line -1 is its end.
    const auto place_of = [explicit_count](std::int16_t line) noexcept {
        return line > 0 ? line - 1 : explicit_count + 1 + line;
    };
    if (start.line != 0 && end.line != 0) {
        const std::int32_t first = std::min(place_of(start.line), place_of(end.line));
        const std::int32_t last = std::max(place_of(start.line), place_of(end.line));
        return Lines{.first = first, .count = std::max(last - first, 1), .fixed = true};
    }
    // With two spans, the one of the end has no effect.
    const std::int32_t count = std::max<std::int32_t>(start.span != 0 ? start.span : end.span, 1);
    if (start.line != 0) {
        return Lines{.first = place_of(start.line), .count = count, .fixed = true};
    }
    if (end.line != 0) {
        return Lines{.first = place_of(end.line) - count, .count = count, .fixed = true};
    }
    return Lines{.first = 0, .count = count, .fixed = false};
}

// Finds how large the grid is on one axis, and moves the lines so that the
// first one is 0.
GridPlan::Extent GridPlan::extent_of(std::span<Area> areas, Lines Area::* lines,
                                     std::int32_t explicit_count) noexcept {
    Extent extent;
    for (const Area& area : areas) {
        if ((area.*lines).fixed) {
            extent.before = std::max(extent.before, -(area.*lines).first);
        }
    }
    extent.count = explicit_count + extent.before;
    for (Area& area : areas) {
        Lines& item = area.*lines;
        item.first += item.fixed ? extent.before : 0;
        extent.count = std::max(extent.count, item.end());
    }
    return extent;
}

// The first column from `start` where `area` covers no cell of blockers_, which
// are in the order of their first column.
std::int32_t GridPlan::first_free_column(const Area& area, std::int32_t start) const noexcept {
    std::int32_t column = start;
    for (const Area& blocker : blockers_.span()) {
        if (blocker.columns.first >= column + area.columns.count) {
            break;
        }
        if (blocker.columns.end() > column &&
            overlap(area.rows.first, area.rows.end(), blocker.rows.first, blocker.rows.end())) {
            column = blocker.columns.end();
        }
    }
    return column;
}

// Places the items that give only their row: each one after the last such item
// of its row, in the first free cells. Fills blockers_ with all items that have
// their place, when other items need it.
std::expected<void, Error> GridPlan::place_in_rows(std::int32_t row_count) noexcept {
    blockers_.clear();
    const std::span<Area> areas = areas_.span();
    const auto gives_only_row = [](const Area& area) noexcept {
        return area.rows.fixed && !area.columns.fixed;
    };
    const auto gives_both = [](const Area& area) noexcept {
        return area.rows.fixed && area.columns.fixed;
    };
    if (std::ranges::all_of(areas, gives_both)) {
        return {};
    }
    for (const Area& area : areas) {
        if (gives_both(area)) {
            if (const std::expected<void, Error> added = blockers_.push_back(area); !added) {
                return added;
            }
        }
    }
    if (std::ranges::none_of(areas, gives_only_row)) {
        return {};
    }
    const auto first_column = [](const Area& area) noexcept { return area.columns.first; };
    std::ranges::sort(blockers_.span(), {}, first_column);
    row_ends_.clear();
    if (const std::expected<void, Error> reserved =
            row_ends_.reserve(static_cast<std::size_t>(row_count));
        !reserved) {
        return reserved;
    }
    for (std::int32_t row = 0; row < row_count; ++row) {
        row_ends_.push_back_within_capacity(0);
    }
    for (Area& area : areas) {
        if (!gives_only_row(area)) {
            continue;
        }
        std::int32_t& row_end = row_ends_[static_cast<std::size_t>(area.rows.first)];
        area.columns.first = first_free_column(area, row_end);
        row_end = area.columns.end();
        const auto place =
            std::ranges::upper_bound(blockers_.span(), area.columns.first, {}, first_column) -
            blockers_.span().begin();
        if (const std::expected<void, Error> added =
                blockers_.replace(static_cast<std::size_t>(place), static_cast<std::size_t>(place),
                                  std::span<const Area>(&area, 1));
            !added) {
            return added;
        }
    }
    return {};
}

// Places the items that do not give their row, in document order. The cursor
// never goes back, so an empty cell can stay (grid-auto-flow: row).
std::expected<void, Error> GridPlan::place_others(std::int32_t column_count) noexcept {
    std::ranges::sort(blockers_.span(), {},
                      [](const Area& area) noexcept { return area.rows.first; });
    active_.clear();
    Cursor cursor;
    for (Area& area : areas_.span()) {
        if (area.rows.fixed) {
            continue;
        }
        if (!area.columns.fixed) {
            area.columns.first = cursor.column;
        } else if (area.columns.first < cursor.column) {
            ++cursor.row;
        }
        area.rows.first = cursor.row;
        if (!area.columns.fixed && area.columns.end() > column_count) {
            area.columns.first = 0;
            ++area.rows.first;
        }
        while (true) {
            if (const std::expected<void, Error> updated = update_active(cursor, area); !updated) {
                return updated;
            }
            const std::int32_t row = next_row(area, column_count);
            if (row == area.rows.first) {
                break;
            }
            area.rows.first = row;
            area.columns.first = area.columns.fixed ? area.columns.first : 0;
        }
        cursor.row = area.rows.first;
        cursor.column = area.columns.end();
        if (area.rows.count > 1) {
            if (const std::expected<void, Error> added = add_active(area); !added) {
                return added;
            }
        }
    }
    return {};
}

// Adds an item to active_, by its first column.
std::expected<void, Error> GridPlan::add_active(const Area& area) noexcept {
    const std::span<const Area> active = active_.span();
    const auto place =
        std::ranges::upper_bound(active, area.columns.first, {},
                                 [](const Area& other) noexcept { return other.columns.first; });
    const auto index = static_cast<std::size_t>(place - active.begin());
    return active_.replace(index, index, std::span<const Area>(&area, 1));
}

// Takes the items that end before the rows of `area` out of active_, and adds
// those that start before its last row.
std::expected<void, Error> GridPlan::update_active(Cursor& cursor, const Area& area) noexcept {
    const auto is_past = [&area](const Area& other) noexcept {
        return other.rows.end() <= area.rows.first;
    };
    const std::span<Area> active = active_.span();
    active_.truncate(active.size() - std::ranges::remove_if(active, is_past).size());
    for (; cursor.next_blocker < blockers_.size(); ++cursor.next_blocker) {
        const Area& blocker = blockers_[cursor.next_blocker];
        if (blocker.rows.first >= area.rows.end()) {
            break;
        }
        if (!is_past(blocker)) {
            if (const std::expected<void, Error> added = add_active(blocker); !added) {
                return added;
            }
        }
    }
    return {};
}

// Moves an item to the first free cells of its rows. Gives its row, or the next
// row to try when the item has no space here.
std::int32_t GridPlan::next_row(Area& area, std::int32_t column_count) const noexcept {
    const std::int32_t start = area.columns.first;
    std::int32_t first_end = std::numeric_limits<std::int32_t>::max();
    std::int32_t last_end = area.rows.first;
    for (const Area& other : active_.span()) {
        if (!overlap(area.rows.first, area.rows.end(), other.rows.first, other.rows.end())) {
            continue;
        }
        first_end = std::min(first_end, other.rows.end());
        // The items are in the order of their first column, so one pass is
        // enough.
        if (!overlap(area.columns.first, area.columns.end(), other.columns.first,
                     other.columns.end())) {
            continue;
        }
        if (area.columns.fixed) {
            last_end = std::max(last_end, other.rows.end());
        } else {
            area.columns.first = other.columns.end();
        }
    }
    if (area.columns.fixed) {
        return last_end;
    }
    if (area.columns.end() <= column_count) {
        return area.rows.first;
    }
    // Without a free place in the full width, no row is free before the first
    // of these items ends.
    return start > 0 ? area.rows.first + 1 : first_end;
}

// Adds the tracks of one axis: the explicit ones from their list, and the
// others from the list for automatic tracks, which starts again at its end.
std::expected<GridSlice, Error> GridPlan::add_tracks(const Style& style, Property explicit_list,
                                                     Property automatic_list,
                                                     Extent extent) noexcept {
    const std::span<const TrackListItem> sizes = track_list(explicit_list, style);
    const std::span<const TrackListItem> automatic = track_list(automatic_list, style);
    const auto automatic_count = static_cast<std::int32_t>(automatic.size());
    const std::int32_t explicit_count = count_tracks(sizes);
    if (const std::expected<void, Error> reserved =
            tracks_.reserve_more(static_cast<std::size_t>(extent.count));
        !reserved) {
        return std::unexpected(reserved.error());
    }
    const GridSlice slice{
        .first = static_cast<std::uint32_t>(tracks_.size()),
        .count = static_cast<std::uint32_t>(extent.count),
    };
    // The automatic track `place` after the explicit ones, or before them for a
    // negative number: the last size of the list is next to the explicit grid.
    const auto add_automatic = [&](std::int32_t place) noexcept {
        GridTrack track;
        if (automatic_count != 0) {
            const std::int32_t index =
                ((place % automatic_count) + automatic_count) % automatic_count;
            track.size = automatic[static_cast<std::size_t>(index)].size;
        }
        tracks_.push_back_within_capacity(track);
    };
    for (std::int32_t place = -extent.before; place < 0; ++place) {
        add_automatic(place);
    }
    for (std::size_t index = 0; index < sizes.size();) {
        const std::size_t part = std::max<std::size_t>(sizes[index].repeat_size, 1);
        const std::size_t times = std::max<std::size_t>(sizes[index].repeat_count, 1);
        for (std::size_t time = 0; time < times; ++time) {
            for (const TrackListItem& item : sizes.subspan(index, part)) {
                GridTrack track;
                track.size = item.size;
                tracks_.push_back_within_capacity(track);
            }
        }
        index += part;
    }
    for (std::int32_t place = 0; place < extent.count - extent.before - explicit_count; ++place) {
        add_automatic(place);
    }
    return slice;
}

} // namespace rakit::ui
