#include "core/style.hpp"

#include "core/color.hpp"
#include "core/color_mixes.hpp"
#include "core/css_tokenizer.hpp"
#include "core/css_units.hpp"
#include "core/easing.hpp"
#include "core/length.hpp"
#include "core/length_formulas.hpp"
#include "core/math.hpp"
#include "core/math_operations.hpp"
#include "core/source_cursor.hpp"
#include "core/track_lists.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>

namespace rakit::ui {
namespace {

struct PropertyInfo {
    std::string_view name;
    Property property;
};

constexpr std::array<PropertyInfo, property_count> properties = {
    PropertyInfo{.name = "font-size", .property = Property::font_size},
    PropertyInfo{.name = "color", .property = Property::color},
    PropertyInfo{.name = "font-family", .property = Property::font_family},
    PropertyInfo{.name = "font-weight", .property = Property::font_weight},
    PropertyInfo{.name = "font-style", .property = Property::font_style},
    PropertyInfo{.name = "line-height", .property = Property::line_height},
    PropertyInfo{.name = "letter-spacing", .property = Property::letter_spacing},
    PropertyInfo{.name = "text-align", .property = Property::text_align},
    PropertyInfo{.name = "white-space", .property = Property::white_space},
    PropertyInfo{.name = "text-overflow", .property = Property::text_overflow},
    PropertyInfo{.name = "text-shadow", .property = Property::text_shadow},
    PropertyInfo{.name = "pointer-events", .property = Property::pointer_events},
    PropertyInfo{.name = "overflow-x", .property = Property::overflow_x},
    PropertyInfo{.name = "overflow-y", .property = Property::overflow_y},
    PropertyInfo{.name = "display", .property = Property::display},
    PropertyInfo{.name = "box-sizing", .property = Property::box_sizing},
    PropertyInfo{.name = "width", .property = Property::width},
    PropertyInfo{.name = "height", .property = Property::height},
    PropertyInfo{.name = "min-width", .property = Property::min_width},
    PropertyInfo{.name = "min-height", .property = Property::min_height},
    PropertyInfo{.name = "max-width", .property = Property::max_width},
    PropertyInfo{.name = "max-height", .property = Property::max_height},
    PropertyInfo{.name = "aspect-ratio", .property = Property::aspect_ratio},
    PropertyInfo{.name = "margin-top", .property = Property::margin_top},
    PropertyInfo{.name = "margin-right", .property = Property::margin_right},
    PropertyInfo{.name = "margin-bottom", .property = Property::margin_bottom},
    PropertyInfo{.name = "margin-left", .property = Property::margin_left},
    PropertyInfo{.name = "padding-top", .property = Property::padding_top},
    PropertyInfo{.name = "padding-right", .property = Property::padding_right},
    PropertyInfo{.name = "padding-bottom", .property = Property::padding_bottom},
    PropertyInfo{.name = "padding-left", .property = Property::padding_left},
    PropertyInfo{.name = "border-top-width", .property = Property::border_top_width},
    PropertyInfo{.name = "border-right-width", .property = Property::border_right_width},
    PropertyInfo{.name = "border-bottom-width", .property = Property::border_bottom_width},
    PropertyInfo{.name = "border-left-width", .property = Property::border_left_width},
    PropertyInfo{.name = "border-top-style", .property = Property::border_top_style},
    PropertyInfo{.name = "border-right-style", .property = Property::border_right_style},
    PropertyInfo{.name = "border-bottom-style", .property = Property::border_bottom_style},
    PropertyInfo{.name = "border-left-style", .property = Property::border_left_style},
    PropertyInfo{.name = "border-top-color", .property = Property::border_top_color},
    PropertyInfo{.name = "border-right-color", .property = Property::border_right_color},
    PropertyInfo{.name = "border-bottom-color", .property = Property::border_bottom_color},
    PropertyInfo{.name = "border-left-color", .property = Property::border_left_color},
    PropertyInfo{.name = "flex-direction", .property = Property::flex_direction},
    PropertyInfo{.name = "flex-wrap", .property = Property::flex_wrap},
    PropertyInfo{.name = "flex-grow", .property = Property::flex_grow},
    PropertyInfo{.name = "flex-shrink", .property = Property::flex_shrink},
    PropertyInfo{.name = "flex-basis", .property = Property::flex_basis},
    PropertyInfo{.name = "row-gap", .property = Property::row_gap},
    PropertyInfo{.name = "column-gap", .property = Property::column_gap},
    PropertyInfo{.name = "justify-content", .property = Property::justify_content},
    PropertyInfo{.name = "align-items", .property = Property::align_items},
    PropertyInfo{.name = "align-self", .property = Property::align_self},
    PropertyInfo{.name = "align-content", .property = Property::align_content},
    PropertyInfo{.name = "justify-items", .property = Property::justify_items},
    PropertyInfo{.name = "justify-self", .property = Property::justify_self},
    PropertyInfo{.name = "grid-template-columns", .property = Property::grid_template_columns},
    PropertyInfo{.name = "grid-template-rows", .property = Property::grid_template_rows},
    PropertyInfo{.name = "grid-auto-columns", .property = Property::grid_auto_columns},
    PropertyInfo{.name = "grid-auto-rows", .property = Property::grid_auto_rows},
    PropertyInfo{.name = "grid-auto-flow", .property = Property::grid_auto_flow},
    PropertyInfo{.name = "grid-row-start", .property = Property::grid_row_start},
    PropertyInfo{.name = "grid-row-end", .property = Property::grid_row_end},
    PropertyInfo{.name = "grid-column-start", .property = Property::grid_column_start},
    PropertyInfo{.name = "grid-column-end", .property = Property::grid_column_end},
    PropertyInfo{.name = "position", .property = Property::position},
    PropertyInfo{.name = "top", .property = Property::top},
    PropertyInfo{.name = "right", .property = Property::right},
    PropertyInfo{.name = "bottom", .property = Property::bottom},
    PropertyInfo{.name = "left", .property = Property::left},
    PropertyInfo{.name = "z-index", .property = Property::z_index},
    PropertyInfo{.name = "background-color", .property = Property::background_color},
    PropertyInfo{.name = "accent-color", .property = Property::accent_color},
    PropertyInfo{.name = "-rk-nav-up", .property = Property::rk_nav_up},
    PropertyInfo{.name = "-rk-nav-down", .property = Property::rk_nav_down},
    PropertyInfo{.name = "-rk-nav-left", .property = Property::rk_nav_left},
    PropertyInfo{.name = "-rk-nav-right", .property = Property::rk_nav_right},
    PropertyInfo{.name = "border-top-left-radius", .property = Property::border_top_left_radius},
    PropertyInfo{.name = "border-top-right-radius", .property = Property::border_top_right_radius},
    PropertyInfo{
        .name = "border-bottom-right-radius",
        .property = Property::border_bottom_right_radius,
    },
    PropertyInfo{
        .name = "border-bottom-left-radius",
        .property = Property::border_bottom_left_radius,
    },
    PropertyInfo{.name = "box-shadow", .property = Property::box_shadow},
    PropertyInfo{.name = "background-image", .property = Property::background_image},
    PropertyInfo{.name = "opacity", .property = Property::opacity},
    PropertyInfo{.name = "transform", .property = Property::transform},
    PropertyInfo{.name = "transform-origin", .property = Property::transform_origin},
    PropertyInfo{.name = "background-size", .property = Property::background_size},
    PropertyInfo{.name = "background-position", .property = Property::background_position},
    PropertyInfo{.name = "background-repeat", .property = Property::background_repeat},
    PropertyInfo{.name = "-rk-nine-slice", .property = Property::rk_nine_slice},
    PropertyInfo{.name = "-rk-sound-hover", .property = Property::rk_sound_hover},
    PropertyInfo{.name = "-rk-sound-focus", .property = Property::rk_sound_focus},
    PropertyInfo{.name = "-rk-sound-press", .property = Property::rk_sound_press},
    PropertyInfo{.name = "-rk-sound-click", .property = Property::rk_sound_click},
    PropertyInfo{.name = "-rk-sound-back", .property = Property::rk_sound_back},
    PropertyInfo{.name = "-rk-sound-input", .property = Property::rk_sound_input},
    PropertyInfo{.name = "transition-property", .property = Property::transition_property},
    PropertyInfo{.name = "transition-duration", .property = Property::transition_duration},
    PropertyInfo{
        .name = "transition-timing-function",
        .property = Property::transition_timing_function,
    },
    PropertyInfo{.name = "transition-delay", .property = Property::transition_delay},
    PropertyInfo{.name = "animation-name", .property = Property::animation_name},
    PropertyInfo{.name = "animation-duration", .property = Property::animation_duration},
    PropertyInfo{
        .name = "animation-timing-function",
        .property = Property::animation_timing_function,
    },
    PropertyInfo{.name = "animation-delay", .property = Property::animation_delay},
    PropertyInfo{
        .name = "animation-iteration-count",
        .property = Property::animation_iteration_count,
    },
    PropertyInfo{.name = "animation-direction", .property = Property::animation_direction},
    PropertyInfo{.name = "animation-fill-mode", .property = Property::animation_fill_mode},
    PropertyInfo{.name = "animation-play-state", .property = Property::animation_play_state},
    PropertyInfo{.name = "margin", .property = Property::margin},
    PropertyInfo{.name = "padding", .property = Property::padding},
    PropertyInfo{.name = "border", .property = Property::border},
    PropertyInfo{.name = "border-top", .property = Property::border_top},
    PropertyInfo{.name = "border-right", .property = Property::border_right},
    PropertyInfo{.name = "border-bottom", .property = Property::border_bottom},
    PropertyInfo{.name = "border-left", .property = Property::border_left},
    PropertyInfo{.name = "border-width", .property = Property::border_width},
    PropertyInfo{.name = "border-style", .property = Property::border_style},
    PropertyInfo{.name = "border-color", .property = Property::border_color},
    PropertyInfo{.name = "flex", .property = Property::flex},
    PropertyInfo{.name = "flex-flow", .property = Property::flex_flow},
    PropertyInfo{.name = "gap", .property = Property::gap},
    PropertyInfo{.name = "font", .property = Property::font},
    PropertyInfo{.name = "overflow", .property = Property::overflow},
    PropertyInfo{.name = "border-radius", .property = Property::border_radius},
    PropertyInfo{.name = "transition", .property = Property::transition},
    PropertyInfo{.name = "animation", .property = Property::animation},
    PropertyInfo{.name = "inset", .property = Property::inset},
    PropertyInfo{.name = "grid-template", .property = Property::grid_template},
    PropertyInfo{.name = "grid-row", .property = Property::grid_row},
    PropertyInfo{.name = "grid-column", .property = Property::grid_column},
    PropertyInfo{.name = "grid-area", .property = Property::grid_area},
    PropertyInfo{.name = "background", .property = Property::background},
    PropertyInfo{.name = "place-items", .property = Property::place_items},
    PropertyInfo{.name = "place-self", .property = Property::place_self},
    PropertyInfo{.name = "place-content", .property = Property::place_content},
    PropertyInfo{.name = "margin-inline", .property = Property::margin_inline},
    PropertyInfo{.name = "margin-block", .property = Property::margin_block},
    PropertyInfo{.name = "padding-inline", .property = Property::padding_inline},
    PropertyInfo{.name = "padding-block", .property = Property::padding_block},
    PropertyInfo{.name = "inset-inline", .property = Property::inset_inline},
    PropertyInfo{.name = "inset-block", .property = Property::inset_block},
    PropertyInfo{.name = "border-inline-width", .property = Property::border_inline_width},
    PropertyInfo{.name = "border-block-width", .property = Property::border_block_width},
    PropertyInfo{.name = "border-inline-style", .property = Property::border_inline_style},
    PropertyInfo{.name = "border-block-style", .property = Property::border_block_style},
    PropertyInfo{.name = "border-inline-color", .property = Property::border_inline_color},
    PropertyInfo{.name = "border-block-color", .property = Property::border_block_color},
    PropertyInfo{.name = "border-inline", .property = Property::border_inline},
    PropertyInfo{.name = "border-block", .property = Property::border_block},
    PropertyInfo{.name = "inline-size", .property = Property::inline_size},
    PropertyInfo{.name = "min-inline-size", .property = Property::min_inline_size},
    PropertyInfo{.name = "max-inline-size", .property = Property::max_inline_size},
    PropertyInfo{.name = "block-size", .property = Property::block_size},
    PropertyInfo{.name = "min-block-size", .property = Property::min_block_size},
    PropertyInfo{.name = "max-block-size", .property = Property::max_block_size},
    PropertyInfo{.name = "margin-block-start", .property = Property::margin_block_start},
    PropertyInfo{.name = "margin-block-end", .property = Property::margin_block_end},
    PropertyInfo{.name = "margin-inline-start", .property = Property::margin_inline_start},
    PropertyInfo{.name = "margin-inline-end", .property = Property::margin_inline_end},
    PropertyInfo{.name = "padding-block-start", .property = Property::padding_block_start},
    PropertyInfo{.name = "padding-block-end", .property = Property::padding_block_end},
    PropertyInfo{.name = "padding-inline-start", .property = Property::padding_inline_start},
    PropertyInfo{.name = "padding-inline-end", .property = Property::padding_inline_end},
    PropertyInfo{.name = "inset-block-start", .property = Property::inset_block_start},
    PropertyInfo{.name = "inset-block-end", .property = Property::inset_block_end},
    PropertyInfo{.name = "inset-inline-start", .property = Property::inset_inline_start},
    PropertyInfo{.name = "inset-inline-end", .property = Property::inset_inline_end},
    PropertyInfo{.name = "border-block-start", .property = Property::border_block_start},
    PropertyInfo{.name = "border-block-end", .property = Property::border_block_end},
    PropertyInfo{.name = "border-inline-start", .property = Property::border_inline_start},
    PropertyInfo{.name = "border-inline-end", .property = Property::border_inline_end},
    PropertyInfo{
        .name = "border-block-start-width",
        .property = Property::border_block_start_width,
    },
    PropertyInfo{.name = "border-block-end-width", .property = Property::border_block_end_width},
    PropertyInfo{
        .name = "border-inline-start-width",
        .property = Property::border_inline_start_width,
    },
    PropertyInfo{.name = "border-inline-end-width", .property = Property::border_inline_end_width},
    PropertyInfo{
        .name = "border-block-start-style",
        .property = Property::border_block_start_style,
    },
    PropertyInfo{.name = "border-block-end-style", .property = Property::border_block_end_style},
    PropertyInfo{
        .name = "border-inline-start-style",
        .property = Property::border_inline_start_style,
    },
    PropertyInfo{.name = "border-inline-end-style", .property = Property::border_inline_end_style},
    PropertyInfo{
        .name = "border-block-start-color",
        .property = Property::border_block_start_color,
    },
    PropertyInfo{.name = "border-block-end-color", .property = Property::border_block_end_color},
    PropertyInfo{
        .name = "border-inline-start-color",
        .property = Property::border_inline_start_color,
    },
    PropertyInfo{.name = "border-inline-end-color", .property = Property::border_inline_end_color},
    PropertyInfo{
        .name = "border-start-start-radius",
        .property = Property::border_start_start_radius,
    },
    PropertyInfo{.name = "border-start-end-radius", .property = Property::border_start_end_radius},
    PropertyInfo{.name = "border-end-start-radius", .property = Property::border_end_start_radius},
    PropertyInfo{.name = "border-end-end-radius", .property = Property::border_end_end_radius},
    PropertyInfo{.name = "grid-gap", .property = Property::grid_gap},
    PropertyInfo{.name = "grid-row-gap", .property = Property::grid_row_gap},
    PropertyInfo{.name = "grid-column-gap", .property = Property::grid_column_gap},
};

// The property of each logical name from first_logical_name, for text from
// left to right, and of each old name.
constexpr std::array<Property, property_count - static_cast<std::size_t>(first_logical_name)>
    physical_properties = {
        Property::width,
        Property::min_width,
        Property::max_width,
        Property::height,
        Property::min_height,
        Property::max_height,
        Property::margin_top,
        Property::margin_bottom,
        Property::margin_left,
        Property::margin_right,
        Property::padding_top,
        Property::padding_bottom,
        Property::padding_left,
        Property::padding_right,
        Property::top,
        Property::bottom,
        Property::left,
        Property::right,
        Property::border_top,
        Property::border_bottom,
        Property::border_left,
        Property::border_right,
        Property::border_top_width,
        Property::border_bottom_width,
        Property::border_left_width,
        Property::border_right_width,
        Property::border_top_style,
        Property::border_bottom_style,
        Property::border_left_style,
        Property::border_right_style,
        Property::border_top_color,
        Property::border_bottom_color,
        Property::border_left_color,
        Property::border_right_color,
        Property::border_top_left_radius,
        Property::border_top_right_radius,
        Property::border_bottom_left_radius,
        Property::border_bottom_right_radius,
        Property::gap,
        Property::row_gap,
        Property::column_gap,
};

// The longhand properties in enum order, so that a longhand can give a span
// of one item.
constexpr std::array<Property, longhand_count> all_longhands = [] {
    std::array<Property, longhand_count> list{};
    for (std::size_t index = 0; index < longhand_count; ++index) {
        list.at(index) = static_cast<Property>(index);
    }
    return list;
}();

constexpr std::array<Property, side_count> margin_longhands = {
    Property::margin_top,
    Property::margin_right,
    Property::margin_bottom,
    Property::margin_left,
};
constexpr std::array<Property, side_count> inset_longhands = {
    Property::top,
    Property::right,
    Property::bottom,
    Property::left,
};
constexpr std::array<Property, side_count> padding_longhands = {
    Property::padding_top,
    Property::padding_right,
    Property::padding_bottom,
    Property::padding_left,
};
constexpr std::array<Property, side_count> border_width_longhands = {
    Property::border_top_width,
    Property::border_right_width,
    Property::border_bottom_width,
    Property::border_left_width,
};
constexpr std::array<Property, side_count> border_style_longhands = {
    Property::border_top_style,
    Property::border_right_style,
    Property::border_bottom_style,
    Property::border_left_style,
};
constexpr std::array<Property, side_count> border_color_longhands = {
    Property::border_top_color,
    Property::border_right_color,
    Property::border_bottom_color,
    Property::border_left_color,
};
constexpr std::array<Property, side_count * 3> border_longhands = {
    Property::border_top_width,    Property::border_right_width,  Property::border_bottom_width,
    Property::border_left_width,   Property::border_top_style,    Property::border_right_style,
    Property::border_bottom_style, Property::border_left_style,   Property::border_top_color,
    Property::border_right_color,  Property::border_bottom_color, Property::border_left_color,
};
constexpr std::array<std::array<Property, 3>, side_count> border_side_longhands = {
    std::array<Property, 3>{
        Property::border_top_width,
        Property::border_top_style,
        Property::border_top_color,
    },
    std::array<Property, 3>{
        Property::border_right_width,
        Property::border_right_style,
        Property::border_right_color,
    },
    std::array<Property, 3>{
        Property::border_bottom_width,
        Property::border_bottom_style,
        Property::border_bottom_color,
    },
    std::array<Property, 3>{
        Property::border_left_width,
        Property::border_left_style,
        Property::border_left_color,
    },
};
constexpr std::array<Property, 3> flex_longhands = {
    Property::flex_grow,
    Property::flex_shrink,
    Property::flex_basis,
};
constexpr std::array<Property, 2> flex_flow_longhands = {
    Property::flex_direction,
    Property::flex_wrap,
};
constexpr std::array<Property, 2> gap_longhands = {Property::row_gap, Property::column_gap};
constexpr std::array<Property, 2> grid_template_longhands = {
    Property::grid_template_rows,
    Property::grid_template_columns,
};
constexpr std::array<Property, 2> grid_row_longhands = {
    Property::grid_row_start,
    Property::grid_row_end,
};
constexpr std::array<Property, 2> grid_column_longhands = {
    Property::grid_column_start,
    Property::grid_column_end,
};
constexpr std::array<Property, 4> grid_area_longhands = {
    Property::grid_row_start,
    Property::grid_column_start,
    Property::grid_row_end,
    Property::grid_column_end,
};
constexpr std::array<Property, 5> background_longhands = {
    Property::background_color,    Property::background_image,  Property::background_size,
    Property::background_position, Property::background_repeat,
};
constexpr std::array<Property, 2> place_items_longhands = {
    Property::align_items,
    Property::justify_items,
};
constexpr std::array<Property, 2> place_self_longhands = {
    Property::align_self,
    Property::justify_self,
};
constexpr std::array<Property, 2> place_content_longhands = {
    Property::align_content,
    Property::justify_content,
};
constexpr std::array<Property, 5> font_longhands = {
    Property::font_style,  Property::font_weight, Property::font_size,
    Property::line_height, Property::font_family,
};
constexpr std::array<Property, 2> overflow_longhands = {Property::overflow_x, Property::overflow_y};
constexpr std::array<Property, transition_longhand_count> transition_longhands = {
    Property::transition_property,
    Property::transition_duration,
    Property::transition_timing_function,
    Property::transition_delay,
};
constexpr std::array<Property, animation_longhand_count> animation_longhands = {
    Property::animation_name,
    Property::animation_duration,
    Property::animation_timing_function,
    Property::animation_delay,
    Property::animation_iteration_count,
    Property::animation_direction,
    Property::animation_fill_mode,
    Property::animation_play_state,
};
constexpr std::array<Property, corner_count> radius_longhands = {
    Property::border_top_left_radius,
    Property::border_top_right_radius,
    Property::border_bottom_right_radius,
    Property::border_bottom_left_radius,
};
// The start and the end of two logical sides.
constexpr std::array<Property, 2> margin_inline_longhands = {
    Property::margin_left,
    Property::margin_right,
};
constexpr std::array<Property, 2> margin_block_longhands = {
    Property::margin_top,
    Property::margin_bottom,
};
constexpr std::array<Property, 2> padding_inline_longhands = {
    Property::padding_left,
    Property::padding_right,
};
constexpr std::array<Property, 2> padding_block_longhands = {
    Property::padding_top,
    Property::padding_bottom,
};
constexpr std::array<Property, 2> inset_inline_longhands = {Property::left, Property::right};
constexpr std::array<Property, 2> inset_block_longhands = {Property::top, Property::bottom};
constexpr std::array<Property, 2> border_inline_width_longhands = {
    Property::border_left_width,
    Property::border_right_width,
};
constexpr std::array<Property, 2> border_block_width_longhands = {
    Property::border_top_width,
    Property::border_bottom_width,
};
constexpr std::array<Property, 2> border_inline_style_longhands = {
    Property::border_left_style,
    Property::border_right_style,
};
constexpr std::array<Property, 2> border_block_style_longhands = {
    Property::border_top_style,
    Property::border_bottom_style,
};
constexpr std::array<Property, 2> border_inline_color_longhands = {
    Property::border_left_color,
    Property::border_right_color,
};
constexpr std::array<Property, 2> border_block_color_longhands = {
    Property::border_top_color,
    Property::border_bottom_color,
};
constexpr std::array<Property, 6> border_inline_longhands = {
    Property::border_left_width,  Property::border_left_style,  Property::border_left_color,
    Property::border_right_width, Property::border_right_style, Property::border_right_color,
};
constexpr std::array<Property, 6> border_block_longhands = {
    Property::border_top_width,    Property::border_top_style,    Property::border_top_color,
    Property::border_bottom_width, Property::border_bottom_style, Property::border_bottom_color,
};

std::size_t offset_from(Property property, Property first) noexcept {
    return static_cast<std::size_t>(property) - static_cast<std::size_t>(first);
}

// The parts of a value, split at white space. A function or a block is one
// part.
class Components {
  public:
    static constexpr std::size_t capacity = 8;

    // Gives false when the value has more than `capacity` parts.
    bool split(std::span<const Token> value) noexcept {
        std::size_t index = 0;
        while (index < value.size()) {
            if (value[index].type == TokenType::whitespace) {
                ++index;
                continue;
            }
            if (count_ == capacity) {
                return false;
            }
            const std::size_t end =
                opens_block(value[index].type) ? block_end(value, index) : index + 1;
            parts_.at(count_++) = value.subspan(index, end - index);
            index = end;
        }
        return true;
    }

    [[nodiscard]] std::size_t size() const noexcept { return count_; }
    [[nodiscard]] std::span<const Token> operator[](std::size_t index) const noexcept {
        return parts_.at(index);
    }
    // The token of a part with one token, or null.
    [[nodiscard]] const Token* single(std::size_t index) const noexcept {
        return parts_.at(index).size() == 1 ? parts_.at(index).data() : nullptr;
    }

    // Adds one part. The value must have less than `capacity` parts.
    void add(std::span<const Token> part) noexcept { parts_.at(count_++) = part; }

    // Only the `count` parts from `first`.
    [[nodiscard]] Components only(std::size_t first, std::size_t count = 1) const noexcept {
        Components result;
        for (std::size_t index = 0; index < count; ++index) {
            result.parts_.at(index) = parts_.at(first + index);
        }
        result.count_ = count;
        return result;
    }

  private:
    std::array<std::span<const Token>, capacity> parts_{};
    std::size_t count_ = 0;
};

using LengthResult = std::expected<Length, ValueResult>;

struct LengthRules {
    bool allow_negative;
    bool allow_percent;
};

// The nearest value from -max_length to max_length (CSS Values 4, sections
// 5.1 and 10.12): style sheets use a very large length for "as much as
// possible", such as the radius of a round button.
float limited(double value) noexcept {
    constexpr auto limit = static_cast<double>(max_length);
    return static_cast<float>(std::clamp(value, -limit, limit));
}

// The number of `token` for a value of 0 or more. A negative number is not
// valid, but the result of a math function goes to 0.
std::expected<double, ValueResult> non_negative_number(const Token& token) noexcept {
    if (token.number >= 0.0) {
        return token.number;
    }
    if (!token.computed) {
        return std::unexpected(ValueResult::invalid);
    }
    return 0.0;
}

// True for a 0 with no unit that the author wrote, which can be a length or
// an angle.
bool is_plain_zero(const Token& token) noexcept {
    return token.type == TokenType::number && token.number == 0.0 && !token.computed;
}

// The number of a dimension in px, degrees or seconds. Gives
// ValueResult::invalid when the unit is not of the kind `kind`.
std::expected<double, ValueResult> dimension_value(const Token& token, UnitKind kind,
                                                   const ValueContext& context) noexcept {
    const CssUnit unit =
        token.type == TokenType::dimension ? find_unit(token.value, context) : CssUnit();
    if (unit.kind != kind) {
        return std::unexpected(ValueResult::invalid);
    }
    return token.number * unit.factor;
}

// A length such as "10px", "1.5em" or "0", or a percentage such as "50%".
LengthResult parse_length(const Token& token, const ValueContext& context,
                          LengthRules rules) noexcept {
    if (is_plain_zero(token)) {
        return pixels(0.0F);
    }
    if (token.type == TokenType::math_length && rules.allow_percent) {
        // It can be negative. The layout and the paint then use 0 where a
        // negative value is not allowed.
        return context.math_lengths[static_cast<std::size_t>(token.number)];
    }
    const bool percent = token.type == TokenType::percentage && rules.allow_percent;
    std::expected<double, ValueResult> number = token.number;
    if (!percent) {
        number = dimension_value(token, UnitKind::length, context);
    }
    if (!number || (!rules.allow_negative && token.number < 0.0 && !token.computed)) {
        return std::unexpected(ValueResult::invalid);
    }
    return Length{
        .value = limited(rules.allow_negative ? *number : std::max(*number, 0.0)),
        .type = percent ? LengthType::percent : LengthType::pixels,
    };
}

// A length or percentage of 0 or more, or the keyword `word`, which gives
// `type`.
LengthResult parse_length_or(const Token& token, std::string_view word, LengthType type,
                             const ValueContext& context) noexcept {
    if (is_ident(token, word)) {
        return keyword_length(type);
    }
    return parse_length(token, context,
                        LengthRules{.allow_negative = false, .allow_percent = true});
}

// A width, a height or one of their limits: a length or percentage of 0 or
// more, a size of the content, or the keyword `word`, which gives `type`.
LengthResult parse_size(const Token& token, std::string_view word, LengthType type,
                        const ValueContext& context) noexcept {
    constexpr std::array<std::pair<std::string_view, LengthType>, 6> content_sizes = {
        std::pair<std::string_view, LengthType>{"min-content", LengthType::min_content},
        {"max-content", LengthType::max_content},
        {"fit-content", LengthType::fit_content},
        // The older names, which Chrome reads too.
        {"-webkit-min-content", LengthType::min_content},
        {"-webkit-max-content", LengthType::max_content},
        {"-webkit-fit-content", LengthType::fit_content},
    };
    for (const auto& [name, size] : content_sizes) {
        if (is_ident(token, name)) {
            return keyword_length(size);
        }
    }
    return parse_length_or(token, word, type, context);
}

LengthResult parse_margin(const Token& token, const ValueContext& context) noexcept {
    if (is_ident(token, "auto")) {
        return keyword_length(LengthType::auto_value);
    }
    return parse_length(token, context, LengthRules{.allow_negative = true, .allow_percent = true});
}

LengthResult parse_padding(const Token& token, const ValueContext& context) noexcept {
    return parse_length(token, context,
                        LengthRules{.allow_negative = false, .allow_percent = true});
}

LengthResult parse_gap(const Token& token, const ValueContext& context) noexcept {
    return parse_length_or(token, "normal", LengthType::normal, context);
}

LengthResult parse_flex_basis(const Token& token, const ValueContext& context) noexcept {
    if (is_ident(token, "content")) {
        return keyword_length(LengthType::content);
    }
    return parse_length_or(token, "auto", LengthType::auto_value, context);
}

// A radius of a corner: a length or percentage of 0 or more.
LengthResult parse_radius(const Token& token, const ValueContext& context) noexcept {
    return parse_length(token, context,
                        LengthRules{.allow_negative = false, .allow_percent = true});
}

// A border width: thin, medium, thick, or a length of 0 or more.
std::expected<float, ValueResult> parse_line_width(const Token& token,
                                                   const ValueContext& context) noexcept {
    constexpr float thin = 1.0F;
    constexpr float medium = 3.0F;
    constexpr float thick = 5.0F;
    if (is_ident(token, "thin")) {
        return thin;
    }
    if (is_ident(token, "medium")) {
        return medium;
    }
    if (is_ident(token, "thick")) {
        return thick;
    }
    const LengthResult length =
        parse_length(token, context, LengthRules{.allow_negative = false, .allow_percent = false});
    if (!length) {
        return std::unexpected(length.error());
    }
    return snap_border_width(length->value, context.viewport.pixel_ratio);
}

// The font size of a keyword such as small, in px, or 0 for another word
// (CSS Fonts 4, section 2.5).
float font_size_keyword(const Token& token) noexcept {
    struct Keyword {
        std::string_view name;
        float pixels;
    };
    constexpr std::array<Keyword, 8> keywords = {
        Keyword{.name = "xx-small", .pixels = 9.0F},  Keyword{.name = "x-small", .pixels = 10.0F},
        Keyword{.name = "small", .pixels = 13.0F},    Keyword{.name = "medium", .pixels = 16.0F},
        Keyword{.name = "large", .pixels = 18.0F},    Keyword{.name = "x-large", .pixels = 24.0F},
        Keyword{.name = "xx-large", .pixels = 32.0F}, Keyword{.name = "xxx-large", .pixels = 48.0F},
    };
    for (const Keyword& keyword : keywords) {
        if (is_ident(token, keyword.name)) {
            return keyword.pixels;
        }
    }
    return 0.0F;
}

// The nearest integer. A value in the middle goes up, as in Chrome.
double rounded_up_at_half(double value) noexcept {
    constexpr double half = 0.5;
    const std::array<double, 2> arguments = {value + half, 1.0};
    return apply_math(MathFunction::round_down, arguments);
}

// The px of a length of 0 or more whose percentage is a part of the font
// size.
float length_of_font_size(const Length& length, const ValueContext& context) noexcept {
    const double size =
        resolve_length(length, static_cast<double>(context.font_size), context.formulas);
    return limited(std::max(size, 0.0));
}

// The font size: em and percentages are parts of the font size of the
// parent, in `context.font_size`.
std::expected<float, ValueResult> parse_font_size(const Token& token,
                                                  const ValueContext& context) noexcept {
    // A browser uses this ratio between two sizes for smaller and larger.
    constexpr float relative_ratio = 1.2F;
    if (const float keyword = font_size_keyword(token); keyword != 0.0F) {
        return keyword;
    }
    if (is_ident(token, "smaller")) {
        return context.font_size / relative_ratio;
    }
    if (is_ident(token, "larger")) {
        return limited(static_cast<double>(context.font_size * relative_ratio));
    }
    const LengthResult length =
        parse_length(token, context, LengthRules{.allow_negative = false, .allow_percent = true});
    if (!length) {
        return std::unexpected(length.error());
    }
    return length_of_font_size(*length, context);
}

// An alpha value: a number or a percentage, clamped to the range from 0 to 1.
std::expected<float, ValueResult> parse_alpha(const Token& token) noexcept {
    constexpr double hundred = 100.0;
    double value = 0.0;
    if (token.type == TokenType::number) {
        value = token.number;
    } else if (token.type == TokenType::percentage) {
        value = token.number / hundred;
    } else {
        return std::unexpected(ValueResult::invalid);
    }
    return static_cast<float>(std::clamp(value, 0.0, 1.0));
}

// An integer. A value out of the range of int32 takes the nearest value in
// it, as in Chrome.
std::expected<std::int32_t, ValueResult> parse_integer(const Token& token) noexcept {
    // The text of an integer has only digits and a sign.
    std::string_view digits = token.text;
    if (!digits.empty() && (digits.front() == '+' || digits.front() == '-')) {
        digits.remove_prefix(1);
    }
    const bool is_integer =
        !digits.empty() && std::ranges::all_of(digits, [](char character) noexcept {
            return character >= '0' && character <= '9';
        });
    if (token.type != TokenType::number || (!token.computed && !is_integer)) {
        return std::unexpected(ValueResult::invalid);
    }
    const double number =
        std::clamp(token.number, static_cast<double>(std::numeric_limits<std::int32_t>::min()),
                   static_cast<double>(std::numeric_limits<std::int32_t>::max()));
    return static_cast<std::int32_t>(rounded_up_at_half(number));
}

// A z-index: auto, or an integer.
std::expected<void, ValueResult> parse_z_index(const Token& token, Style& style) noexcept {
    if (is_ident(token, "auto")) {
        style.z_index_auto = true;
        style.z_index = 0;
        return {};
    }
    const std::expected<std::int32_t, ValueResult> number = parse_integer(token);
    if (!number) {
        return std::unexpected(number.error());
    }
    style.z_index_auto = false;
    style.z_index = *number;
    return {};
}

std::expected<float, ValueResult> parse_factor(const Token& token) noexcept {
    if (token.type != TokenType::number) {
        return std::unexpected(ValueResult::invalid);
    }
    const std::expected<double, ValueResult> number = non_negative_number(token);
    if (!number) {
        return std::unexpected(number.error());
    }
    return limited(*number);
}

// aspect-ratio: auto || <number> [ / <number> ]? (CSS Sizing 4, section 5.1).
std::expected<AspectRatio, ValueResult> parse_aspect_ratio(const Components& parts) noexcept {
    AspectRatio result{.width = 0.0F, .height = 1.0F, .is_auto = false, .has_ratio = false};
    std::size_t index = 0;
    // Reads auto, which can be before or after the ratio.
    const auto read_auto = [&] noexcept {
        if (!result.is_auto && index < parts.size() && parts.single(index) != nullptr &&
            is_ident(*parts.single(index), "auto")) {
            result.is_auto = true;
            ++index;
        }
    };
    const auto read_number = [&] noexcept -> std::expected<float, ValueResult> {
        const Token* token = index < parts.size() ? parts.single(index) : nullptr;
        ++index;
        return token != nullptr ? parse_factor(*token) : std::unexpected(ValueResult::invalid);
    };
    const auto at_slash = [&] noexcept {
        const Token* token = index < parts.size() ? parts.single(index) : nullptr;
        return token != nullptr && token->type == TokenType::delim && token->value == "/";
    };
    read_auto();
    if (index < parts.size()) {
        const std::expected<float, ValueResult> width = read_number();
        if (!width) {
            return std::unexpected(width.error());
        }
        result.width = *width;
        if (at_slash()) {
            ++index;
            const std::expected<float, ValueResult> height = read_number();
            if (!height) {
                return std::unexpected(height.error());
            }
            result.height = *height;
        }
        result.has_ratio = true;
        read_auto();
    }
    if (index < parts.size() || (!result.is_auto && !result.has_ratio)) {
        return std::unexpected(ValueResult::invalid);
    }
    return result;
}

// Why a component is not a color, as the result of its value.
ValueResult result_of(ColorError error) noexcept {
    return error == ColorError::out_of_memory ? ValueResult::out_of_memory : ValueResult::invalid;
}

// True when the host had no memory for a color. A parser that tries other
// forms after a color must stop then: the value can be correct.
bool has_no_memory(const std::expected<ColorValue, ValueResult>& color) noexcept {
    return !color && color.error() == ValueResult::out_of_memory;
}

// A color value. `component` is one component value: one token, or a
// function and its arguments. currentcolor in a color-mix() is the color of
// the element.
std::expected<ColorValue, ValueResult> parse_color_component(std::span<const Token> component,
                                                             const ValueContext& context) noexcept {
    const std::expected<ColorValue, ColorError> color =
        parse_color(component, CurrentColor{.color = context.color, .mixes = context.color_mixes});
    if (!color) {
        return std::unexpected(result_of(color.error()));
    }
    return *color;
}

// Reads a color in which currentcolor is `current`: the color of the
// element, or of its parent for the color property itself. `mix` gets the
// number of a color-mix() with currentcolor, else 0.
std::expected<void, ValueResult> read_resolved_color(std::span<const Token> component,
                                                     Color current, const ValueContext& context,
                                                     Color& target, std::uint16_t& mix) noexcept {
    const std::expected<ColorValue, ColorError> color =
        parse_color(component, CurrentColor{.color = current, .mixes = context.color_mixes});
    if (!color) {
        return std::unexpected(result_of(color.error()));
    }
    target = color->is_current ? current : color->color;
    mix = color->mix;
    return {};
}

// The target of a -rk-nav-* property: auto (an empty id) or an id selector.
std::expected<std::string_view, ValueResult> parse_nav_target(const Token& token) noexcept {
    if (is_ident(token, "auto")) {
        return std::string_view();
    }
    if (token.type == TokenType::hash && token.hash_is_id) {
        return token.value;
    }
    return std::unexpected(ValueResult::invalid);
}

template <class T, std::size_t Count>
std::expected<T, ValueResult>
parse_keyword(const Token& token,
              const std::array<std::pair<std::string_view, T>, Count>& words) noexcept {
    for (const auto& [name, value] : words) {
        if (is_ident(token, name)) {
            return value;
        }
    }
    return std::unexpected(ValueResult::invalid);
}

constexpr std::array<std::pair<std::string_view, BorderStyle>, 10> border_style_words = {
    {
        {"none", BorderStyle::none},
        {"hidden", BorderStyle::hidden},
        {"dotted", BorderStyle::dotted},
        {"dashed", BorderStyle::dashed},
        {"solid", BorderStyle::solid},
        {"double", BorderStyle::double_line},
        {"groove", BorderStyle::groove},
        {"ridge", BorderStyle::ridge},
        {"inset", BorderStyle::inset},
        {"outset", BorderStyle::outset},
    },
};

constexpr std::array<std::pair<std::string_view, FlexDirection>, 4> flex_direction_words = {
    {
        {"row", FlexDirection::row},
        {"row-reverse", FlexDirection::row_reverse},
        {"column", FlexDirection::column},
        {"column-reverse", FlexDirection::column_reverse},
    },
};

constexpr std::array<std::pair<std::string_view, FlexWrap>, 3> flex_wrap_words = {
    {
        {"nowrap", FlexWrap::nowrap},
        {"wrap", FlexWrap::wrap},
        {"wrap-reverse", FlexWrap::wrap_reverse},
    },
};

constexpr std::array<std::pair<std::string_view, BoxSizing>, 2> box_sizing_words = {
    {
        {"content-box", BoxSizing::content_box},
        {"border-box", BoxSizing::border_box},
    },
};

constexpr std::array<std::pair<std::string_view, Alignment>, 12> justify_content_words = {
    {
        {"normal", Alignment::normal},
        {"flex-start", Alignment::flex_start},
        {"flex-end", Alignment::flex_end},
        {"center", Alignment::center},
        {"start", Alignment::start},
        {"end", Alignment::end},
        {"left", Alignment::left},
        {"right", Alignment::right},
        {"space-between", Alignment::space_between},
        {"space-around", Alignment::space_around},
        {"space-evenly", Alignment::space_evenly},
        {"stretch", Alignment::stretch},
    },
};

constexpr std::array<std::pair<std::string_view, Alignment>, 10> align_items_words = {
    {
        {"normal", Alignment::normal},
        {"stretch", Alignment::stretch},
        {"flex-start", Alignment::flex_start},
        {"flex-end", Alignment::flex_end},
        {"center", Alignment::center},
        {"start", Alignment::start},
        {"end", Alignment::end},
        {"self-start", Alignment::self_start},
        {"self-end", Alignment::self_end},
        {"baseline", Alignment::baseline},
    },
};

constexpr std::array<std::pair<std::string_view, Alignment>, 11> align_content_words = {
    {
        {"normal", Alignment::normal},
        {"stretch", Alignment::stretch},
        {"flex-start", Alignment::flex_start},
        {"flex-end", Alignment::flex_end},
        {"center", Alignment::center},
        {"start", Alignment::start},
        {"end", Alignment::end},
        {"space-between", Alignment::space_between},
        {"space-around", Alignment::space_around},
        {"space-evenly", Alignment::space_evenly},
        {"baseline", Alignment::baseline},
    },
};

constexpr std::array<std::pair<std::string_view, Alignment>, 12> justify_items_words = {
    {
        {"normal", Alignment::normal},
        {"stretch", Alignment::stretch},
        {"flex-start", Alignment::flex_start},
        {"flex-end", Alignment::flex_end},
        {"center", Alignment::center},
        {"start", Alignment::start},
        {"end", Alignment::end},
        {"self-start", Alignment::self_start},
        {"self-end", Alignment::self_end},
        {"left", Alignment::left},
        {"right", Alignment::right},
        {"baseline", Alignment::baseline},
    },
};

// The display values of CSS Display 3 that the library does not support
// yet. They give display: block with a warning.
constexpr std::array<std::string_view, 16> block_display_words = {
    "flow-root",
    "list-item",
    "contents",
    "table",
    "inline-table",
    "table-row",
    "table-cell",
    "table-column",
    "table-row-group",
    "table-column-group",
    "table-header-group",
    "table-footer-group",
    "table-caption",
    "ruby",
    "run-in",
    "flow",
};

std::expected<Display, ValueResult> parse_display(const Token& token) noexcept {
    if (is_ident(token, "block")) {
        return Display::block;
    }
    if (is_ident(token, "flex")) {
        return Display::flex;
    }
    if (is_ident(token, "none")) {
        return Display::none;
    }
    if (is_ident(token, "inline")) {
        return Display::inline_level;
    }
    if (is_ident(token, "inline-block")) {
        return Display::inline_block;
    }
    if (is_ident(token, "inline-flex")) {
        return Display::inline_flex;
    }
    if (is_ident(token, "grid")) {
        return Display::grid;
    }
    if (is_ident(token, "inline-grid")) {
        return Display::inline_grid;
    }
    if (std::ranges::any_of(block_display_words, [&](std::string_view word) noexcept {
            return is_ident(token, word);
        })) {
        return std::unexpected(ValueResult::display_as_block);
    }
    return std::unexpected(ValueResult::invalid);
}

// An alignment of one or two words: the baseline keywords can have "first"
// or "last" before them.
std::expected<Alignment, ValueResult>
parse_alignment(const Components& parts,
                std::span<const std::pair<std::string_view, Alignment>> words,
                bool allow_auto) noexcept {
    if (parts.size() == 2) {
        const Token* first = parts.single(0);
        const Token* second = parts.single(1);
        if (first == nullptr || second == nullptr || !is_ident(*second, "baseline") ||
            words.back().second != Alignment::baseline) {
            return std::unexpected(ValueResult::invalid);
        }
        if (is_ident(*first, "first")) {
            return Alignment::baseline;
        }
        if (is_ident(*first, "last")) {
            return Alignment::last_baseline;
        }
        return std::unexpected(ValueResult::invalid);
    }
    const Token* token = parts.size() == 1 ? parts.single(0) : nullptr;
    if (token == nullptr) {
        return std::unexpected(ValueResult::invalid);
    }
    if (allow_auto && is_ident(*token, "auto")) {
        return Alignment::auto_value;
    }
    for (const auto& [name, value] : words) {
        if (is_ident(*token, name)) {
            return value;
        }
    }
    return std::unexpected(ValueResult::invalid);
}

// grid-auto-flow: row or column, dense, or both in any order.
std::expected<GridAutoFlow, ValueResult> parse_grid_auto_flow(const Components& parts) noexcept {
    bool column = false;
    bool dense = false;
    bool has_axis = false;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const Token* word = parts.single(index);
        if (word == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        const bool is_column = is_ident(*word, "column");
        if (is_ident(*word, "dense") && !dense) {
            dense = true;
        } else if ((is_column || is_ident(*word, "row")) && !has_axis) {
            has_axis = true;
            column = is_column;
        } else {
            return std::unexpected(ValueResult::invalid);
        }
    }
    if (column) {
        return dense ? GridAutoFlow::column_dense : GridAutoFlow::column;
    }
    if (!dense && !has_axis) {
        return std::unexpected(ValueResult::invalid);
    }
    return dense ? GridAutoFlow::row_dense : GridAutoFlow::row;
}

constexpr std::array<std::pair<std::string_view, FontStyle>, 3> font_style_words = {
    std::pair<std::string_view, FontStyle>{"normal", FontStyle::normal},
    {"italic", FontStyle::italic},
    {"oblique", FontStyle::oblique},
};

constexpr std::array<std::pair<std::string_view, TextAlign>, 6> text_align_words = {
    std::pair<std::string_view, TextAlign>{"start", TextAlign::start},
    {"end", TextAlign::end},
    {"left", TextAlign::left},
    {"right", TextAlign::right},
    {"center", TextAlign::center},
    {"justify", TextAlign::justify},
};

constexpr std::array<std::pair<std::string_view, WhiteSpace>, 5> white_space_words = {
    std::pair<std::string_view, WhiteSpace>{"normal", WhiteSpace::normal},
    {"nowrap", WhiteSpace::nowrap},
    {"pre", WhiteSpace::pre},
    {"pre-wrap", WhiteSpace::pre_wrap},
    {"pre-line", WhiteSpace::pre_line},
};

constexpr std::array<std::pair<std::string_view, TextOverflow>, 2> text_overflow_words = {
    std::pair<std::string_view, TextOverflow>{"clip", TextOverflow::clip},
    {"ellipsis", TextOverflow::ellipsis},
};

constexpr std::array<std::pair<std::string_view, PointerEvents>, 2> pointer_events_words = {
    std::pair<std::string_view, PointerEvents>{"auto", PointerEvents::auto_value},
    {"none", PointerEvents::none},
};

constexpr std::array<std::pair<std::string_view, Overflow>, 5> overflow_words = {
    std::pair<std::string_view, Overflow>{"visible", Overflow::visible},
    {"hidden", Overflow::hidden},
    {"clip", Overflow::clip},
    {"scroll", Overflow::scroll},
    {"auto", Overflow::auto_value},
};

constexpr std::array<std::pair<std::string_view, Positioning>, 3> positioning_words = {
    std::pair<std::string_view, Positioning>{"static", Positioning::static_value},
    {"relative", Positioning::relative},
    {"absolute", Positioning::absolute},
};

// A font weight: normal, bold, bolder, lighter, or a number from 1 to 1000.
// bolder and lighter change the weight of the parent (CSS Fonts 4, section
// 2.2).
std::expected<float, ValueResult> parse_font_weight(const Token& token,
                                                    const ValueContext& context) noexcept {
    const float parent = context.parent_font_weight;
    if (is_ident(token, "normal")) {
        return normal_font_weight;
    }
    if (is_ident(token, "bold")) {
        return bold_font_weight;
    }
    if (is_ident(token, "bolder")) {
        constexpr float thin_limit = 350.0F;
        constexpr float bold_limit = 550.0F;
        constexpr float black_limit = 900.0F;
        if (parent < thin_limit) {
            return normal_font_weight;
        }
        if (parent < bold_limit) {
            return bold_font_weight;
        }
        return parent < black_limit ? black_limit : parent;
    }
    if (is_ident(token, "lighter")) {
        constexpr float thin = 100.0F;
        constexpr float bold_limit = 550.0F;
        constexpr float black_limit = 750.0F;
        if (parent < thin) {
            return parent;
        }
        if (parent < bold_limit) {
            return thin;
        }
        return parent < black_limit ? normal_font_weight : bold_font_weight;
    }
    const double weight = std::clamp(token.number, static_cast<double>(min_font_weight),
                                     static_cast<double>(max_font_weight));
    if (token.type == TokenType::number && (token.computed || token.number == weight)) {
        return static_cast<float>(weight);
    }
    return std::unexpected(ValueResult::invalid);
}

// A font style: normal, italic, or oblique with an angle that the library
// does not use.
std::expected<FontStyle, ValueResult> parse_font_style(const Components& parts) noexcept {
    const Token* first = parts.single(0);
    if (first == nullptr || parts.size() > 2) {
        return std::unexpected(ValueResult::invalid);
    }
    if (parts.size() == 2) {
        const Token* angle = parts.single(1);
        if (!is_ident(*first, "oblique") || angle == nullptr ||
            angle->type != TokenType::dimension ||
            !equals_ignoring_ascii_case(angle->value, "deg")) {
            return std::unexpected(ValueResult::invalid);
        }
        return FontStyle::oblique;
    }
    return parse_keyword(*first, font_style_words);
}

// A line height: normal, a factor of 0 or more, or a length or percentage of
// 0 or more. A percentage is a part of the font size of the element.
std::expected<LineHeight, ValueResult> parse_line_height(const Token& token,
                                                         const ValueContext& context) noexcept {
    if (is_ident(token, "normal")) {
        return LineHeight{.value = 0.0F, .type = LineHeightType::normal};
    }
    if (token.type == TokenType::number) {
        const std::expected<float, ValueResult> factor = parse_factor(token);
        if (!factor) {
            return std::unexpected(factor.error());
        }
        return LineHeight{.value = *factor, .type = LineHeightType::number};
    }
    const LengthResult length =
        parse_length(token, context, LengthRules{.allow_negative = false, .allow_percent = true});
    if (!length) {
        return std::unexpected(length.error());
    }
    return LineHeight{
        .value = length_of_font_size(*length, context),
        .type = LineHeightType::pixels,
    };
}

// A letter spacing: normal or a length, which can be negative.
LengthResult parse_letter_spacing(const Token& token, const ValueContext& context) noexcept {
    if (is_ident(token, "normal")) {
        return keyword_length(LengthType::normal);
    }
    return parse_length(token, context,
                        LengthRules{.allow_negative = true, .allow_percent = false});
}

// The tokens of a value with no white space, so that a parser of a list can
// step over them.
class TokenCursor {
  public:
    explicit TokenCursor(std::span<const Token> tokens) noexcept : tokens_(tokens) { skip(); }

    [[nodiscard]] bool done() const noexcept { return index_ >= tokens_.size(); }
    [[nodiscard]] const Token& peek() const noexcept { return tokens_[index_]; }
    const Token& next() noexcept {
        const Token& token = tokens_[index_++];
        skip();
        return token;
    }
    // The next component value: one token, or a function or block with all
    // its tokens.
    std::span<const Token> next_component() noexcept {
        const std::size_t start = index_;
        const std::size_t end =
            opens_block(tokens_[start].type) ? block_end(tokens_, start) : start + 1;
        index_ = end;
        skip();
        return tokens_.subspan(start, end - start);
    }
    // The tokens that are left, with no white space at the start.
    [[nodiscard]] std::span<const Token> rest() const noexcept { return tokens_.subspan(index_); }

  private:
    void skip() noexcept {
        while (index_ < tokens_.size() && tokens_[index_].type == TokenType::whitespace) {
            ++index_;
        }
    }

    std::span<const Token> tokens_;
    std::size_t index_ = 0;
};

// A family name with no quotes cannot be one of these words alone.
bool is_reserved_family(const Token& token) noexcept {
    return is_ident(token, "inherit") || is_ident(token, "initial") || is_ident(token, "unset") ||
           is_ident(token, "default");
}

// Reads one name of a font-family list: a string, or one or more
// identifiers. The name keeps the value of each identifier, with no
// comments and no escapes.
std::expected<FontFamily, ValueResult> read_family(TokenCursor& cursor) noexcept {
    if (cursor.done()) {
        return std::unexpected(ValueResult::invalid);
    }
    const Token& first = cursor.next();
    FontFamily family;
    family.words[0] = first.value;
    family.word_count = 1;
    family.quoted = first.type == TokenType::string;
    if (family.quoted) {
        return family;
    }
    if (first.type != TokenType::ident) {
        return std::unexpected(ValueResult::invalid);
    }
    while (!cursor.done() && cursor.peek().type == TokenType::ident) {
        if (family.word_count == family.words.size()) {
            return std::unexpected(ValueResult::invalid);
        }
        family.words.at(family.word_count++) = cursor.next().value;
    }
    if (family.word_count == 1 && is_reserved_family(first)) {
        return std::unexpected(ValueResult::invalid);
    }
    return family;
}

// A font-family list: names separated by commas.
std::expected<void, ValueResult> apply_font_family(std::span<const Token> value,
                                                   Style& style) noexcept {
    std::array<FontFamily, max_font_families> families{};
    std::size_t count = 0;
    bool too_long = false;
    TokenCursor cursor(value);
    while (true) {
        const std::expected<FontFamily, ValueResult> family = read_family(cursor);
        if (!family) {
            return std::unexpected(family.error());
        }
        if (count < families.size()) {
            families.at(count++) = *family;
        } else {
            too_long = true;
        }
        if (cursor.done()) {
            break;
        }
        if (cursor.next().type != TokenType::comma) {
            return std::unexpected(ValueResult::invalid);
        }
    }
    style.font_families = families;
    style.font_family_count = static_cast<std::uint8_t>(count);
    if (too_long) {
        return std::unexpected(ValueResult::list_too_long);
    }
    return {};
}

// Reads one shadow of a text-shadow list, up to the next comma: two or
// three lengths (x, y and a blur of 0 or more) and a color before or after
// them, or currentcolor.
std::expected<TextShadow, ValueResult> read_shadow(TokenCursor& cursor,
                                                   const ValueContext& context) noexcept {
    constexpr std::size_t max_lengths = 3;
    std::array<float, max_lengths> lengths{};
    std::size_t length_count = 0;
    bool has_color = false;
    ColorValue color{.color = Color(), .is_current = true, .mix = 0};
    while (!cursor.done() && cursor.peek().type != TokenType::comma) {
        const std::span<const Token> component = cursor.next_component();
        const Token& token = component[0];
        // A color comes before all lengths or after all of them.
        const bool color_place =
            !has_color &&
            (length_count == 0 ||
             (length_count >= 2 && (cursor.done() || cursor.peek().type == TokenType::comma)));
        const std::expected<ColorValue, ValueResult> parsed =
            parse_color_component(component, context);
        if (has_no_memory(parsed)) {
            return std::unexpected(parsed.error());
        }
        if (parsed && color_place) {
            color = *parsed;
            has_color = true;
            continue;
        }
        if (length_count == max_lengths) {
            return std::unexpected(ValueResult::invalid);
        }
        const LengthResult length =
            parse_length(token, context,
                         LengthRules{.allow_negative = length_count < 2, .allow_percent = false});
        if (!length) {
            return std::unexpected(length.error());
        }
        lengths.at(length_count++) = length->value;
    }
    if (length_count < 2) {
        return std::unexpected(ValueResult::invalid);
    }
    return TextShadow{.x = lengths[0], .y = lengths[1], .blur = lengths[2], .color = color};
}

// A text-shadow list: none, or shadows separated by commas.
std::expected<void, ValueResult> apply_text_shadow(std::span<const Token> value,
                                                   const ValueContext& context,
                                                   Style& style) noexcept {
    TokenCursor cursor(value);
    if (!cursor.done() && is_ident(cursor.peek(), "none")) {
        cursor.next();
        if (!cursor.done()) {
            return std::unexpected(ValueResult::invalid);
        }
        style.text_shadow_count = 0;
        return {};
    }
    std::array<TextShadow, max_text_shadows> shadows{};
    std::size_t count = 0;
    bool too_long = false;
    while (true) {
        const std::expected<TextShadow, ValueResult> shadow = read_shadow(cursor, context);
        if (!shadow) {
            return std::unexpected(shadow.error());
        }
        if (count < shadows.size()) {
            shadows.at(count++) = *shadow;
        } else {
            too_long = true;
        }
        if (cursor.done()) {
            break;
        }
        cursor.next();
        if (cursor.done()) {
            return std::unexpected(ValueResult::invalid);
        }
    }
    style.text_shadows = shadows;
    style.text_shadow_count = static_cast<std::uint8_t>(count);
    if (too_long) {
        return std::unexpected(ValueResult::list_too_long);
    }
    return {};
}

// Reads one shadow of a box-shadow list, up to the next comma: inset, and
// two to four lengths (x, y, a blur of 0 or more and a spread) and a color,
// each one at most once. inset and the color come before or after the
// lengths.
std::expected<BoxShadow, ValueResult> read_box_shadow(TokenCursor& cursor,
                                                      const ValueContext& context) noexcept {
    constexpr std::size_t max_lengths = 4;
    std::array<float, max_lengths> lengths{};
    std::size_t length_count = 0;
    bool lengths_done = false;
    bool has_color = false;
    BoxShadow shadow{
        .x = 0.0F,
        .y = 0.0F,
        .blur = 0.0F,
        .spread = 0.0F,
        .color = ColorValue{.color = Color(), .is_current = true, .mix = 0},
        .inset = false,
    };
    while (!cursor.done() && cursor.peek().type != TokenType::comma) {
        const std::span<const Token> component = cursor.next_component();
        const Token& token = component[0];
        if (is_ident(token, "inset") && !shadow.inset) {
            shadow.inset = true;
            lengths_done = length_count > 0;
            continue;
        }
        const std::expected<ColorValue, ValueResult> parsed =
            parse_color_component(component, context);
        if (has_no_memory(parsed)) {
            return std::unexpected(parsed.error());
        }
        if (parsed && !has_color) {
            shadow.color = *parsed;
            has_color = true;
            lengths_done = length_count > 0;
            continue;
        }
        // The lengths are next to each other.
        if (lengths_done || length_count == max_lengths) {
            return std::unexpected(ValueResult::invalid);
        }
        const LengthResult length =
            parse_length(token, context,
                         LengthRules{.allow_negative = length_count != 2, .allow_percent = false});
        if (!length) {
            return std::unexpected(length.error());
        }
        lengths.at(length_count++) = length->value;
    }
    if (length_count < 2) {
        return std::unexpected(ValueResult::invalid);
    }
    shadow.x = lengths[0];
    shadow.y = lengths[1];
    shadow.blur = lengths[2];
    shadow.spread = lengths[3];
    return shadow;
}

// A box-shadow list: none, or shadows separated by commas.
std::expected<void, ValueResult>
apply_box_shadow(std::span<const Token> value, const ValueContext& context, Style& style) noexcept {
    TokenCursor cursor(value);
    if (!cursor.done() && is_ident(cursor.peek(), "none")) {
        cursor.next();
        if (!cursor.done()) {
            return std::unexpected(ValueResult::invalid);
        }
        style.box_shadow_count = 0;
        return {};
    }
    std::array<BoxShadow, max_box_shadows> shadows{};
    std::size_t count = 0;
    bool too_long = false;
    while (true) {
        const std::expected<BoxShadow, ValueResult> shadow = read_box_shadow(cursor, context);
        if (!shadow) {
            return std::unexpected(shadow.error());
        }
        if (count < shadows.size()) {
            shadows.at(count++) = *shadow;
        } else {
            too_long = true;
        }
        if (cursor.done()) {
            break;
        }
        cursor.next();
        if (cursor.done()) {
            return std::unexpected(ValueResult::invalid);
        }
    }
    style.box_shadows = shadows;
    style.box_shadow_count = static_cast<std::uint8_t>(count);
    if (too_long) {
        return std::unexpected(ValueResult::list_too_long);
    }
    return {};
}

template <class T>
std::expected<void, ValueResult> use_value(const std::expected<T, ValueResult>& parsed,
                                           T& target) noexcept {
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    target = *parsed;
    return {};
}

// The next argument of a function from `position`: the tokens up to a comma
// that is not in a block. `position` moves past the comma.
std::span<const Token> next_argument(std::span<const Token> tokens,
                                     std::size_t& position) noexcept {
    const std::size_t start = position;
    while (position < tokens.size() && tokens[position].type != TokenType::comma) {
        position = opens_block(tokens[position].type) ? block_end(tokens, position) : position + 1;
    }
    const std::span<const Token> argument = tokens.subspan(start, position - start);
    if (position < tokens.size()) {
        ++position;
    }
    return argument;
}

// The arguments of the function whose token is at `open`, with no closing
// ')'.
std::span<const Token> function_arguments(std::span<const Token> tokens,
                                          std::size_t open) noexcept {
    const std::size_t end = block_end(tokens, open);
    std::span<const Token> inside = tokens.subspan(open + 1, end - open - 1);
    if (!inside.empty() && inside.back().type == TokenType::close_paren) {
        inside = inside.first(inside.size() - 1);
    }
    return inside;
}

// An angle in degrees: deg, grad, rad or turn, or 0 with no unit.
std::expected<float, ValueResult> parse_angle(const Token& token) noexcept {
    if (is_plain_zero(token)) {
        return 0.0F;
    }
    const std::expected<double, ValueResult> degrees =
        dimension_value(token, UnitKind::angle, ValueContext());
    if (!degrees) {
        return std::unexpected(degrees.error());
    }
    return limited(*degrees);
}

// The direction of a linear gradient: an angle, or "to" and one or two sides.
std::expected<void, ValueResult> parse_linear_direction(const Components& parts,
                                                        Image& image) noexcept {
    const Token* first = parts.single(0);
    if (first == nullptr) {
        return std::unexpected(ValueResult::invalid);
    }
    image.has_direction = true;
    if (!is_ident(*first, "to")) {
        if (parts.size() != 1) {
            return std::unexpected(ValueResult::invalid);
        }
        return use_value(parse_angle(*first), image.angle);
    }
    constexpr std::array<std::pair<std::string_view, std::uint8_t>, 4> sides = {
        {
            {"top", to_top},
            {"right", to_right},
            {"bottom", to_bottom},
            {"left", to_left},
        },
    };
    constexpr unsigned vertical_sides = unsigned{to_top} | unsigned{to_bottom};
    constexpr unsigned horizontal_sides = unsigned{to_left} | unsigned{to_right};
    if (parts.size() < 2 || parts.size() > 3) {
        return std::unexpected(ValueResult::invalid);
    }
    for (std::size_t index = 1; index < parts.size(); ++index) {
        const Token* token = parts.single(index);
        const std::expected<std::uint8_t, ValueResult> side =
            token != nullptr ? parse_keyword(*token, sides) : std::unexpected(ValueResult::invalid);
        if (!side) {
            return std::unexpected(side.error());
        }
        // Two sides must be on different axes.
        const unsigned bits = *side;
        const unsigned axis = (bits & vertical_sides) != 0 ? vertical_sides : horizontal_sides;
        if ((unsigned{image.to_sides} & axis) != 0) {
            return std::unexpected(ValueResult::invalid);
        }
        image.to_sides = static_cast<std::uint8_t>(unsigned{image.to_sides} | bits);
    }
    return {};
}

// One value of a position: a keyword or a length or percentage, and the axis
// that it can be on.
struct PositionPart {
    Length length;
    // 'x', 'y', or 0 for either axis.
    char axis;
};

std::expected<PositionPart, ValueResult> parse_position_part(const Token& token,
                                                             const ValueContext& context) noexcept {
    constexpr float start = 0.0F;
    constexpr float center = 50.0F;
    constexpr float end = 100.0F;
    const auto percent = [](float value, char axis) noexcept {
        return PositionPart{
            .length = Length{.value = value, .type = LengthType::percent},
            .axis = axis,
        };
    };
    if (is_ident(token, "left")) {
        return percent(start, 'x');
    }
    if (is_ident(token, "right")) {
        return percent(end, 'x');
    }
    if (is_ident(token, "top")) {
        return percent(start, 'y');
    }
    if (is_ident(token, "bottom")) {
        return percent(end, 'y');
    }
    if (is_ident(token, "center")) {
        return percent(center, 0);
    }
    const LengthResult length =
        parse_length(token, context, LengthRules{.allow_negative = true, .allow_percent = true});
    if (!length) {
        return std::unexpected(length.error());
    }
    return PositionPart{.length = *length, .axis = 0};
}

// Reads the offset of `axis` in `position` after its side keyword: a length
// or a percentage. A formula from the right or bottom side becomes one from
// the left or top side, as in Chrome, so that a transition finds all formulas
// from the same side.
std::expected<void, ValueResult> parse_side_offset(const Token& token, const ValueContext& context,
                                                   std::size_t axis, Position& position) noexcept {
    const LengthResult read =
        parse_length(token, context, LengthRules{.allow_negative = true, .allow_percent = true});
    if (!read) {
        return std::unexpected(read.error());
    }
    Length& offset = position.offsets.at(axis);
    offset = *read;
    if (offset.type != LengthType::formula || !position.from_end.at(axis)) {
        return {};
    }
    position.from_end.at(axis) = false;
    if (context.formulas == nullptr) {
        return {};
    }
    const std::expected<std::uint16_t, FormulaFailure> number =
        context.formulas->add_from_end(LengthFormulas::Operand{
            .formula = offset.formula,
            .progress = 0.0,
            .pixels = 0.0,
            .percent = 0.0,
        });
    if (!number) {
        return std::unexpected(value_result(number.error()));
    }
    offset.formula = *number;
    return {};
}

// A position of 3 or 4 values from `parts[first]`: a side keyword of each
// axis, each one with an offset after it, or center with no offset.
std::expected<Position, ValueResult> parse_side_position(const Components& parts, std::size_t first,
                                                         const ValueContext& context) noexcept {
    constexpr float center = 50.0F;
    Position position{
        .offsets =
            {
                Length{.value = center, .type = LengthType::percent},
                Length{.value = center, .type = LengthType::percent},
            },
    };
    std::array<bool, 2> given{false, false};
    std::size_t centers = 0;
    std::size_t index = first;
    while (index < parts.size()) {
        const Token* token = parts.single(index++);
        if (token == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        if (is_ident(*token, "center")) {
            ++centers;
            continue;
        }
        const bool horizontal = is_ident(*token, "left") || is_ident(*token, "right");
        const bool vertical = is_ident(*token, "top") || is_ident(*token, "bottom");
        const std::size_t axis = vertical ? 1 : 0;
        if ((!horizontal && !vertical) || given.at(axis)) {
            return std::unexpected(ValueResult::invalid);
        }
        given.at(axis) = true;
        position.from_end.at(axis) = is_ident(*token, "right") || is_ident(*token, "bottom");
        position.offsets.at(axis) = Length{.value = 0.0F, .type = LengthType::percent};
        // An offset is a length or a percentage, not a keyword.
        const Token* next = index < parts.size() ? parts.single(index) : nullptr;
        if (next != nullptr && next->type != TokenType::ident) {
            ++index;
            if (const std::expected<void, ValueResult> offset =
                    parse_side_offset(*next, context, axis, position);
                !offset) {
                return std::unexpected(offset.error());
            }
        }
    }
    if (centers + static_cast<std::size_t>(given[0]) + static_cast<std::size_t>(given[1]) != 2) {
        return std::unexpected(ValueResult::invalid);
    }
    return position;
}

// A position of one to four values from `parts[first]`: x then y, or a
// keyword of each axis in any order, or side keywords with offsets.
std::expected<Position, ValueResult> parse_position(const Components& parts, std::size_t first,
                                                    const ValueContext& context) noexcept {
    const std::size_t count = parts.size() - first;
    if (count == 3 || count == 4) {
        return parse_side_position(parts, first, context);
    }
    if (count < 1 || count > 2) {
        return std::unexpected(ValueResult::invalid);
    }
    std::array<PositionPart, 2> values{};
    bool are_keywords = true;
    for (std::size_t index = 0; index < count; ++index) {
        const Token* token = parts.single(first + index);
        if (token == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        const std::expected<PositionPart, ValueResult> part = parse_position_part(*token, context);
        if (!part) {
            return std::unexpected(part.error());
        }
        values.at(index) = *part;
        are_keywords = are_keywords && token->type == TokenType::ident;
    }
    constexpr float center = 50.0F;
    if (count == 1) {
        const Length middle{.value = center, .type = LengthType::percent};
        return Position{
            .offsets = values[0].axis == 'y' ? std::array<Length, 2>{middle, values[0].length}
                                             : std::array<Length, 2>{values[0].length, middle},
        };
    }
    // Only two keywords can have the vertical one first.
    if (are_keywords && (values[0].axis == 'y' || values[1].axis == 'x')) {
        std::swap(values[0], values[1]);
    }
    if (values[0].axis == 'y' || values[1].axis == 'x') {
        return std::unexpected(ValueResult::invalid);
    }
    return Position{.offsets = {values[0].length, values[1].length}};
}

constexpr std::array<std::pair<std::string_view, RadialSize>, 4> radial_size_words = {
    {
        {"closest-side", RadialSize::closest_side},
        {"closest-corner", RadialSize::closest_corner},
        {"farthest-side", RadialSize::farthest_side},
        {"farthest-corner", RadialSize::farthest_corner},
    },
};

// The parts of a radial gradient before "at" that the parser has read.
struct RadialParts {
    std::size_t length_count = 0;
    bool has_size = false;
};

// Reads one part of a radial gradient before "at": a shape, a size keyword or
// a length.
std::expected<void, ValueResult> read_radial_part(const Token& token, const ValueContext& context,
                                                  RadialParts& parts, Image& image) noexcept {
    const bool circle = is_ident(token, "circle");
    if (circle || is_ident(token, "ellipse")) {
        if (image.has_shape) {
            return std::unexpected(ValueResult::invalid);
        }
        image.has_shape = true;
        image.shape = circle ? RadialShape::circle : RadialShape::ellipse;
        return {};
    }
    if (const std::expected<RadialSize, ValueResult> size = parse_keyword(token, radial_size_words);
        size) {
        if (parts.has_size || parts.length_count != 0) {
            return std::unexpected(ValueResult::invalid);
        }
        parts.has_size = true;
        image.size = *size;
        return {};
    }
    const LengthResult length =
        parse_length(token, context, LengthRules{.allow_negative = false, .allow_percent = true});
    if (!length || parts.has_size || parts.length_count == 2) {
        return std::unexpected(ValueResult::invalid);
    }
    image.radii.at(parts.length_count++) = *length;
    return {};
}

// Checks the size lengths of a radial gradient: one length is a circle, which
// cannot use a percentage; two lengths are an ellipse.
std::expected<void, ValueResult> check_radial_lengths(const RadialParts& parts,
                                                      Image& image) noexcept {
    if (parts.length_count == 0) {
        return {};
    }
    image.size = RadialSize::lengths;
    const RadialShape shape = parts.length_count == 1 ? RadialShape::circle : RadialShape::ellipse;
    if ((image.has_shape && image.shape != shape) ||
        (shape == RadialShape::circle && image.radii[0].type != LengthType::pixels)) {
        return std::unexpected(ValueResult::invalid);
    }
    image.shape = shape;
    return {};
}

// What comes before the color stops of a radial gradient: a shape, a size and
// "at" and a position, each one optional.
std::expected<void, ValueResult>
parse_radial_start(const Components& parts, const ValueContext& context, Image& image) noexcept {
    RadialParts read;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const Token* token = parts.single(index);
        if (token == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        if (is_ident(*token, "at")) {
            image.has_position = true;
            const std::expected<Position, ValueResult> position =
                parse_position(parts, index + 1, context);
            if (!position) {
                return std::unexpected(position.error());
            }
            image.position = *position;
            break;
        }
        if (const std::expected<void, ValueResult> part =
                read_radial_part(*token, context, read, image);
            !part) {
            return part;
        }
    }
    return check_radial_lengths(read, image);
}

// Adds the stops of one color stop argument: a color with zero, one or two
// positions. Sets `too_many` for stops past max_gradient_stops.
std::expected<void, ValueResult> add_color_stop(const Components& parts, const ColorValue& color,
                                                const ValueContext& context, Image& image,
                                                bool& too_many) noexcept {
    for (std::size_t index = 1; index < std::max<std::size_t>(parts.size(), 2); ++index) {
        GradientStop stop{.color = color, .position = pixels(0.0F), .has_position = false};
        if (index < parts.size()) {
            const Token* token = parts.single(index);
            if (token == nullptr) {
                return std::unexpected(ValueResult::invalid);
            }
            const LengthResult length = parse_length(
                *token, context, LengthRules{.allow_negative = true, .allow_percent = true});
            if (!length) {
                return std::unexpected(length.error());
            }
            stop.position = *length;
            stop.has_position = true;
        }
        if (image.stop_count < max_gradient_stops) {
            image.stops.at(image.stop_count++) = stop;
        } else {
            too_many = true;
        }
    }
    return {};
}

// The state of the color stop list while the parser reads it.
struct StopList {
    std::size_t color_count = 0;
    bool too_many = false;
    bool last_was_hint = true;
};

// Reads one argument of a color stop list: a color stop, or a color hint (one
// position between two color stops).
std::expected<void, ValueResult> read_stop_argument(const Components& parts,
                                                    const ValueContext& context, StopList& list,
                                                    Image& image) noexcept {
    if (parts.size() == 0 || parts.size() > 3) {
        return std::unexpected(ValueResult::invalid);
    }
    const std::expected<ColorValue, ValueResult> color = parse_color_component(parts[0], context);
    if (color) {
        list.last_was_hint = false;
        ++list.color_count;
        return add_color_stop(parts, *color, context, image, list.too_many);
    }
    if (has_no_memory(color)) {
        return std::unexpected(color.error());
    }
    const Token* first = parts.single(0);
    if (first == nullptr || parts.size() != 1 || list.last_was_hint ||
        !parse_length(*first, context,
                      LengthRules{.allow_negative = true, .allow_percent = true})) {
        return std::unexpected(ValueResult::invalid);
    }
    list.last_was_hint = true;
    const LengthResult position =
        parse_length(*first, context, LengthRules{.allow_negative = true, .allow_percent = true});
    if (image.stop_count < max_gradient_stops) {
        image.stops.at(image.stop_count++) = GradientStop{
            .color = ColorValue{.color = Color(), .is_current = false, .mix = 0},
            .position = *position,
            .has_position = true,
            .hint = true,
        };
    } else {
        list.too_many = true;
    }
    return {};
}

// The color stops of a gradient: the arguments from `position`.
std::expected<void, ValueResult> read_color_stops(std::span<const Token> arguments,
                                                  std::size_t position, const ValueContext& context,
                                                  Image& image) noexcept {
    StopList list;
    const bool trailing_comma =
        !arguments.empty() && arguments[arguments.size() - 1].type == TokenType::comma;
    while (position < arguments.size()) {
        Components parts;
        if (!parts.split(next_argument(arguments, position)) || parts.size() == 0 ||
            (position == arguments.size() && trailing_comma)) {
            return std::unexpected(ValueResult::invalid);
        }
        if (const std::expected<void, ValueResult> read =
                read_stop_argument(parts, context, list, image);
            !read) {
            return read;
        }
    }
    if (list.color_count < 2 || list.last_was_hint) {
        return std::unexpected(ValueResult::invalid);
    }
    if (list.too_many) {
        return std::unexpected(ValueResult::too_many_stops);
    }
    return {};
}

// A linear-gradient() or radial-gradient(), from the arguments of the
// function.
std::expected<void, ValueResult> parse_gradient(std::span<const Token> arguments, bool radial,
                                                const ValueContext& context,
                                                Image& image) noexcept {
    image.type = radial ? ImageType::radial_gradient : ImageType::linear_gradient;
    std::size_t position = 0;
    Components first;
    if (!first.split(next_argument(arguments, position)) || first.size() == 0) {
        return std::unexpected(ValueResult::invalid);
    }
    // The first argument is a color stop when it starts with a color.
    const std::expected<ColorValue, ValueResult> color = parse_color_component(first[0], context);
    if (has_no_memory(color)) {
        return std::unexpected(color.error());
    }
    if (color) {
        return read_color_stops(arguments, 0, context, image);
    }
    const std::expected<void, ValueResult> start =
        radial ? parse_radial_start(first, context, image) : parse_linear_direction(first, image);
    if (!start) {
        return start;
    }
    return read_color_stops(arguments, position, context, image);
}

// One image from the token at `index` of `tokens`: none, a url or a
// gradient. The result can be a warning that keeps the image.
std::expected<void, ValueResult> parse_image(std::span<const Token> tokens, std::size_t index,
                                             const ValueContext& context, Image& image) noexcept {
    const Token& token = tokens[index];
    if (is_ident(token, "none")) {
        image.type = ImageType::none;
        return {};
    }
    if (token.type == TokenType::url) {
        image.type = ImageType::url;
        image.url = token.value;
        return {};
    }
    if (token.type != TokenType::function) {
        return std::unexpected(ValueResult::invalid);
    }
    if (equals_ignoring_ascii_case(token.value, "url")) {
        TokenCursor cursor(function_arguments(tokens, index));
        if (cursor.done() || cursor.peek().type != TokenType::string) {
            return std::unexpected(ValueResult::invalid);
        }
        image.type = ImageType::url;
        image.url = cursor.next().value;
        return cursor.done() ? std::expected<void, ValueResult>()
                             : std::unexpected(ValueResult::invalid);
    }
    const bool radial = equals_ignoring_ascii_case(token.value, "radial-gradient");
    if (!radial && !equals_ignoring_ascii_case(token.value, "linear-gradient")) {
        return std::unexpected(ValueResult::invalid);
    }
    return parse_gradient(function_arguments(tokens, index), radial, context, image);
}

// A background-image value: none, a url or a gradient. Only the first image
// of a list is kept.
std::expected<void, ValueResult> apply_background_image(std::span<const Token> value,
                                                        const ValueContext& context,
                                                        Style& style) noexcept {
    std::size_t position = 0;
    const std::span<const Token> layer = next_argument(value, position);
    std::size_t index = 0;
    while (index < layer.size() && layer[index].type == TokenType::whitespace) {
        ++index;
    }
    if (index == layer.size()) {
        return std::unexpected(ValueResult::invalid);
    }
    const std::size_t end = opens_block(layer[index].type) ? block_end(layer, index) : index + 1;
    const bool rest_is_space =
        std::ranges::all_of(layer.subspan(end), [](const Token& token) noexcept {
            return token.type == TokenType::whitespace;
        });
    if (!rest_is_space) {
        return std::unexpected(ValueResult::invalid);
    }
    Image image{};
    const std::expected<void, ValueResult> parsed = parse_image(layer, index, context, image);
    if (!parsed && !keeps_value(parsed.error())) {
        return parsed;
    }
    style.background_image = image;
    if (!parsed) {
        return parsed;
    }
    if (layer.size() != value.size()) {
        return std::unexpected(ValueResult::background_layers);
    }
    return {};
}

// The arguments of a transform function, separated by commas: one or two
// tokens with no other parts.
struct FunctionArguments {
    std::array<const Token*, 2> tokens{};
    std::size_t count = 0;
};

std::expected<FunctionArguments, ValueResult>
read_function_arguments(std::span<const Token> arguments) noexcept {
    FunctionArguments result;
    std::size_t position = 0;
    while (position < arguments.size()) {
        TokenCursor cursor(next_argument(arguments, position));
        if (cursor.done() || result.count == result.tokens.size()) {
            return std::unexpected(ValueResult::invalid);
        }
        result.tokens.at(result.count++) = &cursor.next();
        if (!cursor.done()) {
            return std::unexpected(ValueResult::invalid);
        }
    }
    if (result.count == 0 || arguments[arguments.size() - 1].type == TokenType::comma) {
        return std::unexpected(ValueResult::invalid);
    }
    return result;
}

// The transform functions: the kind of each one, and the axis of its one
// argument for the X and Y forms (-1 for one or two arguments).
struct TransformName {
    std::string_view name;
    TransformKind kind;
    int axis;
};

constexpr std::array<TransformName, 7> transform_names = {
    {
        {.name = "translate", .kind = TransformKind::translate, .axis = -1},
        {.name = "translatex", .kind = TransformKind::translate, .axis = 0},
        {.name = "translatey", .kind = TransformKind::translate, .axis = 1},
        {.name = "scale", .kind = TransformKind::scale, .axis = -1},
        {.name = "scalex", .kind = TransformKind::scale, .axis = 0},
        {.name = "scaley", .kind = TransformKind::scale, .axis = 1},
        {.name = "rotate", .kind = TransformKind::rotate, .axis = -1},
    },
};

// Reads one argument of a transform function into the axis `axis` of
// `function`: a length or percentage for translate, a number for scale, an
// angle for rotate.
std::expected<void, ValueResult> read_transform_argument(const Token& token, std::size_t axis,
                                                         const ValueContext& context,
                                                         TransformFunction& function) noexcept {
    switch (function.kind) {
    case TransformKind::translate:
        return use_value(parse_length(token, context,
                                      LengthRules{.allow_negative = true, .allow_percent = true}),
                         function.offset.at(axis));
    case TransformKind::scale:
        if (token.type != TokenType::number) {
            return std::unexpected(ValueResult::invalid);
        }
        function.factor.at(axis) = limited(token.number);
        return {};
    case TransformKind::rotate:
        return use_value(parse_angle(token), function.angle);
    case TransformKind::matrix:
        // No CSS function gives a matrix in its parts.
        break;
    }
    return std::unexpected(ValueResult::invalid);
}

// One function of a transform list: translate, translateX, translateY,
// scale, scaleX, scaleY or rotate.
std::expected<TransformFunction, ValueResult>
parse_transform_function(std::span<const Token> tokens, std::size_t index,
                         const ValueContext& context) noexcept {
    const Token& token = tokens[index];
    const TransformName* found = nullptr;
    for (const TransformName& name : transform_names) {
        if (token.type == TokenType::function &&
            equals_ignoring_ascii_case(token.value, name.name)) {
            found = &name;
        }
    }
    if (found == nullptr) {
        return std::unexpected(ValueResult::invalid);
    }
    const std::expected<FunctionArguments, ValueResult> arguments =
        read_function_arguments(function_arguments(tokens, index));
    if (!arguments) {
        return std::unexpected(arguments.error());
    }
    // The X and Y forms and rotate take one argument.
    const bool one_argument = found->axis >= 0 || found->kind == TransformKind::rotate;
    if (one_argument && arguments->count != 1) {
        return std::unexpected(ValueResult::invalid);
    }
    TransformFunction function{
        .kind = found->kind,
        .offset = {pixels(0.0F), pixels(0.0F)},
        .factor = {1.0F, 1.0F},
        .angle = 0.0F,
    };
    for (std::size_t number = 0; number < arguments->count; ++number) {
        const std::size_t axis = found->axis >= 0 ? static_cast<std::size_t>(found->axis) : number;
        if (const std::expected<void, ValueResult> read =
                read_transform_argument(*arguments->tokens.at(number), axis, context, function);
            !read) {
            return std::unexpected(read.error());
        }
    }
    // scale(x) scales both axes by x.
    if (found->kind == TransformKind::scale && found->axis < 0 && arguments->count == 1) {
        function.factor[1] = function.factor[0];
    }
    return function;
}

// A transform value: none, or a list of transform functions.
std::expected<void, ValueResult>
apply_transform(std::span<const Token> value, const ValueContext& context, Style& style) noexcept {
    TokenCursor first(value);
    if (!first.done() && is_ident(first.peek(), "none")) {
        first.next();
        if (!first.done()) {
            return std::unexpected(ValueResult::invalid);
        }
        style.transform_count = 0;
        return {};
    }
    std::array<TransformFunction, max_transform_functions> functions{};
    std::size_t count = 0;
    bool too_long = false;
    std::size_t index = 0;
    while (index < value.size()) {
        if (value[index].type == TokenType::whitespace) {
            ++index;
            continue;
        }
        const std::expected<TransformFunction, ValueResult> function =
            parse_transform_function(value, index, context);
        if (!function) {
            return std::unexpected(function.error());
        }
        if (count < functions.size()) {
            functions.at(count++) = *function;
        } else {
            too_long = true;
        }
        index = block_end(value, index);
    }
    style.transforms = functions;
    style.transform_count = static_cast<std::uint8_t>(count);
    return too_long ? std::unexpected(ValueResult::list_too_long)
                    : std::expected<void, ValueResult>();
}

// The font shorthand: optional style and weight, a size, an optional line
// height after '/', and a family list. The longhands that the value does not
// give get their initial values.
std::expected<void, ValueResult> apply_font(std::span<const Token> value,
                                            const ValueContext& context, Style& style) noexcept {
    TokenCursor cursor(value);
    style.font_style = FontStyle::normal;
    style.font_weight = normal_font_weight;
    style.line_height = LineHeight{.value = 0.0F, .type = LineHeightType::normal};
    bool has_style = false;
    bool has_weight = false;
    // At most a style, a weight and normal come before the size.
    constexpr int max_before_size = 3;
    for (int before = 0; before <= max_before_size; ++before) {
        if (cursor.done()) {
            return std::unexpected(ValueResult::invalid);
        }
        const Token& token = cursor.peek();
        if (is_ident(token, "normal")) {
            cursor.next();
            continue;
        }
        if (const std::expected<FontStyle, ValueResult> font_style =
                parse_keyword(token, font_style_words);
            font_style && !has_style) {
            style.font_style = *font_style;
            has_style = true;
            cursor.next();
            continue;
        }
        if (const std::expected<float, ValueResult> weight = parse_font_weight(token, context);
            weight && !has_weight) {
            style.font_weight = *weight;
            has_weight = true;
            cursor.next();
            continue;
        }
        break;
    }
    if (cursor.done()) {
        return std::unexpected(ValueResult::invalid);
    }
    const std::expected<float, ValueResult> size = parse_font_size(cursor.next(), context);
    if (!size) {
        return std::unexpected(size.error());
    }
    style.font_size = *size;
    if (!cursor.done() && cursor.peek().type == TokenType::delim && cursor.peek().value == "/") {
        cursor.next();
        if (cursor.done()) {
            return std::unexpected(ValueResult::invalid);
        }
        const std::expected<LineHeight, ValueResult> line_height =
            parse_line_height(cursor.next(), context);
        if (!line_height) {
            return std::unexpected(line_height.error());
        }
        style.line_height = *line_height;
    }
    return apply_font_family(cursor.rest(), style);
}

template <class S> auto* length_slot(Property property, S& style) noexcept {
    using Pointer = decltype(&style.width);
    switch (property) {
    case Property::width:
        return &style.width;
    case Property::height:
        return &style.height;
    case Property::min_width:
        return &style.min_width;
    case Property::min_height:
        return &style.min_height;
    case Property::max_width:
        return &style.max_width;
    case Property::max_height:
        return &style.max_height;
    case Property::margin_top:
    case Property::margin_right:
    case Property::margin_bottom:
    case Property::margin_left:
        return &std::span(style.margin)[offset_from(property, Property::margin_top)];
    case Property::padding_top:
    case Property::padding_right:
    case Property::padding_bottom:
    case Property::padding_left:
        return &std::span(style.padding)[offset_from(property, Property::padding_top)];
    case Property::top:
    case Property::right:
    case Property::bottom:
    case Property::left:
        return &std::span(style.inset)[offset_from(property, Property::top)];
    case Property::flex_basis:
        return &style.flex_basis;
    case Property::row_gap:
        return &style.row_gap;
    case Property::column_gap:
        return &style.column_gap;
    default:
        return Pointer{nullptr};
    }
}

// Sets the four sides of `target` from 1 to 4 values, in the order of CSS:
// top, right, bottom, left; a missing side copies the opposite side.
template <class T, class Parse>
std::expected<void, ValueResult> apply_sides(const Components& parts, Parse parse,
                                             std::array<T, side_count>& target) noexcept {
    if (parts.size() < 1 || parts.size() > side_count) {
        return std::unexpected(ValueResult::invalid);
    }
    std::array<T, side_count> values{};
    for (std::size_t index = 0; index < parts.size(); ++index) {
        std::expected<T, ValueResult> value = std::unexpected(ValueResult::invalid);
        if constexpr (std::is_invocable_v<Parse, std::span<const Token>>) {
            value = parse(parts[index]);
        } else {
            const Token* token = parts.single(index);
            if (token == nullptr) {
                return std::unexpected(ValueResult::invalid);
            }
            value = parse(*token);
        }
        if (!value) {
            return std::unexpected(value.error());
        }
        values.at(index) = *value;
    }
    // From one value: all sides. From two: top and bottom, then right and
    // left. From three: the left side copies the right side.
    if (parts.size() < 2) {
        values[side_right] = values[side_top];
    }
    if (parts.size() < 3) {
        values[side_bottom] = values[side_top];
    }
    if (parts.size() < side_count) {
        values[side_left] = values[side_right];
    }
    target = values;
    return {};
}

// The parts of a border shorthand: a width, a style and a color, each one at
// most once, in any order. A missing part gets its initial value.
struct BorderParts {
    float width = 3.0F;
    BorderStyle style = BorderStyle::none;
    ColorValue color{.color = Color(), .is_current = true, .mix = 0};
};

std::expected<BorderParts, ValueResult> parse_border(const Components& parts,
                                                     const ValueContext& context) noexcept {
    constexpr std::size_t max_parts = 3;
    if (parts.size() < 1 || parts.size() > max_parts) {
        return std::unexpected(ValueResult::invalid);
    }
    BorderParts result;
    bool has_width = false;
    bool has_style = false;
    bool has_color = false;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        // A width or a style is one token. A color can be a function, whose
        // first token is not a width or a style.
        const Token& token = parts[index][0];
        const std::expected<float, ValueResult> width = parse_line_width(token, context);
        if (width) {
            if (has_width) {
                return std::unexpected(ValueResult::invalid);
            }
            result.width = *width;
            has_width = true;
            continue;
        }
        if (const auto line = parse_keyword(token, border_style_words); line) {
            if (has_style) {
                return std::unexpected(ValueResult::invalid);
            }
            result.style = *line;
            has_style = true;
            continue;
        }
        const std::expected<ColorValue, ValueResult> color =
            parse_color_component(parts[index], context);
        if (!color) {
            return std::unexpected(color.error());
        }
        if (has_color) {
            return std::unexpected(ValueResult::invalid);
        }
        result.color = *color;
        has_color = true;
    }
    return result;
}

void set_border_side(Style& style, std::size_t side, const BorderParts& parts) noexcept {
    std::span(style.border_widths)[side] = parts.width;
    std::span(style.border_style)[side] = parts.style;
    std::span(style.border_color)[side] = parts.color;
}

// Sets the flex longhands for "flex: none" and "flex: auto", and gives true
// for them.
bool apply_flex_keyword(const Components& parts, Style& style) noexcept {
    const Token* token = parts.size() == 1 ? parts.single(0) : nullptr;
    if (token == nullptr || (!is_ident(*token, "none") && !is_ident(*token, "auto"))) {
        return false;
    }
    const float factor = is_ident(*token, "auto") ? 1.0F : 0.0F;
    style.flex_grow = factor;
    style.flex_shrink = factor;
    style.flex_basis = keyword_length(LengthType::auto_value);
    return true;
}

// flex: none | auto | [<grow> <shrink>? || <basis>] (CSS Flexbox 1, section
// 7.1).
std::expected<void, ValueResult> apply_flex(const Components& parts, const ValueContext& context,
                                            Style& style) noexcept {
    constexpr std::size_t max_parts = 3;
    if (parts.size() < 1 || parts.size() > max_parts) {
        return std::unexpected(ValueResult::invalid);
    }
    if (apply_flex_keyword(parts, style)) {
        return {};
    }
    // Without a basis, the basis is 0%.
    float grow = 1.0F;
    float shrink = 1.0F;
    Length basis{.value = 0.0F, .type = LengthType::percent};
    std::size_t factors = 0;
    bool has_basis = false;
    // The factors must be next to each other.
    std::size_t last_factor = 0;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const Token* token = parts.single(index);
        if (token == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        // A zero with no unit is a factor, unless two factors come before
        // it.
        const bool can_be_factor = token->type == TokenType::number &&
                                   (factors == 0 || (factors == 1 && last_factor + 1 == index));
        if (can_be_factor) {
            const std::expected<float, ValueResult> factor = parse_factor(*token);
            if (!factor) {
                return std::unexpected(factor.error());
            }
            (factors == 0 ? grow : shrink) = *factor;
            ++factors;
            last_factor = index;
            continue;
        }
        if (has_basis) {
            return std::unexpected(ValueResult::invalid);
        }
        const LengthResult parsed = parse_flex_basis(*token, context);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        basis = *parsed;
        has_basis = true;
    }
    style.flex_grow = grow;
    style.flex_shrink = shrink;
    style.flex_basis = basis;
    return {};
}

std::expected<void, ValueResult> apply_flex_flow(const Components& parts, Style& style) noexcept {
    if (parts.size() < 1 || parts.size() > 2) {
        return std::unexpected(ValueResult::invalid);
    }
    FlexDirection direction = FlexDirection::row;
    FlexWrap wrap = FlexWrap::nowrap;
    bool has_direction = false;
    bool has_wrap = false;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const Token* token = parts.single(index);
        if (token == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        if (const auto parsed = parse_keyword(*token, flex_direction_words);
            parsed && !has_direction) {
            direction = *parsed;
            has_direction = true;
        } else if (const auto wrapped = parse_keyword(*token, flex_wrap_words);
                   wrapped && !has_wrap) {
            wrap = *wrapped;
            has_wrap = true;
        } else {
            return std::unexpected(ValueResult::invalid);
        }
    }
    style.flex_direction = direction;
    style.flex_wrap = wrap;
    return {};
}

std::expected<void, ValueResult> apply_gap(const Components& parts, const ValueContext& context,
                                           Style& style) noexcept {
    if (parts.size() < 1 || parts.size() > 2) {
        return std::unexpected(ValueResult::invalid);
    }
    std::array<Length, 2> values{};
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const Token* token = parts.single(index);
        if (token == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        const LengthResult parsed = parse_gap(*token, context);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        values.at(index) = *parsed;
    }
    style.row_gap = values[0];
    style.column_gap = parts.size() == 2 ? values[1] : values[0];
    return {};
}

// Reads the columns or rows of grid-template-columns and the three others
// into the track lists of the document, or only checks them when the value has
// no document.
class TrackListParser {
  public:
    explicit TrackListParser(const ValueContext& context) noexcept
        : context_(&context),
          lists_(context.formulas == nullptr ? nullptr : &context.formulas->track_lists()) {}

    // Gives the number of the list: 0 for `initial`, which is none or auto. A
    // template can have repeat().
    std::expected<std::uint16_t, ValueResult>
    parse(std::span<const Token> value, std::string_view initial, bool is_template) noexcept {
        const std::span<const Token> tokens = trim_white_space(value);
        if (tokens.size() == 1 && is_ident(tokens[0], initial)) {
            return std::uint16_t{0};
        }
        if (lists_ != nullptr) {
            lists_->start();
        }
        const std::expected<std::uint32_t, ValueResult> count = read_sizes(tokens, is_template);
        if (!count) {
            return std::unexpected(count.error());
        }
        // Next to auto-fill or auto-fit, each size must be known before the
        // items (CSS Grid 1, section 7.2.3.1).
        if (repeats_to_fit_ && !all_fixed_) {
            return std::unexpected(ValueResult::invalid);
        }
        if (lists_ == nullptr) {
            return std::uint16_t{0};
        }
        const std::expected<std::uint16_t, TrackListFailure> number = lists_->finish();
        if (!number) {
            return std::unexpected(number.error() == TrackListFailure::full
                                       ? ValueResult::too_many_track_lists
                                       : ValueResult::out_of_memory);
        }
        return *number;
    }

  private:
    // Reads one size after the other, and gives the number of columns or rows
    // with their repeats.
    // NOLINTNEXTLINE(misc-no-recursion): a repeat() cannot be in another one.
    std::expected<std::uint32_t, ValueResult> read_sizes(std::span<const Token> tokens,
                                                         bool allow_repeat) noexcept {
        std::uint32_t count = 0;
        std::size_t index = 0;
        while (index < tokens.size()) {
            const Token& token = tokens[index];
            if (token.type == TokenType::whitespace) {
                ++index;
                continue;
            }
            const std::size_t end = opens_block(token.type) ? block_end(tokens, index) : index + 1;
            const std::span<const Token> part = tokens.subspan(index, end - index);
            std::expected<std::uint32_t, ValueResult> added = 1U;
            if (allow_repeat && is_function(token, "repeat")) {
                added = read_repeat(function_arguments(part, 0));
            } else if (const std::expected<void, ValueResult> read = read_size(part); !read) {
                added = std::unexpected(read.error());
            }
            if (!added) {
                return added;
            }
            count += *added;
            if (count > max_grid_number) {
                return std::unexpected(ValueResult::invalid);
            }
            index = end;
        }
        if (count == 0) {
            return std::unexpected(ValueResult::invalid);
        }
        return count;
    }

    // Reads the first argument of repeat(): a number, auto-fill or auto-fit.
    // A list can have only one repeat() with auto-fill or auto-fit.
    std::expected<std::uint16_t, ValueResult>
    read_repeat_count(std::span<const Token> value) noexcept {
        if (value.size() != 1) {
            return std::unexpected(ValueResult::invalid);
        }
        const bool fits = is_ident(value[0], "auto-fit");
        if (fits || is_ident(value[0], "auto-fill")) {
            if (std::exchange(repeats_to_fit_, true)) {
                return std::unexpected(ValueResult::invalid);
            }
            return fits ? repeat_auto_fit : repeat_auto_fill;
        }
        const std::expected<std::int32_t, ValueResult> repeats = parse_integer(value[0]);
        if (!repeats) {
            return std::unexpected(repeats.error());
        }
        // The result of a math function goes to 1.
        const std::int32_t count = value[0].computed ? std::max(*repeats, 1) : *repeats;
        if (count < 1 || std::cmp_greater(count, max_grid_number)) {
            return std::unexpected(ValueResult::invalid);
        }
        return static_cast<std::uint16_t>(count);
    }

    // Reads the arguments of repeat(), and gives the number of columns or rows:
    // for auto-fill and auto-fit, the smallest one.
    std::expected<std::uint32_t, ValueResult>
    // NOLINTNEXTLINE(misc-no-recursion): a repeat() cannot be in another one.
    read_repeat(std::span<const Token> arguments) noexcept {
        std::size_t position = 0;
        const std::span<const Token> first = trim_white_space(next_argument(arguments, position));
        const std::expected<std::uint16_t, ValueResult> count = read_repeat_count(first);
        if (!count) {
            return std::unexpected(count.error());
        }
        const std::size_t start = lists_ == nullptr ? 0 : lists_->pending().size();
        const std::expected<std::uint32_t, ValueResult> size =
            read_sizes(arguments.subspan(position), false);
        if (!size) {
            return size;
        }
        if (lists_ != nullptr) {
            TrackListItem& item = lists_->pending()[start];
            item.repeat_count = *count;
            item.repeat_size = static_cast<std::uint16_t>(*size);
        }
        return *count >= repeat_auto_fill ? *size : *count * *size;
    }

    std::expected<void, ValueResult> read_size(std::span<const Token> part) noexcept {
        const std::expected<TrackSize, ValueResult> size = parse_track_size(part);
        if (!size) {
            return std::unexpected(size.error());
        }
        all_fixed_ = all_fixed_ && size->kind != TrackSizeKind::fit_content &&
                     (is_fixed(size->min) || is_fixed(size->max));
        if (lists_ != nullptr &&
            !lists_->add(TrackListItem{.size = *size, .repeat_count = 0, .repeat_size = 0})) {
            return std::unexpected(ValueResult::out_of_memory);
        }
        return {};
    }

    // One size: a single one, minmax() or fit-content().
    [[nodiscard]] std::expected<TrackSize, ValueResult>
    parse_track_size(std::span<const Token> part) const noexcept {
        if (part.size() == 1) {
            const LengthResult size = parse_breadth(part[0], true);
            if (!size) {
                return std::unexpected(size.error());
            }
            return TrackSize{.kind = TrackSizeKind::single, .min = *size, .max = *size};
        }
        const std::span<const Token> arguments = function_arguments(part, 0);
        std::size_t position = 0;
        const std::span<const Token> first = trim_white_space(next_argument(arguments, position));
        const bool has_second = position > 0 && position <= arguments.size() &&
                                arguments[position - 1].type == TokenType::comma;
        const std::span<const Token> second = trim_white_space(arguments.subspan(position));
        if (is_function(part[0], "minmax") && first.size() == 1 && second.size() == 1) {
            const LengthResult min = parse_breadth(first[0], false);
            const LengthResult max = parse_breadth(second[0], true);
            if (!min || !max) {
                return std::unexpected(ValueResult::invalid);
            }
            return TrackSize{.kind = TrackSizeKind::minmax, .min = *min, .max = *max};
        }
        if (is_function(part[0], "fit-content") && first.size() == 1 && !has_second) {
            const LengthResult limit = parse_padding(first[0], *context_);
            if (!limit) {
                return std::unexpected(limit.error());
            }
            return TrackSize{
                .kind = TrackSizeKind::fit_content,
                .min = keyword_length(LengthType::auto_value),
                .max = *limit,
            };
        }
        return std::unexpected(ValueResult::invalid);
    }

    [[nodiscard]] LengthResult parse_breadth(const Token& token, bool allow_fr) const noexcept {
        if (is_ident(token, "min-content")) {
            return keyword_length(LengthType::min_content);
        }
        if (is_ident(token, "max-content")) {
            return keyword_length(LengthType::max_content);
        }
        if (allow_fr && token.type == TokenType::dimension &&
            equals_ignoring_ascii_case(token.value, "fr")) {
            return token.number < 0.0
                       ? LengthResult(std::unexpected(ValueResult::invalid))
                       : Length{.value = limited(token.number), .type = LengthType::fraction};
        }
        return parse_length_or(token, "auto", LengthType::auto_value, *context_);
    }

    static bool is_function(const Token& token, std::string_view name) noexcept {
        return token.type == TokenType::function && equals_ignoring_ascii_case(token.value, name);
    }

    // True for a length or a percentage.
    static bool is_fixed(const Length& size) noexcept {
        return size.type == LengthType::pixels || size.has_percent();
    }

    const ValueContext* context_;
    TrackLists* lists_;
    // True when the list has auto-fill or auto-fit.
    bool repeats_to_fit_ = false;
    // True when each size has a length or a percentage as its min or its max.
    bool all_fixed_ = true;
};

// Sets grid-template-columns or one of the three others.
std::expected<void, ValueResult> apply_tracks(Property property, std::span<const Token> value,
                                              const ValueContext& context, Style& style) noexcept {
    const bool is_template = property <= Property::grid_template_rows;
    const std::expected<std::uint16_t, ValueResult> number =
        TrackListParser(context).parse(value, is_template ? "none" : "auto", is_template);
    if (!number) {
        return std::unexpected(number.error());
    }
    track_number(style, property) = *number;
    return {};
}

// The index of the next '/' of `value` that is not in a block, from `start`,
// or the size of `value`.
std::size_t find_slash(std::span<const Token> value, std::size_t start = 0) noexcept {
    std::size_t index = start;
    while (index < value.size()) {
        if (value[index].type == TokenType::delim && value[index].value == "/") {
            break;
        }
        index = opens_block(value[index].type) ? block_end(value, index) : index + 1;
    }
    return index;
}

// The grid-template shorthand: none, or rows '/' columns.
std::expected<void, ValueResult> apply_grid_template(std::span<const Token> value,
                                                     const ValueContext& context,
                                                     Style& style) noexcept {
    const std::span<const Token> tokens = trim_white_space(value);
    if (tokens.size() == 1 && is_ident(tokens[0], "none")) {
        track_number(style, Property::grid_template_rows) = 0;
        track_number(style, Property::grid_template_columns) = 0;
        return {};
    }
    const std::size_t slash = find_slash(tokens);
    if (slash == tokens.size()) {
        return std::unexpected(ValueResult::invalid);
    }
    if (const std::expected<void, ValueResult> rows =
            apply_tracks(Property::grid_template_rows, tokens.first(slash), context, style);
        !rows) {
        return rows;
    }
    return apply_tracks(Property::grid_template_columns, tokens.subspan(slash + 1), context, style);
}

// A side of an item in its grid: auto, the number of a line, or span and a
// number, in any order.
std::expected<GridLine, ValueResult> parse_grid_line(std::span<const Token> value) noexcept {
    constexpr auto limit = static_cast<std::int32_t>(max_grid_number);
    Components parts;
    if (!parts.split(value) || parts.size() < 1 || parts.size() > 2 || parts.single(0) == nullptr) {
        return std::unexpected(ValueResult::invalid);
    }
    if (parts.size() == 1) {
        const Token& token = *parts.single(0);
        if (is_ident(token, "auto")) {
            return GridLine{};
        }
        const std::expected<std::int32_t, ValueResult> number = parse_integer(token);
        if (!number || *number == 0 || *number > limit || *number < -limit) {
            return std::unexpected(ValueResult::invalid);
        }
        return GridLine{.line = static_cast<std::int16_t>(*number), .span = 0};
    }
    if (parts.single(1) == nullptr) {
        return std::unexpected(ValueResult::invalid);
    }
    const bool span_first = is_ident(*parts.single(0), "span");
    const Token& word = *parts.single(span_first ? 0 : 1);
    const Token& token = *parts.single(span_first ? 1 : 0);
    const std::expected<std::int32_t, ValueResult> number = parse_integer(token);
    if (!is_ident(word, "span") || !number || *number > limit || (*number < 1 && !token.computed)) {
        return std::unexpected(ValueResult::invalid);
    }
    return GridLine{.line = 0, .span = static_cast<std::uint16_t>(std::max(*number, 1))};
}

// grid-row, grid-column and grid-area: one side for each longhand, with '/'
// between them. A missing side is auto.
std::expected<void, ValueResult> apply_grid_lines(Property property, std::span<const Token> value,
                                                  Style& style) noexcept {
    const std::span<const Property> sides = longhands_of(property);
    std::array<GridLine, grid_line_count> lines{};
    std::size_t count = 0;
    std::size_t start = 0;
    while (start <= value.size()) {
        const std::size_t end = find_slash(value, start);
        const std::expected<GridLine, ValueResult> line =
            count < sides.size() ? parse_grid_line(value.subspan(start, end - start))
                                 : std::unexpected(ValueResult::invalid);
        if (!line) {
            return std::unexpected(line.error());
        }
        lines.at(count) = *line;
        ++count;
        start = end + 1;
    }
    for (std::size_t side = 0; side < sides.size(); ++side) {
        grid_line(style, sides[side]) = lines.at(side);
    }
    return {};
}

// A border-*-radius longhand: a horizontal radius and an optional vertical
// radius. With one radius, both are the same.
std::expected<CornerRadius, ValueResult> parse_corner_radius(const Components& parts,
                                                             const ValueContext& context) noexcept {
    const Token* first = parts.single(0);
    const Token* second = parts.size() == 2 ? parts.single(1) : first;
    if (first == nullptr || second == nullptr || parts.size() > 2) {
        return std::unexpected(ValueResult::invalid);
    }
    const LengthResult horizontal = parse_radius(*first, context);
    if (!horizontal) {
        return std::unexpected(horizontal.error());
    }
    const LengthResult vertical = parse_radius(*second, context);
    if (!vertical) {
        return std::unexpected(vertical.error());
    }
    return CornerRadius{.horizontal = *horizontal, .vertical = *vertical};
}

// The border-radius shorthand: 1 to 4 horizontal radii, then optionally '/'
// and 1 to 4 vertical radii, each list in the order of the corners from the
// top left. With no '/', the vertical radii are the same as the horizontal
// ones.
std::expected<void, ValueResult> apply_border_radius(std::span<const Token> value,
                                                     const ValueContext& context,
                                                     Style& style) noexcept {
    std::size_t slash = value.size();
    for (std::size_t index = 0; index < value.size(); ++index) {
        if (value[index].type == TokenType::delim && value[index].value == "/") {
            slash = index;
            break;
        }
    }
    const auto radius = [&](const Token& token) noexcept { return parse_radius(token, context); };
    Components horizontal_parts;
    std::array<Length, side_count> horizontal{};
    if (!horizontal_parts.split(value.first(slash))) {
        return std::unexpected(ValueResult::invalid);
    }
    if (const std::expected<void, ValueResult> applied =
            apply_sides(horizontal_parts, radius, horizontal);
        !applied) {
        return applied;
    }
    std::array<Length, side_count> vertical = horizontal;
    if (slash != value.size()) {
        Components vertical_parts;
        if (!vertical_parts.split(value.subspan(slash + 1))) {
            return std::unexpected(ValueResult::invalid);
        }
        if (const std::expected<void, ValueResult> applied =
                apply_sides(vertical_parts, radius, vertical);
            !applied) {
            return applied;
        }
    }
    for (std::size_t corner = 0; corner < corner_count; ++corner) {
        std::span(style.radii)[corner] = CornerRadius{
            .horizontal = std::span(horizontal)[corner],
            .vertical = std::span(vertical)[corner],
        };
    }
    return {};
}

// A background-size value: cover, contain, or one or two sizes, each auto
// or a length or percentage of 0 or more. With one size, the height is auto.
std::expected<BackgroundSize, ValueResult>
parse_background_size(const Components& parts, const ValueContext& context) noexcept {
    const Token* first = parts.single(0);
    if (first == nullptr || parts.size() > 2) {
        return std::unexpected(ValueResult::invalid);
    }
    BackgroundSize size;
    if (parts.size() == 1 && (is_ident(*first, "cover") || is_ident(*first, "contain"))) {
        size.kind =
            is_ident(*first, "cover") ? BackgroundSizeKind::cover : BackgroundSizeKind::contain;
        return size;
    }
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const Token* token = parts.single(index);
        if (token == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        const LengthResult length =
            parse_length_or(*token, "auto", LengthType::auto_value, context);
        if (!length) {
            return std::unexpected(length.error());
        }
        size.lengths.at(index) = *length;
    }
    return size;
}

// A background-repeat value: repeat, no-repeat, repeat-x, repeat-y, or one
// of repeat and no-repeat for each axis.
std::expected<std::array<bool, 2>, ValueResult>
parse_background_repeat(const Components& parts) noexcept {
    const Token* first = parts.single(0);
    const Token* second = parts.size() == 2 ? parts.single(1) : nullptr;
    if (first == nullptr || parts.size() > 2 || (parts.size() == 2 && second == nullptr)) {
        return std::unexpected(ValueResult::invalid);
    }
    if (second == nullptr) {
        if (is_ident(*first, "repeat-x")) {
            return std::array<bool, 2>{true, false};
        }
        if (is_ident(*first, "repeat-y")) {
            return std::array<bool, 2>{false, true};
        }
    }
    const auto axis = [](const Token& token) noexcept -> std::expected<bool, ValueResult> {
        if (is_ident(token, "repeat")) {
            return true;
        }
        if (is_ident(token, "no-repeat")) {
            return false;
        }
        return std::unexpected(ValueResult::invalid);
    };
    const std::expected<bool, ValueResult> horizontal = axis(*first);
    const std::expected<bool, ValueResult> vertical = axis(second != nullptr ? *second : *first);
    if (!horizontal || !vertical) {
        return std::unexpected(ValueResult::invalid);
    }
    return std::array<bool, 2>{*horizontal, *vertical};
}

// The next components of `cursor` for which `accepts` gives true: at most
// `limit`.
template <class Accepts>
Components take_components(TokenCursor& cursor, std::size_t limit, Accepts accepts) noexcept {
    Components parts;
    while (parts.size() < limit && !cursor.done() && accepts(cursor.peek())) {
        parts.add(cursor.next_component());
    }
    return parts;
}

// A word of the background shorthand that sets background-attachment,
// background-origin or background-clip, which the library does not have.
enum class BackgroundWord : std::uint8_t {
    scroll,
    fixed,
    local,
    border_box,
    padding_box,
    content_box,
    // These two are only for the clip.
    text,
    border_area,
};

constexpr std::array<std::pair<std::string_view, BackgroundWord>, 8> background_words = {
    {
        {"scroll", BackgroundWord::scroll},
        {"fixed", BackgroundWord::fixed},
        {"local", BackgroundWord::local},
        {"border-box", BackgroundWord::border_box},
        {"padding-box", BackgroundWord::padding_box},
        {"content-box", BackgroundWord::content_box},
        {"text", BackgroundWord::text},
        {"border-area", BackgroundWord::border_area},
    },
};

// One layer of the background shorthand. A part that the author does not
// write has its initial value.
struct BackgroundLayer {
    Image image{};
    Position position = top_left;
    BackgroundSize size;
    std::array<bool, 2> repeat{true, true};
    // The component of the color, or empty.
    std::span<const Token> color;
    BackgroundWord attachment = BackgroundWord::scroll;
    // The boxes of the origin and the clip.
    BackgroundWord origin = BackgroundWord::padding_box;
    BackgroundWord clip = BackgroundWord::border_box;

    // True when a word of the layer has an effect in a browser. With no
    // image, only the clip has one.
    [[nodiscard]] bool has_active_word() const noexcept {
        return clip != BackgroundWord::border_box ||
               (image.type != ImageType::none &&
                (attachment != BackgroundWord::scroll || origin != BackgroundWord::padding_box));
    }
};

// The result of a background that applies. `warning` is a result that keeps
// the value, or invalid for no warning.
std::expected<void, ValueResult> background_result(ValueResult warning) noexcept {
    if (warning == ValueResult::invalid) {
        return {};
    }
    return std::unexpected(warning);
}

// Reads the parts of one layer of the background shorthand: each one at most
// once, in any order, but the size comes after the position and a '/'.
class BackgroundLayerReader {
  public:
    BackgroundLayerReader(const ValueContext& context, BackgroundLayer& layer) noexcept
        : context_(&context), layer_(&layer) {}

    // The result can be a warning that keeps the layer.
    std::expected<void, ValueResult> read(std::span<const Token> tokens) noexcept {
        TokenCursor cursor(tokens);
        if (cursor.done()) {
            return std::unexpected(ValueResult::invalid);
        }
        ValueResult warning = ValueResult::invalid;
        while (!cursor.done()) {
            const std::expected<void, ValueResult> part = read_part(cursor);
            if (!part) {
                if (!keeps_value(part.error())) {
                    return part;
                }
                warning = part.error();
            }
        }
        return set_clip_words().and_then([warning] noexcept { return background_result(warning); });
    }

  private:
    // Notes a part of the layer. Gives an error for the second one.
    static std::expected<void, ValueResult> once(bool& given) noexcept {
        if (given) {
            return std::unexpected(ValueResult::invalid);
        }
        given = true;
        return {};
    }

    std::expected<void, ValueResult> read_part(TokenCursor& cursor) noexcept {
        const Token& token = cursor.peek();
        const auto is_position = [this](const Token& part) noexcept {
            return is_read(parse_position_part(part, *context_));
        };
        if (is_position(token)) {
            return once(has_position_).and_then([&] noexcept {
                return read_position(cursor, take_components(cursor, 4, is_position));
            });
        }
        if (const std::expected<BackgroundWord, ValueResult> word =
                parse_keyword(token, background_words);
            word) {
            cursor.next();
            return add_word(cursor, *word);
        }
        if (is_repeat(token)) {
            return once(has_repeat_).and_then([&] noexcept {
                return use_value(parse_background_repeat(take_components(cursor, 2, is_repeat)),
                                 layer_->repeat);
            });
        }
        const std::span<const Token> component = cursor.next_component();
        // A component that is no image and no color makes the value not
        // valid, so the image of the layer does not matter after it.
        const std::expected<void, ValueResult> read =
            parse_image(component, 0, *context_, layer_->image);
        if (read || read.error() != ValueResult::invalid) {
            return once(has_image_).and_then([&] noexcept { return read; });
        }
        // The caller reads the color, because only the last layer can have one.
        layer_->color = component;
        return once(has_color_);
    }

    // True for a value of the correct type, also when the document has no
    // room for it.
    template <class Value>
    static bool is_read(const std::expected<Value, ValueResult>& value) noexcept {
        return value || value.error() != ValueResult::invalid;
    }

    static bool is_repeat(const Token& token) noexcept {
        return is_ident(token, "repeat") || is_ident(token, "no-repeat") ||
               is_ident(token, "repeat-x") || is_ident(token, "repeat-y");
    }

    // Reads a position, and the size after it.
    std::expected<void, ValueResult> read_position(TokenCursor& cursor,
                                                   const Components& parts) noexcept {
        const std::expected<void, ValueResult> read =
            use_value(parse_position(parts, 0, *context_), layer_->position);
        if (!read || cursor.done() || cursor.peek().type != TokenType::delim ||
            cursor.peek().value != "/") {
            return read;
        }
        cursor.next();
        const auto is_size = [this](const Token& token) noexcept {
            return is_ident(token, "cover") || is_ident(token, "contain") ||
                   is_read(parse_length_or(token, "auto", LengthType::auto_value, *context_));
        };
        return use_value(parse_background_size(take_components(cursor, 2, is_size), *context_),
                         layer_->size);
    }

    // Reads what comes after `word`, which the cursor has read.
    std::expected<void, ValueResult> add_word(TokenCursor& cursor, BackgroundWord word) noexcept {
        switch (word) {
        case BackgroundWord::scroll:
        case BackgroundWord::fixed:
        case BackgroundWord::local:
            layer_->attachment = word;
            return once(has_attachment_);
        case BackgroundWord::text:
        case BackgroundWord::border_area:
            return read_clip_words(cursor, word);
        default:
            // The first box is for the origin and the clip, and the second one
            // is for the clip.
            layer_->clip = word;
            if (!has_origin_) {
                layer_->origin = word;
                return once(has_origin_);
            }
            return once(has_clip_);
        }
    }

    // text and border-area are for the clip, and one can come directly after
    // the other.
    std::expected<void, ValueResult> read_clip_words(TokenCursor& cursor,
                                                     BackgroundWord word) noexcept {
        const bool is_text = word == BackgroundWord::text;
        if (!cursor.done() && is_ident(cursor.peek(), is_text ? "border-area" : "text")) {
            cursor.next();
        }
        return once(has_clip_words_);
    }

    // The words take the place of the box of the clip.
    std::expected<void, ValueResult> set_clip_words() noexcept {
        if (!has_clip_words_) {
            return {};
        }
        layer_->clip = BackgroundWord::text;
        return once(has_clip_);
    }

    const ValueContext* context_;
    BackgroundLayer* layer_;
    bool has_image_ = false;
    bool has_position_ = false;
    bool has_repeat_ = false;
    bool has_attachment_ = false;
    bool has_origin_ = false;
    bool has_clip_ = false;
    bool has_clip_words_ = false;
    bool has_color_ = false;
};

// The background shorthand: layers separated by commas, and a color in the
// last one. The style gets the first layer and the color. The longhands that
// the value does not give get their initial values.
std::expected<void, ValueResult>
apply_background(std::span<const Token> value, const ValueContext& context, Style& style) noexcept {
    ValueResult warning = ValueResult::invalid;
    std::size_t position = 0;
    bool is_last = false;
    for (bool is_first = true; !is_last; is_first = false) {
        BackgroundLayer layer;
        const std::expected<void, ValueResult> read =
            BackgroundLayerReader(context, layer).read(next_argument(value, position));
        if (!read && !keeps_value(read.error())) {
            return read;
        }
        // After a comma at the end of the value comes an empty layer.
        is_last = position == value.size() && value.back().type != TokenType::comma;
        if (!layer.color.empty() && !is_last) {
            return std::unexpected(ValueResult::invalid);
        }
        if (is_last) {
            style.background_color = transparent;
            style.background_mix = 0;
            if (!layer.color.empty()) {
                if (const std::expected<void, ValueResult> color =
                        read_resolved_color(layer.color, context.color, context,
                                            style.background_color, style.background_mix);
                    !color) {
                    return color;
                }
            }
        }
        if (is_first) {
            style.background_image = layer.image;
            style.background_position = layer.position;
            style.background_size = layer.size;
            style.background_repeat = layer.repeat;
            if (!read) {
                warning = read.error();
            } else if (layer.has_active_word()) {
                warning = ValueResult::background_word;
            }
        } else {
            warning = ValueResult::background_layers;
        }
    }
    return background_result(warning);
}

// A -rk-nine-slice value: none, or url() and 1 to 4 numbers of 0 or more, in
// the order of CSS sides.
std::expected<void, ValueResult>
apply_nine_slice(std::span<const Token> value, const ValueContext& context, Style& style) noexcept {
    std::size_t index = 0;
    while (index < value.size() && value[index].type == TokenType::whitespace) {
        ++index;
    }
    if (index == value.size()) {
        return std::unexpected(ValueResult::invalid);
    }
    NineSlice slice;
    if (is_ident(value[index], "none")) {
        if (index + 1 != value.size()) {
            return std::unexpected(ValueResult::invalid);
        }
        style.nine_slice = slice;
        return {};
    }
    Image image{};
    const std::expected<void, ValueResult> parsed = parse_image(value, index, context, image);
    if (!parsed || image.type != ImageType::url) {
        return std::unexpected(ValueResult::invalid);
    }
    slice.url = image.url;
    Components parts;
    const std::size_t end = opens_block(value[index].type) ? block_end(value, index) : index + 1;
    if (!parts.split(value.subspan(end)) || parts.size() == 0) {
        return std::unexpected(ValueResult::invalid);
    }
    const std::expected<void, ValueResult> sides = apply_sides(parts, parse_factor, slice.insets);
    if (!sides) {
        return sides;
    }
    style.nine_slice = slice;
    return {};
}

// A <time> in seconds: a dimension in s or ms.
std::expected<float, ValueResult> parse_time(const Token& token) noexcept {
    const std::expected<double, ValueResult> seconds =
        dimension_value(token, UnitKind::time, ValueContext());
    if (!seconds) {
        return std::unexpected(seconds.error());
    }
    return limited(*seconds);
}

// A time of 0 or more, for a duration.
std::expected<float, ValueResult> parse_duration(const Token& token) noexcept {
    const std::expected<float, ValueResult> time = parse_time(token);
    if (time && *time < 0.0F) {
        if (token.computed) {
            return 0.0F;
        }
        return std::unexpected(ValueResult::invalid);
    }
    return time;
}

// True for a CSS-wide keyword or default: a <custom-ident> cannot be one.
bool is_reserved_name(std::string_view name) noexcept {
    constexpr std::array<std::string_view, 6> reserved = {
        "inherit", "initial", "unset", "default", "revert", "revert-layer",
    };
    return std::ranges::any_of(reserved, [name](std::string_view word) noexcept {
        return equals_ignoring_ascii_case(name, word);
    });
}

// An item of transition-property: all, none, a property name, or a name that
// the library does not know.
std::expected<TransitionTarget, ValueResult> parse_transition_target(const Token& token) noexcept {
    if (token.type != TokenType::ident) {
        return std::unexpected(ValueResult::invalid);
    }
    if (is_ident(token, "all")) {
        return TransitionTarget{};
    }
    if (is_ident(token, "none")) {
        return TransitionTarget{
            .kind = TransitionTargetKind::none,
            .property = Property::font_size,
            .name = {},
        };
    }
    if (is_reserved_name(token.value)) {
        return std::unexpected(ValueResult::invalid);
    }
    const std::expected<Property, ValueResult> property = find_property(token.value);
    if (!property) {
        return TransitionTarget{
            .kind = TransitionTargetKind::unknown,
            .property = Property::font_size,
            .name = token.value,
        };
    }
    return TransitionTarget{
        .kind = TransitionTargetKind::property,
        .property = *property,
        .name = {},
    };
}

std::expected<Easing, ValueResult> parse_timing(std::span<const Token> component,
                                                LinearPoints* points) noexcept {
    const std::expected<Easing, EasingError> easing = parse_easing(component, points);
    if (!easing) {
        return std::unexpected(ValueResult::invalid);
    }
    return *easing;
}

// Reads a time of a shorthand item: the first one is the duration, the
// second the delay. `times` counts the times before.
std::expected<void, ValueResult> read_item_time(const Token& token, int& times,
                                                TransitionItem& result) noexcept {
    const std::expected<float, ValueResult> time =
        times == 0 ? parse_duration(token) : parse_time(token);
    if (!time || times == 2) {
        return std::unexpected(ValueResult::invalid);
    }
    (times == 0 ? result.duration : result.delay) = *time;
    ++times;
    return {};
}

// Reads one item of the transition shorthand: a property, a duration, a
// timing function and a delay, in any order. The first time is the duration.
std::expected<TransitionItem, ValueResult> read_shorthand_item(std::span<const Token> item,
                                                               LinearPoints* points) noexcept {
    Components parts;
    if (!parts.split(item) || parts.size() == 0) {
        return std::unexpected(ValueResult::invalid);
    }
    TransitionItem result;
    bool has_target = false;
    bool has_easing = false;
    int times = 0;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const Token* single = parts.single(index);
        if (single != nullptr && single->type == TokenType::dimension) {
            if (const std::expected<void, ValueResult> read =
                    read_item_time(*single, times, result);
                !read) {
                return std::unexpected(read.error());
            }
            continue;
        }
        if (!has_easing) {
            if (const std::expected<Easing, ValueResult> easing =
                    parse_timing(parts[index], points);
                easing) {
                result.easing = *easing;
                has_easing = true;
                continue;
            }
        }
        if (has_target || single == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        const std::expected<TransitionTarget, ValueResult> target =
            parse_transition_target(*single);
        if (!target) {
            return std::unexpected(target.error());
        }
        result.target = *target;
        has_target = true;
    }
    return result;
}

// Reads one item of a transition longhand.
std::expected<TransitionItem, ValueResult>
read_longhand_item(Property longhand, std::span<const Token> item, LinearPoints* points) noexcept {
    TransitionItem result;
    if (longhand == Property::transition_timing_function) {
        Components parts;
        if (!parts.split(item) || parts.size() != 1) {
            return std::unexpected(ValueResult::invalid);
        }
        const std::expected<Easing, ValueResult> easing = parse_timing(parts[0], points);
        if (!easing) {
            return std::unexpected(easing.error());
        }
        result.easing = *easing;
        return result;
    }
    if (item.size() != 1) {
        return std::unexpected(ValueResult::invalid);
    }
    switch (longhand) {
    case Property::transition_property: {
        const std::expected<TransitionTarget, ValueResult> target =
            parse_transition_target(item[0]);
        if (!target) {
            return std::unexpected(target.error());
        }
        result.target = *target;
        return result;
    }
    case Property::transition_duration:
        return use_value(parse_duration(item[0]), result.duration).transform([&result] {
            return result;
        });
    default: {
        const std::expected<void, ValueResult> delay = use_value(parse_time(item[0]), result.delay);
        if (!delay) {
            return std::unexpected(delay.error());
        }
        return result;
    }
    }
}

// The next item of a list with commas from `position`, with no white space
// at the start or the end. `position` moves past the comma.
std::span<const Token> next_item(std::span<const Token> tokens, std::size_t& position) noexcept {
    return trim_white_space(next_argument(tokens, position));
}

// Reads one item of the value of the transition shorthand (`property` is
// Property::transition) or of a longhand.
std::expected<TransitionItem, ValueResult>
read_any_item(Property property, std::span<const Token> item, LinearPoints* points) noexcept {
    if (item.empty()) {
        return std::unexpected(ValueResult::invalid);
    }
    return property == Property::transition ? read_shorthand_item(item, points)
                                            : read_longhand_item(property, item, points);
}

constexpr std::array<std::pair<std::string_view, AnimationDirection>, 4> animation_direction_words =
    {
        {
            {"normal", AnimationDirection::normal},
            {"reverse", AnimationDirection::reverse},
            {"alternate", AnimationDirection::alternate},
            {"alternate-reverse", AnimationDirection::alternate_reverse},
        },
};

constexpr std::array<std::pair<std::string_view, AnimationFill>, 4> animation_fill_words = {
    {
        {"none", AnimationFill::none},
        {"forwards", AnimationFill::forwards},
        {"backwards", AnimationFill::backwards},
        {"both", AnimationFill::both},
    },
};

// The words of animation-play-state: true for paused.
constexpr std::array<std::pair<std::string_view, bool>, 2> play_state_words = {
    {
        {"running", false},
        {"paused", true},
    },
};

// animation-iteration-count: infinite, or a number of 0 or more.
std::expected<float, ValueResult> parse_iterations(const Token& token) noexcept {
    return is_ident(token, "infinite") ? std::numeric_limits<float>::infinity()
                                       : parse_factor(token);
}

// An item of animation-name: none (an empty name), or the name of an
// @keyframes rule.
std::expected<std::string_view, ValueResult> parse_animation_name(const Token& token) noexcept {
    if (is_ident(token, "none")) {
        return std::string_view();
    }
    const std::string_view name = keyframes_name(token);
    if (name.empty()) {
        return std::unexpected(ValueResult::invalid);
    }
    return name;
}

// Sets the part of the animation longhand `longhand` in `result` from one
// token.
std::expected<void, ValueResult> read_animation_part(Property longhand, const Token& token,
                                                     AnimationItem& result) noexcept {
    switch (longhand) {
    case Property::animation_name:
        return use_value(parse_animation_name(token), result.name);
    case Property::animation_duration:
        return use_value(parse_duration(token), result.duration);
    case Property::animation_delay:
        return use_value(parse_time(token), result.delay);
    case Property::animation_iteration_count:
        return use_value(parse_iterations(token), result.iterations);
    case Property::animation_direction:
        return use_value(parse_keyword(token, animation_direction_words), result.direction);
    case Property::animation_fill_mode:
        return use_value(parse_keyword(token, animation_fill_words), result.fill);
    case Property::animation_play_state:
        return use_value(parse_keyword(token, play_state_words), result.paused);
    default:
        return std::unexpected(ValueResult::invalid);
    }
}

// Reads one item of the animation shorthand: its parts in any order. Each
// token goes to the first longhand that accepts it and has no value yet, and
// the name comes last (CSS Animations 1, section 3.9).
std::expected<AnimationItem, ValueResult> read_animation_shorthand(std::span<const Token> item,
                                                                   LinearPoints* points) noexcept {
    constexpr std::array<Property, 7> order = {
        Property::animation_duration,
        Property::animation_delay,
        Property::animation_iteration_count,
        Property::animation_direction,
        Property::animation_fill_mode,
        Property::animation_play_state,
        Property::animation_name,
    };
    Components parts;
    if (!parts.split(item) || parts.size() == 0) {
        return std::unexpected(ValueResult::invalid);
    }
    AnimationItem result;
    std::array<bool, order.size()> used{};
    bool has_easing = false;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        if (!has_easing) {
            if (const std::expected<Easing, ValueResult> easing =
                    parse_timing(parts[index], points);
                easing) {
                result.easing = *easing;
                has_easing = true;
                continue;
            }
        }
        const Token* single = parts.single(index);
        // auto is a keyword of a scroll animation in the shorthand, so a
        // browser does not take it as a name.
        if (single == nullptr || is_ident(*single, "auto")) {
            return std::unexpected(ValueResult::invalid);
        }
        std::size_t place = 0;
        while (place < order.size() &&
               (used.at(place) || !read_animation_part(order.at(place), *single, result))) {
            // A first time that is negative is no delay.
            place = order.at(place) == Property::animation_duration && !used.at(place) &&
                            single->type == TokenType::dimension
                        ? order.size()
                        : place + 1;
        }
        if (place == order.size()) {
            return std::unexpected(ValueResult::invalid);
        }
        used.at(place) = true;
    }
    return result;
}

// Reads one item of the value of the animation shorthand (`property` is
// Property::animation) or of a longhand.
std::expected<AnimationItem, ValueResult> read_any_animation_item(Property property,
                                                                  std::span<const Token> item,
                                                                  LinearPoints* points) noexcept {
    if (property == Property::animation) {
        return read_animation_shorthand(item, points);
    }
    AnimationItem result;
    if (property == Property::animation_timing_function) {
        Components parts;
        if (!parts.split(item) || parts.size() != 1) {
            return std::unexpected(ValueResult::invalid);
        }
        const std::expected<Easing, ValueResult> easing = parse_timing(parts[0], points);
        if (!easing) {
            return std::unexpected(easing.error());
        }
        result.easing = *easing;
        return result;
    }
    if (item.size() != 1) {
        return std::unexpected(ValueResult::invalid);
    }
    if (const std::expected<void, ValueResult> read =
            read_animation_part(property, item[0], result);
        !read) {
        return std::unexpected(read.error());
    }
    return result;
}

// Calls `check` with each item of a list with commas, until it gives an
// error. Gives the number of items.
template <class Check>
std::expected<std::size_t, ValueResult> check_items(std::span<const Token> value,
                                                    Check check) noexcept {
    std::size_t count = 0;
    for (std::size_t position = 0; position < value.size() || count == 0;) {
        const std::expected<void, ValueResult> checked = check(next_item(value, position));
        if (!checked) {
            return std::unexpected(checked.error());
        }
        ++count;
        // A comma at the end leaves an empty item.
        if (position == value.size() && value.back().type == TokenType::comma) {
            return std::unexpected(ValueResult::invalid);
        }
    }
    return count;
}

// Checks each item of an animation value, and keeps its tokens in the style,
// as apply_transition() does.
std::expected<void, ValueResult> apply_animation(Property property, std::span<const Token> value,
                                                 Style& style) noexcept {
    const std::expected<std::size_t, ValueResult> count = check_items(
        value,
        [property](std::span<const Token> item) noexcept -> std::expected<void, ValueResult> {
            const std::expected<AnimationItem, ValueResult> read =
                read_any_animation_item(property, item, nullptr);
            if (!read) {
                return std::unexpected(read.error());
            }
            return {};
        });
    if (!count) {
        return std::unexpected(count.error());
    }
    const ListTokens tokens{
        .data = value.data(),
        .size = static_cast<std::uint32_t>(value.size()),
        .shorthand = property == Property::animation ? 1U : 0U,
    };
    for (const Property longhand : longhands_of(property)) {
        animation_tokens(style, longhand) = tokens;
    }
    return {};
}

// Checks each item of a transition value, and keeps its tokens in the
// style: the cascade reads the items when it needs them.
std::expected<void, ValueResult> apply_transition(Property property, std::span<const Token> value,
                                                  Style& style) noexcept {
    bool has_none = false;
    const std::expected<std::size_t, ValueResult> count = check_items(
        value, [&](std::span<const Token> item) noexcept -> std::expected<void, ValueResult> {
            const std::expected<TransitionItem, ValueResult> read =
                read_any_item(property, item, nullptr);
            if (!read) {
                return std::unexpected(read.error());
            }
            has_none = has_none || read->target.kind == TransitionTargetKind::none;
            return {};
        });
    if (!count) {
        return std::unexpected(count.error());
    }
    // none is a value of its own, not an item of a list.
    if (has_none && *count > 1) {
        return std::unexpected(ValueResult::invalid);
    }
    const ListTokens tokens{
        .data = value.data(),
        .size = static_cast<std::uint32_t>(value.size()),
        .shorthand = property == Property::transition ? 1U : 0U,
    };
    for (const Property longhand : longhands_of(property)) {
        transition_tokens(style, longhand) = tokens;
    }
    return {};
}

std::expected<void, ValueResult> apply_shorthand(Property property, const Components& parts,
                                                 const ValueContext& context,
                                                 Style& style) noexcept {
    const auto margin = [&](const Token& token) noexcept { return parse_margin(token, context); };
    const auto padding = [&](const Token& token) noexcept { return parse_padding(token, context); };
    const auto width = [&](const Token& token) noexcept {
        return parse_line_width(token, context);
    };
    const auto line = [](const Token& token) noexcept {
        return parse_keyword(token, border_style_words);
    };
    const auto color = [&](std::span<const Token> component) noexcept {
        return parse_color_component(component, context);
    };
    switch (property) {
    case Property::margin:
        return apply_sides(parts, margin, style.margin);
    case Property::inset:
        return apply_sides(parts, margin, style.inset);
    case Property::padding:
        return apply_sides(parts, padding, style.padding);
    case Property::border_width:
        return apply_sides(parts, width, style.border_widths);
    case Property::border_style:
        return apply_sides(parts, line, style.border_style);
    case Property::border_color:
        return apply_sides(parts, color, style.border_color);
    case Property::border:
    case Property::border_top:
    case Property::border_right:
    case Property::border_bottom:
    case Property::border_left:
    case Property::border_inline:
    case Property::border_block: {
        const std::expected<BorderParts, ValueResult> border = parse_border(parts, context);
        if (!border) {
            return std::unexpected(border.error());
        }
        // The border widths come first of the border longhands: one for each
        // side to set.
        for (const Property longhand : longhands_of(property)) {
            if (longhand <= Property::border_left_width) {
                set_border_side(style, offset_from(longhand, Property::border_top_width), *border);
            }
        }
        return {};
    }
    case Property::flex:
        return apply_flex(parts, context, style);
    case Property::flex_flow:
        return apply_flex_flow(parts, style);
    case Property::gap:
        return apply_gap(parts, context, style);
    case Property::overflow: {
        const Token* first = parts.single(0);
        const Token* second = parts.size() == 2 ? parts.single(1) : first;
        if (first == nullptr || second == nullptr || parts.size() > 2) {
            return std::unexpected(ValueResult::invalid);
        }
        const std::expected<Overflow, ValueResult> horizontal =
            parse_keyword(*first, overflow_words);
        const std::expected<Overflow, ValueResult> vertical =
            parse_keyword(*second, overflow_words);
        if (!horizontal || !vertical) {
            return std::unexpected(ValueResult::invalid);
        }
        style.overflow_x = *horizontal;
        style.overflow_y = *vertical;
        return {};
    }
    default:
        return std::unexpected(ValueResult::invalid);
    }
}

std::expected<void, ValueResult> apply_longhand(Property property, const Components& parts,
                                                const ValueContext& context,
                                                Style& style) noexcept {
    switch (property) {
    case Property::justify_content:
        return use_value(parse_alignment(parts, justify_content_words, false),
                         style.justify_content);
    case Property::align_items:
        return use_value(parse_alignment(parts, align_items_words, false), style.align_items);
    case Property::align_self:
        return use_value(parse_alignment(parts, align_items_words, true), style.align_self);
    case Property::align_content:
        return use_value(parse_alignment(parts, align_content_words, false), style.align_content);
    case Property::justify_items:
        return use_value(parse_alignment(parts, justify_items_words, false), style.justify_items);
    case Property::justify_self:
        return use_value(parse_alignment(parts, justify_items_words, true), style.justify_self);
    case Property::grid_auto_flow:
        return use_value(parse_grid_auto_flow(parts), style.grid_auto_flow);
    case Property::aspect_ratio:
        return use_value(parse_aspect_ratio(parts), style.aspect_ratio);
    case Property::font_style:
        return use_value(parse_font_style(parts), style.font_style);
    case Property::transform_origin: {
        // A third value of transform-origin is a z offset, which a 2D
        // transform does not have.
        const std::expected<Position, ValueResult> origin =
            parts.size() <= 2 ? parse_position(parts, 0, context)
                              : std::unexpected(ValueResult::invalid);
        if (!origin) {
            return std::unexpected(origin.error());
        }
        style.transform_origin = origin->offsets;
        return {};
    }
    case Property::background_position:
        return use_value(parse_position(parts, 0, context), style.background_position);
    case Property::background_size:
        return use_value(parse_background_size(parts, context), style.background_size);
    case Property::background_repeat:
        return use_value(parse_background_repeat(parts), style.background_repeat);
    case Property::border_top_left_radius:
    case Property::border_top_right_radius:
    case Property::border_bottom_right_radius:
    case Property::border_bottom_left_radius:
        return use_value(
            parse_corner_radius(parts, context),
            std::span(style.radii)[offset_from(property, Property::border_top_left_radius)]);
    default:
        break;
    }
    // A color is one component value, which can be a function.
    const std::span<const Token> component =
        parts.size() == 1 ? parts[0] : std::span<const Token>();
    switch (property) {
    case Property::color:
        return read_resolved_color(component, context.parent_color, context, style.color,
                                   style.color_mix);
    case Property::border_top_color:
    case Property::border_right_color:
    case Property::border_bottom_color:
    case Property::border_left_color:
        return use_value(
            parse_color_component(component, context),
            std::span(style.border_color)[offset_from(property, Property::border_top_color)]);
    case Property::background_color:
        return read_resolved_color(component, context.color, context, style.background_color,
                                   style.background_mix);
    case Property::accent_color: {
        if (component.size() == 1 && is_ident(component[0], "auto")) {
            style.accent_color_auto = true;
            style.accent_mix = 0;
            return {};
        }
        const std::expected<void, ValueResult> used = read_resolved_color(
            component, context.color, context, style.accent_color, style.accent_mix);
        if (used) {
            style.accent_color_auto = false;
        }
        return used;
    }
    default:
        break;
    }
    // Each other longhand has a value of one token.
    const Token* token = parts.size() == 1 ? parts.single(0) : nullptr;
    if (token == nullptr) {
        return std::unexpected(ValueResult::invalid);
    }
    const auto side_of = [property](Property first) noexcept {
        return offset_from(property, first);
    };
    switch (property) {
    case Property::font_size:
        return use_value(parse_font_size(*token, context), style.font_size);
    case Property::font_weight:
        return use_value(parse_font_weight(*token, context), style.font_weight);
    case Property::line_height:
        return use_value(parse_line_height(*token, context), style.line_height);
    case Property::letter_spacing:
        return use_value(parse_letter_spacing(*token, context), style.letter_spacing);
    case Property::text_align:
        return use_value(parse_keyword(*token, text_align_words), style.text_align);
    case Property::white_space:
        return use_value(parse_keyword(*token, white_space_words), style.white_space);
    case Property::text_overflow:
        return use_value(parse_keyword(*token, text_overflow_words), style.text_overflow);
    case Property::pointer_events:
        return use_value(parse_keyword(*token, pointer_events_words), style.pointer_events);
    case Property::overflow_x:
        return use_value(parse_keyword(*token, overflow_words), style.overflow_x);
    case Property::overflow_y:
        return use_value(parse_keyword(*token, overflow_words), style.overflow_y);
    case Property::display: {
        const std::expected<Display, ValueResult> display = parse_display(*token);
        style.display = display.value_or(Display::block);
        if (!display && display.error() == ValueResult::invalid) {
            return std::unexpected(ValueResult::invalid);
        }
        return display ? std::expected<void, ValueResult>()
                       : std::unexpected(ValueResult::display_as_block);
    }
    case Property::box_sizing:
        return use_value(parse_keyword(*token, box_sizing_words), style.box_sizing);
    case Property::width:
    case Property::height:
    case Property::min_width:
    case Property::min_height:
        return use_value(parse_size(*token, "auto", LengthType::auto_value, context),
                         *length_slot(property, style));
    case Property::max_width:
    case Property::max_height:
        return use_value(parse_size(*token, "none", LengthType::none, context),
                         *length_slot(property, style));
    case Property::margin_top:
    case Property::margin_right:
    case Property::margin_bottom:
    case Property::margin_left:
    case Property::top:
    case Property::right:
    case Property::bottom:
    case Property::left:
        return use_value(parse_margin(*token, context), *length_slot(property, style));
    case Property::position:
        return use_value(parse_keyword(*token, positioning_words), style.position);
    case Property::z_index:
        return parse_z_index(*token, style);
    case Property::padding_top:
    case Property::padding_right:
    case Property::padding_bottom:
    case Property::padding_left:
        return use_value(parse_padding(*token, context), *length_slot(property, style));
    case Property::border_top_width:
    case Property::border_right_width:
    case Property::border_bottom_width:
    case Property::border_left_width:
        return use_value(parse_line_width(*token, context),
                         std::span(style.border_widths)[side_of(Property::border_top_width)]);
    case Property::border_top_style:
    case Property::border_right_style:
    case Property::border_bottom_style:
    case Property::border_left_style:
        return use_value(parse_keyword(*token, border_style_words),
                         std::span(style.border_style)[side_of(Property::border_top_style)]);
    case Property::flex_direction:
        return use_value(parse_keyword(*token, flex_direction_words), style.flex_direction);
    case Property::flex_wrap:
        return use_value(parse_keyword(*token, flex_wrap_words), style.flex_wrap);
    case Property::flex_grow:
        return use_value(parse_factor(*token), style.flex_grow);
    case Property::flex_shrink:
        return use_value(parse_factor(*token), style.flex_shrink);
    case Property::flex_basis:
        return use_value(parse_flex_basis(*token, context), style.flex_basis);
    case Property::row_gap:
        return use_value(parse_gap(*token, context), style.row_gap);
    case Property::column_gap:
        return use_value(parse_gap(*token, context), style.column_gap);
    case Property::opacity:
        return use_value(parse_alpha(*token), style.opacity);
    case Property::rk_nav_up:
    case Property::rk_nav_down:
    case Property::rk_nav_left:
    case Property::rk_nav_right:
        return use_value(parse_nav_target(*token), nav_target(style, property));
    default:
        return std::unexpected(ValueResult::invalid);
    }
}

} // namespace

Property physical_property(Property property) noexcept {
    return property < first_logical_name
               ? property
               : physical_properties.at(offset_from(property, first_logical_name));
}

std::span<const Property> longhands_of(Property property) noexcept {
    const Property physical = physical_property(property);
    switch (physical) {
    case Property::margin:
        return margin_longhands;
    case Property::inset:
        return inset_longhands;
    case Property::padding:
        return padding_longhands;
    case Property::border:
        return border_longhands;
    case Property::border_top:
    case Property::border_right:
    case Property::border_bottom:
    case Property::border_left:
        return border_side_longhands.at(offset_from(physical, Property::border_top));
    case Property::border_width:
        return border_width_longhands;
    case Property::border_style:
        return border_style_longhands;
    case Property::border_color:
        return border_color_longhands;
    case Property::flex:
        return flex_longhands;
    case Property::flex_flow:
        return flex_flow_longhands;
    case Property::gap:
        return gap_longhands;
    case Property::grid_template:
        return grid_template_longhands;
    case Property::grid_row:
        return grid_row_longhands;
    case Property::grid_column:
        return grid_column_longhands;
    case Property::grid_area:
        return grid_area_longhands;
    case Property::place_items:
        return place_items_longhands;
    case Property::place_self:
        return place_self_longhands;
    case Property::place_content:
        return place_content_longhands;
    case Property::background:
        return background_longhands;
    case Property::font:
        return font_longhands;
    case Property::overflow:
        return overflow_longhands;
    case Property::border_radius:
        return radius_longhands;
    case Property::transition:
        return transition_longhands;
    case Property::animation:
        return animation_longhands;
    case Property::margin_inline:
        return margin_inline_longhands;
    case Property::margin_block:
        return margin_block_longhands;
    case Property::padding_inline:
        return padding_inline_longhands;
    case Property::padding_block:
        return padding_block_longhands;
    case Property::inset_inline:
        return inset_inline_longhands;
    case Property::inset_block:
        return inset_block_longhands;
    case Property::border_inline_width:
        return border_inline_width_longhands;
    case Property::border_block_width:
        return border_block_width_longhands;
    case Property::border_inline_style:
        return border_inline_style_longhands;
    case Property::border_block_style:
        return border_block_style_longhands;
    case Property::border_inline_color:
        return border_inline_color_longhands;
    case Property::border_block_color:
        return border_block_color_longhands;
    case Property::border_inline:
        return border_inline_longhands;
    case Property::border_block:
        return border_block_longhands;
    default:
        return std::span(all_longhands).subspan(static_cast<std::size_t>(physical), 1);
    }
}

std::expected<Property, ValueResult> find_property(std::string_view name) noexcept {
    for (const PropertyInfo& info : properties) {
        if (equals_ignoring_ascii_case(name, info.name)) {
            return info.property;
        }
    }
    return std::unexpected(ValueResult::unknown_property);
}

// The values of a property that takes a color.
constexpr std::string_view color_values =
    "a color name, #rgb, #rgba, #rrggbb, #rrggbbaa, rgb(), rgba(), hsl(), hsla(), hwb(), "
    "lab(), lch(), oklab(), oklch(), color(), color-mix(), transparent or currentcolor";
constexpr std::string_view auto_or_color_values =
    "auto, a color name, #rgb, #rgba, #rrggbb, #rrggbbaa, rgb(), rgba(), hsl(), hsla(), hwb(), "
    "lab(), lch(), oklab(), oklch(), color(), color-mix(), transparent or currentcolor";

std::string_view expected_value(Property property) noexcept {
    switch (property) {
    case Property::font_size:
        return "a length or percentage of 0 or more, or a size keyword such as medium";
    case Property::color:
        return color_values;
    case Property::font_family:
        return "font family names, as strings or up to 6 identifiers, separated by commas";
    case Property::font_weight:
        return "normal, bold, bolder, lighter, or a number from 1 to 1000";
    case Property::font_style:
        return "normal, italic or oblique";
    case Property::line_height:
        return "normal, or a number, length or percentage of 0 or more";
    case Property::letter_spacing:
        return "normal or a length";
    case Property::text_align:
        return "start, end, left, right, center or justify";
    case Property::white_space:
        return "normal, nowrap, pre, pre-wrap or pre-line";
    case Property::text_overflow:
        return "clip or ellipsis";
    case Property::pointer_events:
        return "auto or none";
    case Property::text_shadow:
        return "none, or shadows of 2 or 3 lengths and a color, separated by commas";
    case Property::overflow_x:
    case Property::overflow_y:
        return "visible, hidden, clip, scroll or auto";
    case Property::font:
        return "a style and a weight, a size, '/' and a line height, and font families";
    case Property::overflow:
        return "1 or 2 values of visible, hidden, clip, scroll or auto";
    case Property::display:
        return "inline, block, inline-block, flex, inline-flex, grid, inline-grid or none";
    case Property::box_sizing:
        return "content-box or border-box";
    case Property::width:
    case Property::height:
    case Property::min_width:
    case Property::min_height:
    case Property::inline_size:
    case Property::block_size:
    case Property::min_inline_size:
    case Property::min_block_size:
        return "auto, min-content, max-content, fit-content, or a length or percentage of 0 or "
               "more";
    case Property::max_width:
    case Property::max_height:
    case Property::max_inline_size:
    case Property::max_block_size:
        return "none, min-content, max-content, fit-content, or a length or percentage of 0 or "
               "more";
    case Property::aspect_ratio:
        return "auto, a ratio such as 16 / 9, or both";
    case Property::margin_top:
    case Property::margin_right:
    case Property::margin_bottom:
    case Property::margin_left:
    case Property::top:
    case Property::right:
    case Property::bottom:
    case Property::left:
    case Property::margin_block_start:
    case Property::margin_inline_end:
    case Property::margin_block_end:
    case Property::margin_inline_start:
    case Property::inset_block_start:
    case Property::inset_inline_end:
    case Property::inset_block_end:
    case Property::inset_inline_start:
        return "a length, a percentage or auto";
    case Property::position:
        return "static, relative or absolute";
    case Property::z_index:
        return "auto or an integer";
    case Property::padding_top:
    case Property::padding_right:
    case Property::padding_bottom:
    case Property::padding_left:
    case Property::padding_block_start:
    case Property::padding_inline_end:
    case Property::padding_block_end:
    case Property::padding_inline_start:
        return "a length or percentage of 0 or more";
    case Property::border_top_width:
    case Property::border_right_width:
    case Property::border_bottom_width:
    case Property::border_left_width:
    case Property::border_block_start_width:
    case Property::border_inline_end_width:
    case Property::border_block_end_width:
    case Property::border_inline_start_width:
        return "thin, medium, thick, or a length of 0 or more";
    case Property::border_top_style:
    case Property::border_right_style:
    case Property::border_bottom_style:
    case Property::border_left_style:
    case Property::border_block_start_style:
    case Property::border_inline_end_style:
    case Property::border_block_end_style:
    case Property::border_inline_start_style:
        return "a border style such as none or solid";
    case Property::border_top_color:
    case Property::border_right_color:
    case Property::border_bottom_color:
    case Property::border_left_color:
    case Property::border_block_start_color:
    case Property::border_inline_end_color:
    case Property::border_block_end_color:
    case Property::border_inline_start_color:
        return color_values;
    case Property::flex_direction:
        return "row, row-reverse, column or column-reverse";
    case Property::flex_wrap:
        return "nowrap, wrap or wrap-reverse";
    case Property::flex_grow:
    case Property::flex_shrink:
        return "a number of 0 or more";
    case Property::flex_basis:
        return "auto, content, or a length or percentage of 0 or more";
    case Property::row_gap:
    case Property::column_gap:
    case Property::grid_row_gap:
    case Property::grid_column_gap:
        return "normal, or a length or percentage of 0 or more";
    case Property::justify_content:
        return "a value such as flex-start, center or space-between";
    case Property::align_items:
    case Property::align_self:
    case Property::justify_items:
    case Property::justify_self:
        return "a value such as stretch, flex-start or center";
    case Property::place_items:
    case Property::place_self:
        return "1 or 2 values such as stretch, start or center";
    case Property::place_content:
        return "1 or 2 values such as stretch, center or space-between";
    case Property::grid_template_columns:
    case Property::grid_template_rows:
        return "none, or up to 1000 sizes: a length, a percentage, fr, auto, min-content, "
               "max-content, minmax(), fit-content(), or repeat() with a number, auto-fill or "
               "auto-fit";
    case Property::grid_auto_columns:
    case Property::grid_auto_rows:
        return "sizes: a length, a percentage, fr, auto, min-content, max-content, minmax() or "
               "fit-content()";
    case Property::grid_auto_flow:
        return "row, column, dense, or dense and one of the two others";
    case Property::grid_template:
        return "none, or the sizes of the rows, '/' and the sizes of the columns";
    case Property::grid_row_start:
    case Property::grid_row_end:
    case Property::grid_column_start:
    case Property::grid_column_end:
        return "auto, a line number from 1 to 1000 or from -1 to -1000, or span and a number "
               "from 1 to 1000";
    case Property::grid_row:
    case Property::grid_column:
        return "1 or 2 values with '/' between them: auto, a line number from 1 to 1000 or from "
               "-1 to -1000, or span and a number from 1 to 1000";
    case Property::grid_area:
        return "1 to 4 values with '/' between them: auto, a line number from 1 to 1000 or from "
               "-1 to -1000, or span and a number from 1 to 1000";
    case Property::align_content:
        return "a value such as stretch, flex-start or space-between";
    case Property::background_color:
        return color_values;
    case Property::accent_color:
        return auto_or_color_values;
    case Property::rk_nav_up:
    case Property::rk_nav_down:
    case Property::rk_nav_left:
    case Property::rk_nav_right:
        return "auto or an id such as #start";
    case Property::border_top_left_radius:
    case Property::border_top_right_radius:
    case Property::border_bottom_right_radius:
    case Property::border_bottom_left_radius:
    case Property::border_start_start_radius:
    case Property::border_start_end_radius:
    case Property::border_end_end_radius:
    case Property::border_end_start_radius:
        return "1 or 2 lengths or percentages of 0 or more";
    case Property::border_radius:
        return "1 to 4 lengths or percentages of 0 or more, and '/' and 1 to 4 more";
    case Property::box_shadow:
        return "none, or shadows of inset, 2 to 4 lengths and a color, separated by commas";
    case Property::background_image:
        return "none, url(), linear-gradient() or radial-gradient()";
    case Property::opacity:
        return "a number or a percentage";
    case Property::transform:
        return "none, or translate(), scale() and rotate() functions and their X and Y forms";
    case Property::transform_origin:
        return "1 or 2 lengths, percentages or keywords such as left and top";
    case Property::background_size:
        return "cover, contain, or 1 or 2 sizes of auto or a length or percentage";
    case Property::background_position:
        return "1 or 2 lengths, percentages or keywords such as left and top";
    case Property::background_repeat:
        return "repeat, no-repeat, repeat-x or repeat-y";
    case Property::background:
        return "a color, an image such as url() or linear-gradient(), a position, '/' and a size, "
               "and a repeat such as no-repeat, each one at most once";
    case Property::rk_nine_slice:
        return "none, or url() and 1 to 4 numbers of 0 or more";
    case Property::rk_sound_hover:
    case Property::rk_sound_focus:
    case Property::rk_sound_press:
    case Property::rk_sound_click:
    case Property::rk_sound_back:
    case Property::rk_sound_input:
        return "none, or a sound name in quotes such as \"ui_move\", with no backslash";
    case Property::margin:
    case Property::inset:
        return "1 to 4 lengths, percentages or auto";
    case Property::padding:
        return "1 to 4 lengths or percentages of 0 or more";
    case Property::margin_inline:
    case Property::margin_block:
    case Property::inset_inline:
    case Property::inset_block:
        return "1 or 2 lengths, percentages or auto";
    case Property::padding_inline:
    case Property::padding_block:
        return "1 or 2 lengths or percentages of 0 or more";
    case Property::border:
    case Property::border_top:
    case Property::border_right:
    case Property::border_bottom:
    case Property::border_left:
    case Property::border_block_start:
    case Property::border_inline_end:
    case Property::border_block_end:
    case Property::border_inline_start:
    case Property::border_inline:
    case Property::border_block:
        return "a width, a style and a color, each one at most once";
    case Property::border_width:
        return "1 to 4 border widths";
    case Property::border_style:
        return "1 to 4 border styles";
    case Property::border_color:
        return "1 to 4 colors";
    case Property::border_inline_width:
    case Property::border_block_width:
        return "1 or 2 border widths";
    case Property::border_inline_style:
    case Property::border_block_style:
        return "1 or 2 border styles";
    case Property::border_inline_color:
    case Property::border_block_color:
        return "1 or 2 colors";
    case Property::flex:
        return "none, auto, or a grow factor, a shrink factor and a basis";
    case Property::flex_flow:
        return "a flex direction and a flex wrap, each one at most once";
    case Property::gap:
    case Property::grid_gap:
        return "normal, or 1 or 2 lengths or percentages of 0 or more";
    case Property::transition_property:
        return "none, all, or property names separated by commas";
    case Property::transition_duration:
        return "times of 0 or more in s or ms, separated by commas";
    case Property::transition_timing_function:
        return "timing functions such as ease, linear, cubic-bezier(), steps() or linear() "
               "with up to 128 points, separated by commas";
    case Property::transition_delay:
        return "times in s or ms, separated by commas";
    case Property::transition:
        return "transitions of a property, a duration, a timing function and a delay, "
               "separated by commas";
    case Property::animation_name:
        return "none, or names of @keyframes rules, separated by commas";
    case Property::animation_duration:
        return "times of 0 or more in s or ms, separated by commas";
    case Property::animation_timing_function:
        return "timing functions such as ease, linear, cubic-bezier(), steps() or linear() "
               "with up to 128 points, separated by commas";
    case Property::animation_delay:
        return "times in s or ms, separated by commas";
    case Property::animation_iteration_count:
        return "infinite, or numbers of 0 or more, separated by commas";
    case Property::animation_direction:
        return "normal, reverse, alternate or alternate-reverse, separated by commas";
    case Property::animation_fill_mode:
        return "none, forwards, backwards or both, separated by commas";
    case Property::animation_play_state:
        return "running or paused, separated by commas";
    case Property::animation:
        return "animations of the name of an @keyframes rule, a duration, a timing function, a "
               "delay, a count or infinite, a direction, a fill mode and a play state, "
               "separated by commas";
    }
    return {};
}

namespace {

// Sets the start and the end of two logical sides from 1 or 2 values. Each
// value has the form of a value of the longhand of its side.
std::expected<void, ValueResult> apply_two_sides(Property property, const Components& parts,
                                                 const ValueContext& context,
                                                 Style& style) noexcept {
    const std::span<const Property> sides = longhands_of(property);
    if (parts.size() > sides.size()) {
        return std::unexpected(ValueResult::invalid);
    }
    for (std::size_t side = 0; side < sides.size(); ++side) {
        const std::size_t part = side < parts.size() ? side : 0;
        if (const std::expected<void, ValueResult> applied =
                apply_longhand(sides[side], parts.only(part), context, style);
            !applied) {
            return applied;
        }
    }
    return {};
}

// place-items, place-self and place-content: the align property, then the
// justify property. One value is for both.
std::expected<void, ValueResult> apply_place(Property property, const Components& parts,
                                             const ValueContext& context, Style& style) noexcept {
    const std::span<const Property> sides = longhands_of(property);
    // A value has 1 or 2 words, as "first baseline".
    constexpr std::size_t max_words = 2;
    for (std::size_t words = std::min(parts.size(), max_words); words > 0; --words) {
        const Components first = parts.only(0, words);
        if (const std::expected<void, ValueResult> applied =
                apply_longhand(sides[0], first, context, style);
            !applied) {
            continue;
        }
        if (words < parts.size()) {
            return apply_longhand(sides[1], parts.only(words, parts.size() - words), context,
                                  style);
        }
        if (property == Property::place_content &&
            (style.align_content == Alignment::baseline ||
             style.align_content == Alignment::last_baseline)) {
            style.justify_content = Alignment::start;
            return {};
        }
        return apply_longhand(sides[1], first, context, style);
    }
    return std::unexpected(ValueResult::invalid);
}

std::expected<void, ValueResult> apply_any_value(Property property, std::span<const Token> value,
                                                 const ValueContext& context,
                                                 Style& style) noexcept {
    // Lists with commas can have more parts than Components holds.
    switch (property) {
    case Property::font_family:
        return apply_font_family(value, style);
    case Property::text_shadow:
        return apply_text_shadow(value, context, style);
    case Property::box_shadow:
        return apply_box_shadow(value, context, style);
    case Property::background_image:
        return apply_background_image(value, context, style);
    case Property::transform:
        return apply_transform(value, context, style);
    case Property::rk_nine_slice:
        return apply_nine_slice(value, context, style);
    case Property::rk_sound_hover:
    case Property::rk_sound_focus:
    case Property::rk_sound_press:
    case Property::rk_sound_click:
    case Property::rk_sound_back:
    case Property::rk_sound_input: {
        // The cascade keeps the name in the sound names of the computed
        // styles: here the value is only checked.
        const std::expected<std::string_view, ValueResult> name = parse_sound_name(value);
        if (!name) {
            return std::unexpected(name.error());
        }
        return {};
    }
    case Property::transition_property:
    case Property::transition_duration:
    case Property::transition_timing_function:
    case Property::transition_delay:
    case Property::transition:
        return apply_transition(property, value, style);
    case Property::animation_name:
    case Property::animation_duration:
    case Property::animation_timing_function:
    case Property::animation_delay:
    case Property::animation_iteration_count:
    case Property::animation_direction:
    case Property::animation_fill_mode:
    case Property::animation_play_state:
    case Property::animation:
        return apply_animation(property, value, style);
    case Property::grid_template_columns:
    case Property::grid_template_rows:
    case Property::grid_auto_columns:
    case Property::grid_auto_rows:
        return apply_tracks(property, value, context, style);
    case Property::grid_row_start:
    case Property::grid_row_end:
    case Property::grid_column_start:
    case Property::grid_column_end:
        return use_value(parse_grid_line(value), grid_line(style, property));
    case Property::grid_row:
    case Property::grid_column:
    case Property::grid_area:
        return apply_grid_lines(property, value, style);
    case Property::grid_template:
        return apply_grid_template(value, context, style);
    case Property::border_radius:
        return apply_border_radius(value, context, style);
    case Property::background:
        return apply_background(value, context, style);
    case Property::font:
        return apply_font(value, context, style);
    default:
        break;
    }
    Components parts;
    if (!parts.split(value) || parts.size() == 0) {
        return std::unexpected(ValueResult::invalid);
    }
    if (!is_shorthand(property)) {
        return apply_longhand(property, parts, context, style);
    }
    const bool two_sides =
        property >= Property::margin_inline && property <= Property::border_block_color;
    const bool is_place = property >= Property::place_items && property <= Property::place_content;
    if (two_sides) {
        return apply_two_sides(property, parts, context, style);
    }
    if (is_place) {
        return apply_place(property, parts, context, style);
    }
    return apply_shorthand(property, parts, context, style);
}

} // namespace

std::expected<void, ValueResult> apply_value(Property property, std::span<const Token> value,
                                             const ValueContext& context, Style& style) noexcept {
    const std::expected<void, ValueResult> applied =
        apply_any_value(physical_property(property), value, context, style);
    if (!applied) {
        return applied;
    }
    for (const Property longhand : longhands_of(property)) {
        if (longhand >= Property::border_top_style && longhand <= Property::border_left_style &&
            !is_drawn_border_style(
                std::span(style.border_style)[offset_from(longhand, Property::border_top_style)])) {
            return std::unexpected(ValueResult::border_style_as_solid);
        }
    }
    return {};
}

bool has_word(std::span<const Token> value, std::string_view word) noexcept {
    for (std::size_t index = 0; index < value.size();) {
        if (is_ident(value[index], word)) {
            return true;
        }
        index = opens_block(value[index].type) ? block_end(value, index) : index + 1;
    }
    return false;
}

const Length* length_value(Property property, const Style& style) noexcept {
    return length_slot(property, style);
}

Length* length_value(Property property, Style& style) noexcept {
    return length_slot(property, style);
}

void resolve_mixes(ColorMixResolver& mixes, Style& style) noexcept {
    if (mixes.empty()) {
        return;
    }
    const auto resolve = [&](std::uint16_t mix, Color& color) noexcept {
        if (mix != 0) {
            color = mixes.resolve(mix, style.color);
        }
    };
    resolve(style.background_mix, style.background_color);
    resolve(style.accent_mix, style.accent_color);
    for (ColorValue& border : style.border_color) {
        resolve(border.mix, border.color);
    }
    for (TextShadow& shadow : std::span(style.text_shadows).first(style.text_shadow_count)) {
        resolve(shadow.color.mix, shadow.color.color);
    }
    for (BoxShadow& shadow : std::span(style.box_shadows).first(style.box_shadow_count)) {
        resolve(shadow.color.mix, shadow.color.color);
    }
    Image& image = style.background_image;
    for (GradientStop& stop : std::span(image.stops).first(image.stop_count)) {
        resolve(stop.color.mix, stop.color.color);
    }
}

void copy_inherited_values(const Style& from, Style& target) noexcept {
    target.font_size = from.font_size;
    target.color = from.color;
    target.font_families = from.font_families;
    target.font_family_count = from.font_family_count;
    target.font_weight = from.font_weight;
    target.font_style = from.font_style;
    target.line_height = from.line_height;
    target.letter_spacing = from.letter_spacing;
    target.text_align = from.text_align;
    target.white_space = from.white_space;
    target.text_shadows = from.text_shadows;
    target.text_shadow_count = from.text_shadow_count;
    target.pointer_events = from.pointer_events;
    target.accent_color = from.accent_color;
    target.accent_mix = from.accent_mix;
    target.accent_color_auto = from.accent_color_auto;
}

void copy_value(Property property, const Style& from, Style& target) noexcept {
    if (Length* length = length_slot(property, target); length != nullptr) {
        *length = *length_slot(property, from);
        return;
    }
    const auto side_of = [property](Property first) noexcept {
        return offset_from(property, first);
    };
    switch (property) {
    case Property::font_size:
        target.font_size = from.font_size;
        return;
    case Property::color:
        target.color = from.color;
        return;
    case Property::font_family:
        target.font_families = from.font_families;
        target.font_family_count = from.font_family_count;
        return;
    case Property::font_weight:
        target.font_weight = from.font_weight;
        return;
    case Property::font_style:
        target.font_style = from.font_style;
        return;
    case Property::line_height:
        target.line_height = from.line_height;
        return;
    case Property::letter_spacing:
        target.letter_spacing = from.letter_spacing;
        return;
    case Property::text_align:
        target.text_align = from.text_align;
        return;
    case Property::white_space:
        target.white_space = from.white_space;
        return;
    case Property::pointer_events:
        target.pointer_events = from.pointer_events;
        return;
    case Property::text_overflow:
        target.text_overflow = from.text_overflow;
        return;
    case Property::text_shadow:
        target.text_shadows = from.text_shadows;
        target.text_shadow_count = from.text_shadow_count;
        return;
    case Property::overflow_x:
        target.overflow_x = from.overflow_x;
        return;
    case Property::overflow_y:
        target.overflow_y = from.overflow_y;
        return;
    case Property::display:
        target.display = from.display;
        return;
    case Property::box_sizing:
        target.box_sizing = from.box_sizing;
        return;
    case Property::position:
        target.position = from.position;
        return;
    case Property::z_index:
        target.z_index = from.z_index;
        target.z_index_auto = from.z_index_auto;
        return;
    case Property::border_top_width:
    case Property::border_right_width:
    case Property::border_bottom_width:
    case Property::border_left_width: {
        const std::size_t side = side_of(Property::border_top_width);
        std::span(target.border_widths)[side] = std::span(from.border_widths)[side];
        return;
    }
    case Property::border_top_style:
    case Property::border_right_style:
    case Property::border_bottom_style:
    case Property::border_left_style: {
        const std::size_t side = side_of(Property::border_top_style);
        std::span(target.border_style)[side] = std::span(from.border_style)[side];
        return;
    }
    case Property::border_top_color:
    case Property::border_right_color:
    case Property::border_bottom_color:
    case Property::border_left_color: {
        const std::size_t side = side_of(Property::border_top_color);
        std::span(target.border_color)[side] = std::span(from.border_color)[side];
        return;
    }
    case Property::flex_direction:
        target.flex_direction = from.flex_direction;
        return;
    case Property::flex_wrap:
        target.flex_wrap = from.flex_wrap;
        return;
    case Property::flex_grow:
        target.flex_grow = from.flex_grow;
        return;
    case Property::flex_shrink:
        target.flex_shrink = from.flex_shrink;
        return;
    case Property::justify_content:
        target.justify_content = from.justify_content;
        return;
    case Property::align_items:
        target.align_items = from.align_items;
        return;
    case Property::align_self:
        target.align_self = from.align_self;
        return;
    case Property::align_content:
        target.align_content = from.align_content;
        return;
    case Property::justify_items:
        target.justify_items = from.justify_items;
        return;
    case Property::justify_self:
        target.justify_self = from.justify_self;
        return;
    case Property::grid_auto_flow:
        target.grid_auto_flow = from.grid_auto_flow;
        return;
    case Property::grid_template_columns:
    case Property::grid_template_rows:
    case Property::grid_auto_columns:
    case Property::grid_auto_rows: {
        const std::size_t list = side_of(Property::grid_template_columns);
        std::span(target.tracks)[list] = std::span(from.tracks)[list];
        return;
    }
    case Property::grid_row_start:
    case Property::grid_row_end:
    case Property::grid_column_start:
    case Property::grid_column_end:
        grid_line(target, property) = grid_line(from, property);
        return;
    case Property::aspect_ratio:
        target.aspect_ratio = from.aspect_ratio;
        return;
    case Property::background_color:
        target.background_color = from.background_color;
        target.background_mix = from.background_mix;
        return;
    case Property::accent_color:
        target.accent_color = from.accent_color;
        target.accent_mix = from.accent_mix;
        target.accent_color_auto = from.accent_color_auto;
        return;
    case Property::rk_nav_up:
    case Property::rk_nav_down:
    case Property::rk_nav_left:
    case Property::rk_nav_right:
        nav_target(target, property) = nav_target(from, property);
        return;
    case Property::border_top_left_radius:
    case Property::border_top_right_radius:
    case Property::border_bottom_right_radius:
    case Property::border_bottom_left_radius: {
        const std::size_t corner = side_of(Property::border_top_left_radius);
        std::span(target.radii)[corner] = std::span(from.radii)[corner];
        return;
    }
    case Property::box_shadow:
        target.box_shadows = from.box_shadows;
        target.box_shadow_count = from.box_shadow_count;
        return;
    case Property::background_image:
        target.background_image = from.background_image;
        return;
    case Property::opacity:
        target.opacity = from.opacity;
        return;
    case Property::transform:
        target.transforms = from.transforms;
        target.transform_count = from.transform_count;
        return;
    case Property::transform_origin:
        target.transform_origin = from.transform_origin;
        return;
    case Property::background_size:
        target.background_size = from.background_size;
        return;
    case Property::background_position:
        target.background_position = from.background_position;
        return;
    case Property::background_repeat:
        target.background_repeat = from.background_repeat;
        return;
    case Property::rk_nine_slice:
        target.nine_slice = from.nine_slice;
        return;
    case Property::rk_sound_hover:
    case Property::rk_sound_focus:
    case Property::rk_sound_press:
    case Property::rk_sound_click:
    case Property::rk_sound_back:
    case Property::rk_sound_input: {
        const std::size_t event = sound_event_of(property);
        std::span(target.sounds)[event] = std::span(from.sounds)[event];
        return;
    }
    case Property::transition_property:
    case Property::transition_duration:
    case Property::transition_timing_function:
    case Property::transition_delay: {
        const std::size_t index = side_of(Property::transition_property);
        std::span(target.transitions)[index] = std::span(from.transitions)[index];
        return;
    }
    case Property::animation_name:
    case Property::animation_duration:
    case Property::animation_timing_function:
    case Property::animation_delay:
    case Property::animation_iteration_count:
    case Property::animation_direction:
    case Property::animation_fill_mode:
    case Property::animation_play_state: {
        const std::size_t index = side_of(Property::animation_name);
        std::span(target.animations)[index] = std::span(from.animations)[index];
        return;
    }
    default:
        return;
    }
}

std::string_view keyword_name(Display value) noexcept {
    switch (value) {
    case Display::inline_level:
        return "inline";
    case Display::inline_block:
        return "inline-block";
    case Display::block:
        return "block";
    case Display::flex:
        return "flex";
    case Display::inline_flex:
        return "inline-flex";
    case Display::grid:
        return "grid";
    case Display::inline_grid:
        return "inline-grid";
    case Display::none:
        return "none";
    }
    return {};
}

namespace {

template <class T, std::size_t Count>
std::string_view name_of(T value,
                         const std::array<std::pair<std::string_view, T>, Count>& words) noexcept {
    for (const auto& [name, word] : words) {
        if (word == value) {
            return name;
        }
    }
    return {};
}

} // namespace

std::string_view keyword_name(FontStyle value) noexcept {
    return name_of(value, font_style_words);
}

std::string_view keyword_name(TextAlign value) noexcept {
    return name_of(value, text_align_words);
}

std::string_view keyword_name(WhiteSpace value) noexcept {
    return name_of(value, white_space_words);
}

std::string_view keyword_name(TextOverflow value) noexcept {
    return name_of(value, text_overflow_words);
}

std::string_view keyword_name(PointerEvents value) noexcept {
    return name_of(value, pointer_events_words);
}

std::string_view keyword_name(Overflow value) noexcept {
    return name_of(value, overflow_words);
}

std::string_view keyword_name(Positioning value) noexcept {
    return name_of(value, positioning_words);
}

namespace {

// The letters of a family name: the content of a string, or the identifiers
// of a name with no quotes with one space between them.
class FamilyLetters {
  public:
    explicit FamilyLetters(const FontFamily& family) noexcept : words_(family.name_words()) {}

    // The next letter, or false at the end of the name.
    bool next(char& out) noexcept {
        while (word_ < words_.size()) {
            const std::string_view word = words_[word_];
            if (letter_ < word.size()) {
                out = word[letter_++];
                return true;
            }
            ++word_;
            letter_ = 0;
            if (word_ < words_.size()) {
                out = ' ';
                return true;
            }
        }
        return false;
    }

  private:
    std::span<const std::string_view> words_;
    std::size_t word_ = 0;
    std::size_t letter_ = 0;
};

} // namespace

bool same_family_name(const FontFamily& family, std::string_view name) noexcept {
    FontFamily other;
    other.words[0] = name;
    other.word_count = 1;
    other.quoted = true;
    return same_family_name(family, other);
}

bool same_family_name(const FontFamily& first, const FontFamily& second) noexcept {
    FamilyLetters first_letters(first);
    FamilyLetters second_letters(second);
    char first_letter = 0;
    char second_letter = 0;
    while (true) {
        const bool first_more = first_letters.next(first_letter);
        const bool second_more = second_letters.next(second_letter);
        if (!first_more || !second_more) {
            return first_more == second_more;
        }
        if (to_ascii_lower(first_letter) != to_ascii_lower(second_letter)) {
            return false;
        }
    }
}

bool is_generic_family(const FontFamily& family) noexcept {
    return !family.quoted && family.word_count == 1 &&
           detail::is_generic_family_word(family.words[0]);
}

std::string_view keyword_name(RadialSize value) noexcept {
    for (const auto& [name, size] : radial_size_words) {
        if (size == value) {
            return name;
        }
    }
    return {};
}

std::string_view repeat_name(std::array<bool, 2> repeat) noexcept {
    if (repeat[0] && repeat[1]) {
        return "repeat";
    }
    if (repeat[0]) {
        return "repeat-x";
    }
    return repeat[1] ? "repeat-y" : "no-repeat";
}

std::string_view keyword_name(BoxSizing value) noexcept {
    return value == BoxSizing::border_box ? "border-box" : "content-box";
}

std::string_view keyword_name(BorderStyle value) noexcept {
    for (const auto& [name, style] : border_style_words) {
        if (style == value) {
            return name;
        }
    }
    return {};
}

std::string_view keyword_name(FlexDirection value) noexcept {
    for (const auto& [name, direction] : flex_direction_words) {
        if (direction == value) {
            return name;
        }
    }
    return {};
}

std::string_view keyword_name(FlexWrap value) noexcept {
    for (const auto& [name, wrap] : flex_wrap_words) {
        if (wrap == value) {
            return name;
        }
    }
    return {};
}

std::string_view keyword_name(GridAutoFlow value) noexcept {
    switch (value) {
    case GridAutoFlow::row:
        return "row";
    case GridAutoFlow::column:
        return "column";
    case GridAutoFlow::row_dense:
        return "dense";
    case GridAutoFlow::column_dense:
        return "column dense";
    }
    return {};
}

std::string_view keyword_name(Alignment value) noexcept {
    switch (value) {
    case Alignment::auto_value:
        return "auto";
    case Alignment::last_baseline:
        return "last baseline";
    case Alignment::self_start:
        return "self-start";
    case Alignment::self_end:
        return "self-end";
    default:
        break;
    }
    for (const auto& [name, alignment] : justify_content_words) {
        if (alignment == value) {
            return name;
        }
    }
    return "baseline";
}

std::size_t list_item_count(const ListTokens& value) noexcept {
    const std::span<const Token> tokens = value.tokens();
    std::size_t count = 0;
    for (std::size_t position = 0; position < tokens.size() || count == 0;) {
        (void)next_argument(tokens, position);
        ++count;
    }
    return count;
}

namespace {

// The tokens of the item `index` of a value with tokens.
std::span<const Token> item_at(const ListTokens& value, std::size_t index) noexcept {
    std::size_t position = 0;
    std::span<const Token> item;
    for (std::size_t number = 0; number <= index; ++number) {
        item = next_item(value.tokens(), position);
    }
    return item;
}

} // namespace

bool is_reserved_animation_name(std::string_view name) noexcept {
    return is_reserved_name(name) || equals_ignoring_ascii_case(name, "none");
}

std::string_view keyframes_name(const Token& token) noexcept {
    // The tokenizer keeps the escapes of a string, so a name with a
    // backslash would not be the name that the author sees.
    const bool is_string = token.type == TokenType::string && !token.value.contains('\\');
    const bool is_name = token.type == TokenType::ident && !is_reserved_animation_name(token.value);
    return is_string || is_name ? token.value : std::string_view();
}

AnimationItem read_animation_item(const ListTokens& value, Property longhand, std::size_t index,
                                  LinearPoints* points) noexcept {
    if (value.tokens().empty()) {
        return AnimationItem{};
    }
    const std::expected<AnimationItem, ValueResult> read = read_any_animation_item(
        value.shorthand ? Property::animation : longhand, item_at(value, index), points);
    return read ? *read : AnimationItem{};
}

TransitionItem read_transition_item(const ListTokens& value, Property longhand, std::size_t index,
                                    LinearPoints* points) noexcept {
    if (value.tokens().empty()) {
        return TransitionItem{};
    }
    const std::span<const Token> item = item_at(value, index);
    const std::expected<TransitionItem, ValueResult> read =
        read_any_item(value.shorthand ? Property::transition : longhand, item, points);
    if (!read) {
        return TransitionItem{};
    }
    // A longhand takes only its own part of a shorthand item.
    TransitionItem result;
    switch (longhand) {
    case Property::transition_property:
        result.target = read->target;
        break;
    case Property::transition_duration:
        result.duration = read->duration;
        break;
    case Property::transition_delay:
        result.delay = read->delay;
        break;
    default:
        result.easing = read->easing;
        break;
    }
    return result;
}

double resolve_length(Length length, double size, const LengthFormulas* formulas) noexcept {
    constexpr double hundred = 100.0;
    if (length.type == LengthType::formula) {
        return formulas == nullptr
                   ? 0.0
                   : formulas->resolve(length.formula, static_cast<double>(length.value), size,
                                       static_cast<double>(max_length));
    }
    if (length.type == LengthType::mixed) {
        return static_cast<double>(length.value) +
               (static_cast<double>(length.percent) * size / hundred);
    }
    return length.type == LengthType::percent ? static_cast<double>(length.value) * size / hundred
                                              : static_cast<double>(length.value);
}

ValueResult value_result(FormulaFailure failure) noexcept {
    switch (failure) {
    case FormulaFailure::out_of_memory:
        return ValueResult::out_of_memory;
    case FormulaFailure::full:
        return ValueResult::too_many_formulas;
    case FormulaFailure::too_complex:
        break;
    }
    return ValueResult::invalid;
}

void keep_formulas(const Style& style, LengthFormulas& formulas) noexcept {
    const auto keep = [&formulas](std::span<const Length> lengths) noexcept {
        for (const Length& length : lengths) {
            formulas.keep(length.formula);
        }
    };
    for (std::size_t number = 0; number < longhand_count; ++number) {
        if (const Length* length = length_value(static_cast<Property>(number), style);
            length != nullptr) {
            formulas.keep(length->formula);
        }
    }
    for (const CornerRadius& radius : style.radii) {
        formulas.keep(radius.horizontal.formula);
        formulas.keep(radius.vertical.formula);
    }
    keep(style.background_image.radii);
    keep(style.background_image.position.offsets);
    for (const GradientStop& stop :
         std::span(style.background_image.stops).first(style.background_image.stop_count)) {
        formulas.keep(stop.position.formula);
    }
    keep(style.background_size.lengths);
    keep(style.background_position.offsets);
    keep(style.transform_origin);
    for (const TransformFunction& function :
         std::span(style.transforms).first(style.transform_count)) {
        keep(function.offset);
    }
    for (const std::uint16_t list : style.tracks) {
        formulas.keep_tracks(list);
    }
}

MatrixParts matrix_of(const TransformFunction& function) noexcept {
    const SineCosine angle = sine_cosine(static_cast<double>(function.angle));
    const auto scale_x = static_cast<double>(function.factor[0]);
    const auto scale_y = static_cast<double>(function.factor[1]);
    const double shear = static_cast<double>(function.shear) * scale_y;
    // rotate(angle) times the matrix [scale_x, shear; 0, scale_y].
    return MatrixParts{
        .a = static_cast<float>(angle.cosine * scale_x),
        .b = static_cast<float>(angle.sine * scale_x),
        .c = static_cast<float>((angle.cosine * shear) - (angle.sine * scale_y)),
        .d = static_cast<float>((angle.sine * shear) + (angle.cosine * scale_y)),
        .e = function.offset[0].value,
        .f = function.offset[1].value,
    };
}

std::expected<std::string_view, ValueResult>
parse_sound_name(std::span<const Token> value) noexcept {
    const std::span<const Token> tokens = trim_white_space(value);
    if (tokens.size() != 1) {
        return std::unexpected(ValueResult::invalid);
    }
    const Token& token = tokens[0];
    if (is_ident(token, "none")) {
        return std::string_view();
    }
    // The tokenizer keeps the escapes of a string, so a name with a
    // backslash would not be the name that the author sees.
    if (token.type != TokenType::string || token.value.empty() || token.value.contains('\\')) {
        return std::unexpected(ValueResult::invalid);
    }
    return token.value;
}

std::string_view property_name(Property property) noexcept {
    for (const PropertyInfo& info : properties) {
        if (info.property == property) {
            return info.name;
        }
    }
    return {};
}

} // namespace rakit::ui
