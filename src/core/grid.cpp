#include "core/grid.hpp"

#include "core/array.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/grid_tracks.hpp"
#include "core/inline_content.hpp"
#include "core/style.hpp"
#include "core/track_lists.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {
namespace {

// How many times the sizes of a list item repeat, where auto-fill and auto-fit
// repeat `repeats` times. 1 for an item that is not in a repeat().
std::int32_t times_of(const TrackListItem& item, std::int32_t repeats) noexcept {
    if (item.repeats_to_fit()) {
        return repeats;
    }
    return std::max<std::int32_t>(item.repeat_count, 1);
}

// The number of columns or rows that a list makes.
std::int32_t count_tracks(std::span<const TrackListItem> list, std::int32_t repeats) noexcept {
    std::int32_t count = 0;
    for (std::size_t index = 0; index < list.size();) {
        const std::int32_t size = std::max<std::int32_t>(list[index].repeat_size, 1);
        count += times_of(list[index], repeats) * size;
        index += static_cast<std::size_t>(size);
    }
    return count;
}

bool has_repeat_to_fit(std::span<const TrackListItem> list) noexcept {
    return std::ranges::any_of(
        list, [](const TrackListItem& item) noexcept { return item.repeats_to_fit(); });
}

Property template_of(GridAxis axis) noexcept {
    return axis == GridAxis::columns ? Property::grid_template_columns
                                     : Property::grid_template_rows;
}

// True when the items with no place fill the columns first.
bool flows_in_columns(const Style& style) noexcept {
    return style.grid_auto_flow == GridAutoFlow::column ||
           style.grid_auto_flow == GridAutoFlow::column_dense;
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

template <class Lines> bool overlap(const Lines& first, const Lines& second) noexcept {
    return first.first < second.end() && second.first < first.end();
}

} // namespace

std::int32_t max_repeats(std::span<const TrackListItem> list) noexcept {
    const auto item = std::ranges::find_if(
        list, [](const TrackListItem& other) noexcept { return other.repeats_to_fit(); });
    if (item == list.end()) {
        return 1;
    }
    const std::int32_t others = count_tracks(list, 0);
    return (static_cast<std::int32_t>(max_grid_number) - others) / item->repeat_size;
}

// The places where the search for a cell starts with dense, for the last sizes
// of items. Without them, each item starts at the first cell of the grid.
class GridPlan::DenseStarts {
  public:
    // The place for an item. Where a smaller item has no space, this one has
    // none.
    [[nodiscard]] Cursor start_for(const Area& area) const noexcept {
        Cursor start;
        for (const DenseStart& other : starts_) {
            const bool same_line =
                !other.minor.fixed || (area.minor.fixed && other.minor.first == area.minor.first);
            if (same_line && other.minor.count <= area.minor.count &&
                other.major_count <= area.major.count) {
                start = std::max(start, other.cursor);
            }
        }
        return start;
    }

    // Keeps the end of an item that has its place now.
    void set_start(const Area& area, const Cursor& cursor) noexcept {
        const auto same_size = [&area](const DenseStart& other) noexcept {
            return other.major_count == area.major.count && other.minor.count == area.minor.count &&
                   other.minor.fixed == area.minor.fixed &&
                   (!area.minor.fixed || other.minor.first == area.minor.first);
        };
        const std::span<DenseStart> starts = starts_;
        auto place = std::ranges::find_if(starts, same_size);
        if (place == starts.end()) {
            place = starts.begin() + next_;
            next_ = (next_ + 1) % start_count;
        }
        *place = DenseStart{.minor = area.minor, .major_count = area.major.count, .cursor = cursor};
    }

  private:
    static constexpr std::ptrdiff_t start_count = 32;
    std::array<DenseStart, start_count> starts_{};
    std::ptrdiff_t next_ = 0;
};

std::expected<void, Error> GridPlan::build(std::span<const Node> nodes,
                                           std::span<const Style> styles,
                                           const InlineContent* content) noexcept {
    grids_.clear();
    items_.clear();
    tracks_.clear();
    shared_tracks_.clear();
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
    Grid grid;
    grid.node = node;
    grid.repeats_to_fit = has_repeat_to_fit(track_list(Property::grid_template_columns, style)) ||
                          has_repeat_to_fit(track_list(Property::grid_template_rows, style));
    grid.items.first = static_cast<std::uint32_t>(items_.size());
    if (const std::expected<void, Error> added = add_items(node, nodes, styles, content); !added) {
        return added;
    }
    grid.items.count = static_cast<std::uint32_t>(items_.size()) - grid.items.first;
    const std::expected<Capacity, Error> capacity = reserve_for(grid, nodes, styles);
    if (!capacity) {
        return std::unexpected(capacity.error());
    }
    if (grid.repeats_to_fit) {
        if (const std::expected<void, Error> shared = share_tracks(grid, *capacity, nodes);
            !shared) {
            return shared;
        }
        return grids_.push_back(grid);
    }
    const Extents extents = place_items(grid, GridRepeats(), nodes, styles);
    grid.columns = GridSlice{
        .first = static_cast<std::uint32_t>(tracks_.size()),
        .count = static_cast<std::uint32_t>(extents.columns.count),
    };
    grid.rows = GridSlice{
        .first = grid.columns.first + grid.columns.count,
        .count = static_cast<std::uint32_t>(extents.rows.count),
    };
    const std::size_t count = std::size_t{grid.columns.count} + grid.rows.count;
    if (const std::expected<void, Error> reserved = tracks_.reserve_more(count); !reserved) {
        return reserved;
    }
    for (std::size_t index = 0; index < count; ++index) {
        tracks_.push_back_within_capacity(GridTrack());
    }
    fill_tracks(tracks(grid, GridAxis::columns), style, GridAxis::columns, extents.columns, 1);
    fill_tracks(tracks(grid, GridAxis::rows), style, GridAxis::rows, extents.rows, 1);
    return grids_.push_back(grid);
}

std::expected<void, Error> GridPlan::add_items(NodeIndex node, std::span<const Node> nodes,
                                               std::span<const Style> styles,
                                               const InlineContent* content) noexcept {
    for (NodeIndex child = nodes[node].first_child; child != no_node;
         child = nodes[child].next_sibling) {
        if (!is_grid_item(child, nodes, styles, content)) {
            continue;
        }
        GridItem item;
        item.node = child;
        if (const std::expected<void, Error> added = items_.push_back(item); !added) {
            return added;
        }
    }
    return {};
}

// Reserves the work space for the placement of a grid with any number of
// repeats, and gives the most tracks that the grid can have.
std::expected<GridPlan::Capacity, Error>
GridPlan::reserve_for(const Grid& grid, std::span<const Node> nodes,
                      std::span<const Style> styles) noexcept {
    const Style& style = styles[grid.node];
    const GridRepeats most{
        .columns = max_repeats(track_list(Property::grid_template_columns, style)),
        .rows = max_repeats(track_list(Property::grid_template_rows, style)),
    };
    if (const std::expected<void, Error> reserved = areas_.reserve(grid.items.count); !reserved) {
        return std::unexpected(reserved.error());
    }
    // An axis needs the tracks before the explicit grid, those up to the last
    // given line, and those of the items with no line, one after the other. With
    // more repeats, a negative line moves to the end, so the two limits have
    // the largest numbers.
    struct Needs {
        std::int32_t before = 0;
        std::int32_t end = 0;
        std::int32_t others = 0;

        void add(const Lines& lines) noexcept {
            if (lines.fixed) {
                before = std::max(before, -lines.first);
                end = std::max(end, lines.end());
            } else {
                others += lines.count;
            }
        }
        [[nodiscard]] std::size_t count() const noexcept {
            return static_cast<std::size_t>(before) + static_cast<std::size_t>(end) +
                   static_cast<std::size_t>(others);
        }
    };
    Needs minor;
    Needs major;
    std::size_t blockers = 0;
    for (const GridRepeats& repeats : {GridRepeats(), most}) {
        read_areas(grid, repeats, nodes, styles);
        minor.others = 0;
        major.others = 0;
        std::size_t parts = 0;
        for (const Area& area : areas_.span()) {
            minor.add(area.minor);
            major.add(area.major);
            parts += blocker_count(area);
        }
        blockers = std::max(blockers, parts);
    }
    const bool in_columns = flows_in_columns(style);
    Needs& columns = in_columns ? major : minor;
    Needs& rows = in_columns ? minor : major;
    columns.end =
        std::max(columns.end,
                 count_tracks(track_list(Property::grid_template_columns, style), most.columns));
    rows.end = std::max(rows.end,
                        count_tracks(track_list(Property::grid_template_rows, style), most.rows));
    const Capacity capacity{.columns = columns.count(), .rows = rows.count()};
    if (const std::expected<void, Error> reserved = blockers_.reserve(blockers); !reserved) {
        return std::unexpected(reserved.error());
    }
    if (const std::expected<void, Error> reserved =
            line_numbers_.reserve(std::max(capacity.columns, capacity.rows));
        !reserved) {
        return std::unexpected(reserved.error());
    }
    return capacity;
}

// Gives a grid with `repeats_to_fit` its part of shared_tracks_: after the one
// of the nearest such grid around it.
std::expected<void, Error> GridPlan::share_tracks(Grid& grid, const Capacity& capacity,
                                                  std::span<const Node> nodes) noexcept {
    std::uint32_t first = 0;
    for (NodeIndex node = nodes[grid.node].parent; node != no_node && first == 0;
         node = nodes[node].parent) {
        // A parent comes before its children in the nodes, so the grids are in
        // the order of their nodes.
        const std::span<const Grid> grids = grids_.span();
        const auto around = std::ranges::lower_bound(grids, node, {}, &Grid::node);
        if (around != grids.end() && around->node == node && around->repeats_to_fit) {
            first = around->shared_end;
        }
    }
    grid.columns.first = first;
    grid.rows.first = first + static_cast<std::uint32_t>(capacity.columns);
    grid.shared_end = grid.rows.first + static_cast<std::uint32_t>(capacity.rows);
    if (grid.shared_end <= shared_tracks_.size()) {
        return {};
    }
    if (const std::expected<void, Error> reserved =
            shared_tracks_.reserve_more(grid.shared_end - shared_tracks_.size());
        !reserved) {
        return reserved;
    }
    while (shared_tracks_.size() < grid.shared_end) {
        shared_tracks_.push_back_within_capacity(GridTrack());
    }
    return {};
}

void GridPlan::place(Grid& grid, GridRepeats repeats, std::span<const Node> nodes,
                     std::span<const Style> styles) noexcept {
    const Style& style = styles[grid.node];
    const Extents extents = place_items(grid, repeats, nodes, styles);
    grid.columns.count = static_cast<std::uint32_t>(extents.columns.count);
    grid.rows.count = static_cast<std::uint32_t>(extents.rows.count);
    fill_tracks(tracks(grid, GridAxis::columns), style, GridAxis::columns, extents.columns,
                repeats.columns);
    fill_tracks(tracks(grid, GridAxis::rows), style, GridAxis::rows, extents.rows, repeats.rows);
    remove_empty_tracks(grid, GridAxis::columns, style, extents.columns, repeats.columns);
    remove_empty_tracks(grid, GridAxis::rows, style, extents.rows, repeats.rows);
}

// Fills areas_ with the lines that the styles of the items give.
void GridPlan::read_areas(const Grid& grid, GridRepeats repeats, std::span<const Node> nodes,
                          std::span<const Style> styles) noexcept {
    const Style& container = styles[grid.node];
    const std::int32_t columns =
        count_tracks(track_list(Property::grid_template_columns, container), repeats.columns);
    const std::int32_t rows =
        count_tracks(track_list(Property::grid_template_rows, container), repeats.rows);
    const bool in_columns = flows_in_columns(container);
    areas_.clear();
    for (const GridItem& item : items(grid)) {
        Area area;
        // The style of a text is the one of its parent.
        if (nodes[item.node].kind == NodeKind::element) {
            const Style& style = styles[item.node];
            (in_columns ? area.major : area.minor) =
                lines_of(grid_line(style, Property::grid_column_start),
                         grid_line(style, Property::grid_column_end), columns);
            (in_columns ? area.minor : area.major) =
                lines_of(grid_line(style, Property::grid_row_start),
                         grid_line(style, Property::grid_row_end), rows);
        }
        areas_.push_back_within_capacity(area);
    }
}

// Finds the cells of the items (CSS Grid 1, section 8.5), and gives the number
// of columns and rows.
GridPlan::Extents GridPlan::place_items(const Grid& grid, GridRepeats repeats,
                                        std::span<const Node> nodes,
                                        std::span<const Style> styles) noexcept {
    const Style& style = styles[grid.node];
    const std::int32_t explicit_columns =
        count_tracks(track_list(Property::grid_template_columns, style), repeats.columns);
    const std::int32_t explicit_rows =
        count_tracks(track_list(Property::grid_template_rows, style), repeats.rows);
    const bool in_columns = flows_in_columns(style);
    const bool dense = style.grid_auto_flow == GridAutoFlow::row_dense ||
                       style.grid_auto_flow == GridAutoFlow::column_dense;
    const std::int32_t explicit_minor = in_columns ? explicit_rows : explicit_columns;
    const std::int32_t explicit_major = in_columns ? explicit_columns : explicit_rows;
    read_areas(grid, repeats, nodes, styles);

    // The items that give a line on both axes have their place. Then those
    // that give their major line, then the others.
    Extent major = extent_of(areas_.span(), &Area::major, explicit_major);
    const std::int32_t minor_before = extent_of(areas_.span(), &Area::minor, explicit_minor).before;
    place_in_major(major.count, dense);
    Extent minor = extent_of(areas_.span(), &Area::minor, explicit_minor + minor_before);
    minor.before = minor_before;
    place_others(minor.count, dense);

    // With no explicit track, the grid ends after its last item, as in Chrome.
    minor.count = explicit_minor == 0 ? 0 : minor.count;
    major.count = explicit_major == 0 ? 0 : major.count;
    const std::span<GridItem> placed = items(grid);
    for (std::size_t index = 0; index < areas_.size(); ++index) {
        const Area& area = areas_[index];
        const GridRange minor_range{
            .first = static_cast<std::uint32_t>(area.minor.first),
            .count = static_cast<std::uint32_t>(area.minor.count),
        };
        const GridRange major_range{
            .first = static_cast<std::uint32_t>(area.major.first),
            .count = static_cast<std::uint32_t>(area.major.count),
        };
        placed[index].columns = in_columns ? major_range : minor_range;
        placed[index].rows = in_columns ? minor_range : major_range;
        minor.count = std::max(minor.count, area.minor.end());
        major.count = std::max(major.count, area.major.end());
    }
    return Extents{.columns = in_columns ? major : minor, .rows = in_columns ? minor : major};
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

// The number of parts of an item in blockers_.
std::size_t GridPlan::blocker_count(const Area& area) noexcept {
    return static_cast<std::size_t>((area.major.count + blocker_size - 1) / blocker_size);
}

// Adds the parts of an item to blockers_, by their first major line.
void GridPlan::add_blocker(const Area& area) noexcept {
    Area part = area;
    for (std::int32_t first = area.major.first; first < area.major.end(); first += blocker_size) {
        part.major.first = first;
        part.major.count = std::min(blocker_size, area.major.end() - first);
        const std::span<const Area> blockers = blockers_.span();
        const auto place =
            std::ranges::upper_bound(blockers, first, {},
                                     [](const Area& other) noexcept { return other.major.first; }) -
            blockers.begin();
        // reserve_for() made the room, so this cannot fail.
        [[maybe_unused]] const std::expected<void, Error> added =
            blockers_.replace(static_cast<std::size_t>(place), static_cast<std::size_t>(place),
                              std::span<const Area>(&part, 1));
    }
}

// The blockers that can cover the major lines of `area`.
std::span<const GridPlan::Area> GridPlan::blockers_near(const Area& area) const noexcept {
    const std::span<const Area> blockers = blockers_.span();
    const auto first_major = [](const Area& other) noexcept { return other.major.first; };
    const auto begin =
        std::ranges::upper_bound(blockers, area.major.first - blocker_size, {}, first_major);
    const auto end =
        std::ranges::lower_bound(begin, blockers.end(), area.major.end(), {}, first_major);
    return {begin, end};
}

// Moves an item along the minor axis to the first free cells from its place.
void GridPlan::move_to_free_minor(Area& area) const noexcept {
    const std::span<const Area> blockers = blockers_near(area);
    for (bool moved = true; moved;) {
        moved = false;
        for (const Area& blocker : blockers) {
            if (overlap(area.major, blocker.major) && overlap(area.minor, blocker.minor)) {
                area.minor.first = blocker.minor.end();
                moved = true;
            }
        }
    }
}

// Moves an item along the major axis to the first free cells from its place.
void GridPlan::move_to_free_major(Area& area) const noexcept {
    for (bool moved = true; moved;) {
        moved = false;
        for (const Area& blocker : blockers_near(area)) {
            if (overlap(area.major, blocker.major) && overlap(area.minor, blocker.minor)) {
                area.major.first = blocker.major.end();
                moved = true;
            }
        }
    }
}

// Places the items that give only their major line: each one after the last
// such item of its line, or from the start with dense, in the first free cells.
// Fills blockers_ with all items that have their place, when other items need
// it.
void GridPlan::place_in_major(std::int32_t major_count, bool dense) noexcept {
    blockers_.clear();
    line_numbers_.clear();
    const std::span<Area> areas = areas_.span();
    const auto gives_both = [](const Area& area) noexcept {
        return area.major.fixed && area.minor.fixed;
    };
    if (std::ranges::all_of(areas, gives_both)) {
        return;
    }
    for (const Area& area : areas) {
        if (gives_both(area)) {
            add_blocker(area);
        }
    }
    for (Area& area : areas) {
        if (!area.major.fixed || area.minor.fixed) {
            continue;
        }
        // Where the last item of each major line ends.
        while (line_numbers_.size() < static_cast<std::size_t>(major_count)) {
            line_numbers_.push_back_within_capacity(0);
        }
        std::int32_t& line_end = line_numbers_[static_cast<std::size_t>(area.major.first)];
        area.minor.first = dense ? 0 : line_end;
        move_to_free_minor(area);
        line_end = area.minor.end();
        add_blocker(area);
    }
}

// Places the items that do not give their major line, in document order. With
// dense, each one goes into the first free cells of the grid. Without it, the
// cursor never goes back, so an empty cell can stay.
void GridPlan::place_others(std::int32_t minor_count, bool dense) noexcept {
    DenseStarts starts;
    Cursor cursor;
    for (Area& area : areas_.span()) {
        if (area.major.fixed) {
            continue;
        }
        find_place(area, dense ? starts.start_for(area) : cursor, minor_count);
        cursor = Cursor{.major = area.major.first, .minor = area.minor.end()};
        if (dense) {
            starts.set_start(area, cursor);
        }
        // Without dense, an item in one major line is always behind the cursor.
        if (dense || area.major.count > 1) {
            add_blocker(area);
        }
    }
}

// Gives an item the first free cells from `start`.
void GridPlan::find_place(Area& area, const Cursor& start,
                          std::int32_t minor_count) const noexcept {
    area.major.first = start.major;
    if (area.minor.fixed) {
        area.major.first += area.minor.first < start.minor ? 1 : 0;
        move_to_free_major(area);
        return;
    }
    area.minor.first = start.minor;
    move_to_free_minor(area);
    // The grid has at least the size of its largest item, so a line with no
    // blocker has a place.
    while (area.minor.end() > minor_count) {
        area.minor.first = 0;
        ++area.major.first;
        move_to_free_minor(area);
    }
}

// Sets the sizes of the tracks of one axis: the explicit ones from their list,
// and the others from the list for automatic tracks, which starts again at its
// end.
void GridPlan::fill_tracks(std::span<GridTrack> tracks, const Style& style, GridAxis axis,
                           const Extent& extent, std::int32_t repeats) noexcept {
    const std::span<const TrackListItem> sizes = track_list(template_of(axis), style);
    const std::span<const TrackListItem> automatic = track_list(
        axis == GridAxis::columns ? Property::grid_auto_columns : Property::grid_auto_rows, style);
    const auto automatic_count = static_cast<std::int32_t>(automatic.size());
    std::size_t next = 0;
    const auto add = [&](const TrackSize& size) noexcept {
        tracks[next] = GridTrack();
        tracks[next].size = size;
        ++next;
    };
    // The automatic track `place` after the explicit ones, or before them for a
    // negative number: the last size of the list is next to the explicit grid.
    const auto add_automatic = [&](std::int32_t place) noexcept {
        if (automatic_count == 0) {
            add(TrackSize());
            return;
        }
        const std::int32_t index = ((place % automatic_count) + automatic_count) % automatic_count;
        add(automatic[static_cast<std::size_t>(index)].size);
    };
    // With no explicit track, the grid can end before the explicit grid.
    for (std::int32_t place = -extent.before; place < 0 && next < tracks.size(); ++place) {
        add_automatic(place);
    }
    for (std::size_t index = 0; index < sizes.size();) {
        const std::size_t part = std::max<std::size_t>(sizes[index].repeat_size, 1);
        for (std::int32_t time = times_of(sizes[index], repeats); time > 0; --time) {
            for (const TrackListItem& item : sizes.subspan(index, part)) {
                add(item.size);
            }
        }
        index += part;
    }
    for (std::int32_t place = 0; next < tracks.size(); ++place) {
        add_automatic(place);
    }
}

// Takes the tracks of an auto-fit that have no item out of the grid. The
// specification gives them the size 0 with no gap (CSS Grid 1, section
// 7.2.3.2). No item is in them, so that is the same.
void GridPlan::remove_empty_tracks(Grid& grid, GridAxis axis, const Style& style,
                                   const Extent& extent, std::int32_t repeats) noexcept {
    const std::span<const TrackListItem> sizes = track_list(template_of(axis), style);
    const auto repeat = std::ranges::find(sizes, repeat_auto_fit, &TrackListItem::repeat_count);
    if (repeat == sizes.end()) {
        return;
    }
    const auto index = static_cast<std::size_t>(repeat - sizes.begin());
    const auto first = static_cast<std::size_t>(extent.before) +
                       static_cast<std::size_t>(count_tracks(sizes.first(index), repeats));
    const std::size_t end = first + (static_cast<std::size_t>(repeats) * repeat->repeat_size);
    const std::span<GridTrack> all = tracks(grid, axis);
    // 1 for a track that stays, then its new number.
    line_numbers_.clear();
    for (std::size_t track = 0; track < all.size(); ++track) {
        line_numbers_.push_back_within_capacity(track >= first && track < end ? 0 : 1);
    }
    for (const GridItem& item : items(grid)) {
        const GridRange& range = item.range(axis);
        std::ranges::fill(line_numbers_.span().subspan(range.first, range.count), 1);
    }
    std::uint32_t count = 0;
    for (std::size_t track = 0; track < all.size(); ++track) {
        if (line_numbers_[track] != 0) {
            all[count] = all[track];
            line_numbers_[track] = static_cast<std::int32_t>(count);
            ++count;
        }
    }
    for (GridItem& item : items(grid)) {
        GridRange& range = axis == GridAxis::columns ? item.columns : item.rows;
        range.first = static_cast<std::uint32_t>(line_numbers_[range.first]);
    }
    (axis == GridAxis::columns ? grid.columns : grid.rows).count = count;
}

} // namespace rakit::ui
