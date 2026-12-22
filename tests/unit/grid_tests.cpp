// Unit tests of the grid module: the sizes of columns and rows, and the places
// of the items. The browser fixtures grid_*.html test the full layout.
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/grid.hpp"
#include "core/grid_tracks.hpp"
#include "core/host_allocator.hpp"
#include "core/length_formulas.hpp"
#include "core/style.hpp"
#include "core/track_lists.hpp"
#include "rakit_test.hpp"
#include "test_host.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <span>
#include <string>
#include <vector>

using rakit::test::CountingAllocator;
using rakit::ui::Display;
using rakit::ui::Error;
using rakit::ui::Grid;
using rakit::ui::GridAutoFlow;
using rakit::ui::GridAxis;
using rakit::ui::GridItem;
using rakit::ui::GridLine;
using rakit::ui::GridPlan;
using rakit::ui::GridRange;
using rakit::ui::GridRepeats;
using rakit::ui::GridSpace;
using rakit::ui::GridTrack;
using rakit::ui::HostAllocator;
using rakit::ui::LengthFormulas;
using rakit::ui::no_node;
using rakit::ui::Node;
using rakit::ui::NodeIndex;
using rakit::ui::NodeKind;
using rakit::ui::repeat_auto_fill;
using rakit::ui::repeat_auto_fit;
using rakit::ui::Style;
using rakit::ui::TrackListItem;
using rakit::ui::TrackMax;
using rakit::ui::TrackMin;
using rakit::ui::TrackSize;
using rakit::ui::TrackSizing;

namespace {

GridTrack track(TrackMin min, float min_value, TrackMax max, float max_value) {
    GridTrack result;
    rakit::ui::set_track(result, min, min_value, max, max_value);
    return result;
}

GridTrack fixed(float size) {
    return track(TrackMin::fixed, size, TrackMax::fixed, size);
}
GridTrack fraction(float factor) {
    return track(TrackMin::automatic, 0.0F, TrackMax::fraction, factor);
}
GridTrack automatic() {
    return track(TrackMin::automatic, 0.0F, TrackMax::automatic, 0.0F);
}

// An item in `count` columns from `first`.
GridItem item(std::uint32_t first, std::uint32_t count, float min_content, float max_content) {
    GridItem result;
    result.columns = GridRange{.first = first, .count = count};
    result.minimum = min_content;
    result.min_content = min_content;
    result.max_content = max_content;
    return result;
}

// The sizes of the columns, rounded to px, as "10 20 30".
std::string sizes(std::vector<GridTrack> tracks, const std::vector<GridItem>& items,
                  const TrackSizing& sizing) {
    std::vector<std::uint32_t> order(items.size());
    rakit::ui::size_tracks(tracks, items, order, sizing);
    std::string text;
    for (const GridTrack& result : tracks) {
        text += (text.empty() ? "" : " ") + std::to_string(std::lround(result.base));
    }
    return text;
}

// The lines of an item in the order of grid-area: row start, column start, row
// end, column end.
constexpr GridLine line(int number) {
    return GridLine{.line = static_cast<std::int16_t>(number), .span = 0};
}
constexpr GridLine span(unsigned count) {
    return GridLine{.line = 0, .span = static_cast<std::uint16_t>(count)};
}
constexpr GridLine any{};
struct Place {
    GridLine row_start = any;
    GridLine column_start = any;
    GridLine row_end = any;
    GridLine column_end = any;
};

// The columns and rows of a grid, and how its items flow.
struct Container {
    std::vector<TrackListItem> columns;
    std::vector<TrackListItem> rows;
    GridAutoFlow flow = GridAutoFlow::row;
};

// `count` columns or rows of one repeat().
TrackListItem repeat(std::uint16_t count) {
    return TrackListItem{.size = TrackSize(), .repeat_count = count, .repeat_size = 1};
}

// A grid and its items.
class Placement {
  public:
    Placement(std::initializer_list<Place> places) : Placement(Container(), places) {}

    Placement(const Container& container, std::initializer_list<Place> places)
        : formulas_(HostAllocator(memory_.interface())) {
        const auto count = static_cast<NodeIndex>(places.size());
        nodes_.push_back(node(no_node, count == 0 ? no_node : 1, no_node));
        Style& grid = styles_.emplace_back();
        grid.display = Display::grid;
        grid.grid_auto_flow = container.flow;
        grid.formulas = &formulas_;
        grid.tracks[0] = add_list(container.columns);
        grid.tracks[1] = add_list(container.rows);
        for (const Place& place : places) {
            const auto index = static_cast<NodeIndex>(nodes_.size());
            nodes_.push_back(node(0, no_node, index < count ? index + 1 : no_node));
            Style& style = styles_.emplace_back();
            style.display = Display::block;
            style.grid_lines = {
                place.row_start,
                place.row_end,
                place.column_start,
                place.column_end,
            };
        }
    }

    [[nodiscard]] std::span<const Node> nodes() const noexcept { return nodes_; }
    [[nodiscard]] std::span<const Style> styles() const noexcept { return styles_; }

    // The cells of each item as "column+count,row+count", then the numbers of
    // columns and rows. `repeats` is for a grid with auto-fill or auto-fit.
    [[nodiscard]] std::string text(GridRepeats repeats = GridRepeats()) const {
        CountingAllocator counting;
        GridPlan plan{HostAllocator(counting.interface())};
        CHECK(plan.build(nodes_, styles_, nullptr).has_value());
        CHECK(plan.grids().size() == 1);
        std::string text;
        for (Grid& grid : plan.grids()) {
            if (grid.repeats_to_fit) {
                const std::size_t before = counting.total_allocations();
                plan.place(grid, repeats, nodes_, styles_);
                CHECK(counting.total_allocations() == before);
            }
            for (const GridItem& placed : plan.items(grid)) {
                text += std::to_string(placed.columns.first) + "+" +
                        std::to_string(placed.columns.count) + "," +
                        std::to_string(placed.rows.first) + "+" +
                        std::to_string(placed.rows.count) + " ";
            }
            text += std::to_string(plan.tracks(grid, GridAxis::columns).size()) + "x" +
                    std::to_string(plan.tracks(grid, GridAxis::rows).size());
        }
        return text;
    }

  private:
    std::uint16_t add_list(const std::vector<TrackListItem>& items) {
        if (items.empty()) {
            return 0;
        }
        rakit::ui::TrackLists& lists = formulas_.track_lists();
        lists.start();
        for (const TrackListItem& item : items) {
            CHECK(lists.add(item).has_value());
        }
        return lists.finish().value_or(std::uint16_t{0});
    }

    static Node node(NodeIndex parent, NodeIndex first_child, NodeIndex next) {
        return Node{
            .kind = NodeKind::element,
            .name_or_text = "div",
            .parent = parent,
            .first_child = first_child,
            .next_sibling = next,
            .previous_sibling = no_node,
            .first_attribute = 0,
            .attribute_count = 0,
            .position = {.line = 1, .column = 1},
        };
    }

    CountingAllocator memory_;
    LengthFormulas formulas_;
    std::vector<Node> nodes_;
    std::vector<Style> styles_;
};

} // namespace

TEST_CASE("fixed columns keep their size, and fr columns share the rest without the gaps") {
    CHECK(sizes({fixed(50.0F), fraction(1.0F), fraction(2.0F)}, {},
                TrackSizing{.available = 200.0F, .gap = 10.0F}) == "50 43 87");
    // Less than 1fr in total does not fill the space.
    CHECK(sizes({fraction(0.25F), fraction(0.25F)}, {}, TrackSizing{.available = 200.0F}) ==
          "50 50");
    CHECK(sizes({fixed(150.0F), fraction(1.0F)}, {}, TrackSizing{.available = 100.0F}) == "150 0");
}

TEST_CASE("an fr column is not smaller than its items need") {
    const std::vector<GridItem> items = {item(0, 1, 150.0F, 180.0F)};
    CHECK(sizes({fraction(1.0F), fraction(1.0F)}, items, TrackSizing{.available = 200.0F}) ==
          "150 50");
    const GridTrack shrinks = track(TrackMin::fixed, 0.0F, TrackMax::fraction, 1.0F);
    CHECK(sizes({shrinks, shrinks}, items, TrackSizing{.available = 200.0F}) == "100 100");
}

TEST_CASE("auto columns take the free space only when they stretch") {
    const std::vector<GridItem> items = {item(0, 1, 10.0F, 30.0F), item(1, 1, 10.0F, 50.0F)};
    CHECK(sizes({automatic(), automatic()}, items, TrackSizing{.available = 200.0F}) == "30 50");
    CHECK(sizes({automatic(), automatic()}, items,
                TrackSizing{.available = 200.0F, .stretch = true}) == "90 110");
    // With too little space, they stay between min-content and max-content.
    CHECK(sizes({automatic(), automatic()}, items,
                TrackSizing{.available = 40.0F, .stretch = true}) == "20 20");
}

TEST_CASE("an item in more than one column makes the ones with a content size larger") {
    const std::vector<GridItem> items = {item(0, 2, 90.0F, 90.0F), item(1, 1, 10.0F, 10.0F)};
    CHECK(sizes({fixed(20.0F), automatic()}, items, TrackSizing{.available = 200.0F}) == "20 70");
    // The second column does not grow: its own item needs no more.
    CHECK(sizes({automatic(), automatic()}, items,
                TrackSizing{.available = 200.0F, .gap = 10.0F}) == "70 10");
}

TEST_CASE("the content sizes of a grid come from the min-content or max-content of its items") {
    const std::vector<GridItem> items = {item(0, 1, 10.0F, 30.0F), item(1, 1, 20.0F, 50.0F)};
    CHECK(sizes({automatic(), fraction(1.0F)}, items,
                TrackSizing{.space = GridSpace::min_content}) == "10 20");
    CHECK(sizes({automatic(), fraction(1.0F)}, items,
                TrackSizing{.space = GridSpace::max_content}) == "30 50");
    CHECK(sizes({track(TrackMin::automatic, 0.0F, TrackMax::fit_content, 40.0F), automatic()},
                {item(0, 1, 10.0F, 90.0F)}, TrackSizing{.available = 200.0F}) == "40 0");
}

TEST_CASE("items with no place go one below the other in a grid with no column list") {
    CHECK(Placement({}).text() == "0x0");
    CHECK(Placement({Place{}, Place{}}).text() == "0+1,0+1 0+1,1+1 1x2");
}

TEST_CASE("a grid item goes to its lines, and a span gives the other line") {
    CHECK(Placement({Place{.row_start = line(2), .column_start = line(3)}}).text() ==
          "2+1,1+1 3x2");
    CHECK(Placement({Place{.row_start = span(2),
                           .column_start = line(1),
                           .row_end = line(4),
                           .column_end = span(3)}})
              .text() == "0+3,1+2 3x3");
    // The lines change places when the end is before the start.
    CHECK(Placement({Place{.row_start = line(1), .column_start = line(4), .column_end = line(2)}})
              .text() == "1+2,0+1 3x1");
    // The span of the end has no effect with another one.
    CHECK(Placement({Place{.column_start = span(2), .column_end = span(3)}}).text() ==
          "0+2,0+1 2x1");
}

TEST_CASE("a negative line can add columns before the grid, and then all items move") {
    // With no explicit column, line -1 is line 1.
    CHECK(Placement({Place{.row_start = line(1), .column_start = line(-3)},
                     Place{.row_start = line(1), .column_start = line(1)}})
              .text() == "0+1,0+1 2+1,0+1 3x1");
}

TEST_CASE("an item with no place takes the next free cells and does not go back") {
    CHECK(Placement({Place{.row_start = line(1), .column_start = line(2)},
                     Place{.column_start = span(2)}, Place{}, Place{.row_start = line(1)}})
              .text() == "1+1,0+1 0+2,1+1 0+1,2+1 0+1,0+1 2x3");
}

TEST_CASE("an item in many rows keeps the items after it out of its cells") {
    CHECK(Placement({Place{.row_start = line(5), .column_start = line(3)},
                     Place{.row_start = span(3)}, Place{}, Place{}, Place{}, Place{}})
              .text() == "2+1,4+1 0+1,0+3 1+1,0+1 2+1,0+1 1+1,1+1 2+1,1+1 3x5");
}

TEST_CASE("a small rounding error does not make the other fr tracks smaller") {
    // The first item is 0.00001 px larger than two of three parts.
    const std::vector<GridItem> items = {item(1, 1, 179.90677F, 179.90677F)};
    CHECK(sizes({fraction(0.5F), fraction(1.0F)}, items, TrackSizing{.available = 269.86F}) ==
          "90 180");
}

TEST_CASE("dense puts an item in the first free cells of the grid") {
    constexpr Place cell;
    constexpr Place wide{.column_start = span(3)};
    constexpr Place square{.row_start = span(2), .column_start = span(2)};
    const auto places = {cell, wide, cell, cell, square, cell};
    CHECK(Placement(Container{.columns = {repeat(3)}, .rows = {}}, places).text() ==
          "0+1,0+1 0+3,1+1 0+1,2+1 1+1,2+1 0+2,3+2 2+1,3+1 3x5");
    CHECK(Placement(Container{.columns = {repeat(3)}, .rows = {}, .flow = GridAutoFlow::row_dense},
                    places)
              .text() == "0+1,0+1 0+3,1+1 1+1,0+1 2+1,0+1 0+2,2+2 2+1,2+1 3x4");
}

TEST_CASE("dense puts an item with a line in the first free cells of its row or column") {
    CHECK(Placement(Container{.columns = {repeat(4)}, .rows = {}, .flow = GridAutoFlow::row_dense},
                    {Place{.row_start = line(1), .column_start = line(2)},
                     Place{.row_start = line(1), .column_start = span(2)},
                     Place{.row_start = line(1)}, Place{.column_start = line(2)},
                     Place{.column_start = line(1)}})
              .text() == "1+1,0+1 2+2,0+1 0+1,0+1 1+1,1+1 0+1,1+1 4x2");
}

TEST_CASE("an item in many rows keeps dense items out of all its cells") {
    CHECK(Placement(Container{.columns = {repeat(2)}, .rows = {}, .flow = GridAutoFlow::row_dense},
                    {Place{.row_start = line(1), .column_start = line(1), .row_end = span(10)},
                     Place{.column_start = span(2)}, Place{}, Place{}})
              .text() == "0+1,0+10 0+2,10+1 1+1,0+1 1+1,1+1 2x11");
}

TEST_CASE("grid-auto-flow: column fills the columns first") {
    constexpr Place cell;
    constexpr Place tall{.row_start = span(2)};
    constexpr Place in_column{.column_start = line(2)};
    constexpr Place in_row{.row_start = line(-2)};
    CHECK(Placement(Container{.columns = {}, .rows = {}, .flow = GridAutoFlow::column},
                    {cell, cell, cell})
              .text() == "0+1,0+1 1+1,0+1 2+1,0+1 3x1");
    const auto places = {tall, tall, cell, in_column, in_row};
    CHECK(Placement(Container{.columns = {}, .rows = {repeat(3)}, .flow = GridAutoFlow::column},
                    places)
              .text() == "0+1,0+2 1+1,1+2 2+1,0+1 1+1,0+1 2+1,2+1 3x3");
    CHECK(
        Placement(Container{.columns = {}, .rows = {repeat(3)}, .flow = GridAutoFlow::column_dense},
                  places)
            .text() == "0+1,0+2 1+1,1+2 0+1,2+1 1+1,0+1 2+1,2+1 3x3");
}

TEST_CASE("the items of a grid with auto-fill get their places for the number of repeats") {
    constexpr Place cell;
    const Placement placement(
        Container{.columns = {TrackListItem(), repeat(repeat_auto_fill)}, .rows = {}},
        {Place{.column_start = line(-1)}, Place{.column_start = span(2)}, cell, cell});
    CHECK(placement.text(GridRepeats{.columns = 1}) == "2+1,0+1 0+2,1+1 2+1,1+1 0+1,2+1 3x3");
    CHECK(placement.text(GridRepeats{.columns = 3}) == "4+1,0+1 0+2,1+1 2+1,1+1 3+1,1+1 5x2");
}

TEST_CASE("auto-fit takes out the repeated tracks with no item") {
    const std::vector<TrackListItem> list = {
        TrackListItem(),
        repeat(repeat_auto_fit),
        TrackListItem(),
    };
    const Placement placement(
        Container{.columns = list, .rows = {}},
        {Place{.column_start = line(3)}, Place{.column_start = line(6), .column_end = span(2)}});
    // The first and the last column of the list stay with no item.
    CHECK(placement.text(GridRepeats{.columns = 8}) == "1+1,0+1 2+2,0+1 5x1");
    CHECK(Placement(Container{.columns = {repeat(repeat_auto_fit)}, .rows = {}}, {})
              .text(GridRepeats{.columns = 5}) == "0x0");
}

TEST_CASE("the number of repeats keeps a grid in the limit of tracks") {
    const std::vector<TrackListItem> list = {repeat(100), repeat(repeat_auto_fill)};
    CHECK(rakit::ui::max_repeats(list) == 900);
    CHECK(rakit::ui::max_repeats(std::vector<TrackListItem>{repeat(100)}) == 1);
    CHECK(Placement(Container{.columns = list, .rows = {}},
                    {Place{.column_start = line(-1)}, Place{}})
              .text(GridRepeats{.columns = 900}) == "1000+1,0+1 0+1,1+1 1001x2");
}

TEST_CASE("the tracks can end before the explicit grid when it has no size") {
    CHECK(Placement({Place{.row_start = span(2), .column_start = line(1), .row_end = line(-2)}})
              .text() == "0+1,0+2 1x2");
}

TEST_CASE("a grid with 2,000 items makes as many rows, also above the limit of line numbers") {
    const Placement placement({});
    std::vector<Node> nodes(placement.nodes().begin(), placement.nodes().end());
    std::vector<Style> styles(placement.styles().begin(), placement.styles().end());
    constexpr NodeIndex count = 2000;
    nodes.front().first_child = 1;
    for (NodeIndex index = 1; index <= count; ++index) {
        Node node = nodes.front();
        node.parent = 0;
        node.first_child = no_node;
        node.next_sibling = index < count ? index + 1 : no_node;
        nodes.push_back(node);
        styles.emplace_back().display = Display::block;
    }
    CountingAllocator counting;
    GridPlan plan{HostAllocator(counting.interface())};
    REQUIRE(plan.build(nodes, styles, nullptr).has_value());
    REQUIRE(plan.grids().size() == 1);
    CHECK(plan.tracks(plan.grids().front(), GridAxis::rows).size() == count);
    // The same document again needs no new memory.
    const std::size_t before = counting.total_allocations();
    REQUIRE(plan.build(nodes, styles, nullptr).has_value());
    CHECK(counting.total_allocations() == before);
}

TEST_CASE("a grid plan with no memory gives an error and has no grid") {
    const Placement placement({
        Place{.row_start = line(2)},
        Place{.column_start = line(2)},
        Place{.row_start = span(2)},
        Place{.row_start = line(1), .column_start = line(1)},
    });
    bool done = false;
    std::size_t limit = 0;
    for (; !done && limit < 100; ++limit) {
        CountingAllocator counting;
        counting.fail_after(limit);
        GridPlan plan{HostAllocator(counting.interface())};
        const std::expected<void, Error> built =
            plan.build(placement.nodes(), placement.styles(), nullptr);
        done = built.has_value();
        CHECK(plan.grids().size() == (done ? 1 : 0));
        CHECK((done || built.error() == Error::out_of_memory));
    }
    CHECK(done);
    CHECK(limit > 5);
}
