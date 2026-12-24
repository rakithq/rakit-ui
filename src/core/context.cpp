#include "core/context.hpp"

#include "core/animations.hpp"
#include "core/array.hpp"
#include "core/binding.hpp"
#include "core/box_transform.hpp"
#include "core/cascade.hpp"
#include "core/color.hpp"
#include "core/css_parser.hpp"
#include "core/diagnostics.hpp"
#include "core/document.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/expression.hpp"
#include "core/font_face.hpp"
#include "core/form_controls.hpp"
#include "core/host_allocator.hpp"
#include "core/html_parser.hpp"
#include "core/inline_content.hpp"
#include "core/layout.hpp"
#include "core/length.hpp"
#include "core/length_formulas.hpp"
#include "core/listeners.hpp"
#include "core/math.hpp"
#include "core/models.hpp"
#include "core/paint_order.hpp"
#include "core/pixels.hpp"
#include "core/source_cursor.hpp"
#include "core/spatial_navigation.hpp"
#include "core/style.hpp"
#include "core/text_writer.hpp"
#include "core/transitions.hpp"
#include "core/user_agent_sheet.hpp"
#include "core/utf8.hpp"
#include "image/png.hpp"
#include "rakit_ui.h"
#include "text/font.hpp"
#include "text/glyph_atlas.hpp"
#include "text/sdf.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

// The largest font size in device px with coverage glyphs: the image of a
// larger glyph can be too large for an atlas page.
constexpr float max_bitmap_text_size = 256.0F;
// The pixel ratios that glyphs and box edges use. A larger ratio would make
// device px positions overflow, and a smaller one would put all text on one
// baseline.
constexpr float min_pixel_ratio = 0.25F;
constexpr float max_pixel_ratio = 256.0F;

// A spread or a margin changes a box on both sides of each axis.
constexpr float both_sides = 2.0F;

// True when two shape clips are the same, so that their quads can share a
// command.
bool same_shape(const rkui_command_clip& first, const rkui_command_clip& second) noexcept {
    const auto same_rect = [](const rkui_rect& one, const rkui_rect& two) noexcept {
        return one.x == two.x && one.y == two.y && one.width == two.width &&
               one.height == two.height;
    };
    return first.kind == second.kind && same_rect(first.shape.rect, second.shape.rect) &&
           std::ranges::equal(first.shape.radii, second.shape.radii) &&
           std::ranges::equal(first.to_shape, second.to_shape);
}

// False for a shadow that draws nothing: it has no color, or the box covers
// all of it. CSS frameworks give each box such shadows as placeholders.
bool is_visible(const BoxShadow& shadow, Color current) noexcept {
    const Color color = shadow.color.is_current ? current : shadow.color.color;
    return color.alpha != 0 &&
           (shadow.x != 0.0F || shadow.y != 0.0F || shadow.blur > 0.0F || shadow.spread > 0.0F);
}

bool has_visible_inset_shadow(const Style& style) noexcept {
    return std::ranges::any_of(std::span(style.box_shadows).first(style.box_shadow_count),
                               [&style](const BoxShadow& shadow) noexcept {
                                   return shadow.inset && is_visible(shadow, style.color);
                               });
}

// A corner radius of a shadow whose spread is `spread`: the radius grows by
// the spread, but a radius smaller than the spread grows less, so that a
// square corner stays square (CSS Backgrounds 3, section 7.1.1).
float spread_radius(float radius, float spread) noexcept {
    if (radius <= 0.0F) {
        return 0.0F;
    }
    float amount = spread;
    const float size = spread < 0.0F ? -spread : spread;
    if (radius < size) {
        const float ratio = (radius / size) - 1.0F;
        amount *= 1.0F + (ratio * ratio * ratio);
    }
    return std::max(radius + amount, 0.0F);
}

// The color of a gradient stop. A color hint gets half of each color stop
// next to it, with premultiplied alpha: the gradient is exact at the hint
// and at its two color stops, and linear between them (CSS Images 4 gives a
// curve there).
Color stop_color(const Image& image, std::size_t index, Color current) noexcept {
    const auto color_of = [&](const GradientStop& stop) noexcept {
        return stop.color.is_current ? current : stop.color.color;
    };
    const std::span<const GradientStop> stops = std::span(image.stops).first(image.stop_count);
    if (!stops[index].hint) {
        return color_of(stops[index]);
    }
    // A hint is never first or last, and has a color stop on each side.
    const Color before = color_of(stops[index - 1]);
    const Color after = color_of(stops[index + 1]);
    const unsigned alpha = before.alpha + after.alpha;
    if (alpha == 0) {
        return Color{.red = 0, .green = 0, .blue = 0, .alpha = 0};
    }
    // The average of the premultiplied colors, as straight alpha again.
    const auto channel = [&](std::uint8_t first, std::uint8_t second) noexcept {
        const unsigned sum = (unsigned{first} * before.alpha) + (unsigned{second} * after.alpha);
        return static_cast<std::uint8_t>((sum + (alpha / 2)) / alpha);
    };
    return Color{
        .red = channel(before.red, after.red),
        .green = channel(before.green, after.green),
        .blue = channel(before.blue, after.blue),
        .alpha = static_cast<std::uint8_t>((alpha + 1) / 2),
    };
}

// The line of a gradient in the box `tile`: the geometry of
// rkui_material_data, and the length in px of the line (linear) or of the
// horizontal radius (radial), which the stop positions in px use.
struct GradientLine {
    std::array<float, 4> geometry;
    double length;
};

GradientLine linear_gradient_line(const Image& image, const rkui_rect& tile) noexcept {
    const auto width = static_cast<double>(tile.width);
    const auto height = static_cast<double>(tile.height);
    double x_direction = 0.0;
    double y_direction = 0.0;
    if (image.to_sides != 0) {
        const auto sign = [&](std::uint8_t positive, std::uint8_t negative) noexcept {
            if ((image.to_sides & positive) != 0) {
                return 1.0;
            }
            return (image.to_sides & negative) != 0 ? -1.0 : 0.0;
        };
        x_direction = sign(to_right, to_left);
        y_direction = sign(to_bottom, to_top);
        if (x_direction != 0.0 && y_direction != 0.0) {
            // To a corner: at right angles to the line between the two other
            // corners, so that the middle of the gradient goes through them.
            x_direction *= height;
            y_direction *= width;
            const double size =
                square_root((x_direction * x_direction) + (y_direction * y_direction));
            if (size > 0.0) {
                x_direction /= size;
                y_direction /= size;
            }
        }
    } else {
        // 0deg goes to the top and 90deg to the right.
        const SineCosine angle = sine_cosine(static_cast<double>(image.angle));
        x_direction = angle.sine;
        y_direction = -angle.cosine;
    }
    const double length = (width * std::max(x_direction, -x_direction)) +
                          (height * std::max(y_direction, -y_direction));
    const double center_x = static_cast<double>(tile.x) + (width / 2.0);
    const double center_y = static_cast<double>(tile.y) + (height / 2.0);
    const double half_x = x_direction * length / 2.0;
    const double half_y = y_direction * length / 2.0;
    return GradientLine{
        .geometry =
            {
                static_cast<float>(center_x - half_x),
                static_cast<float>(center_y - half_y),
                static_cast<float>(center_x + half_x),
                static_cast<float>(center_y + half_y),
            },
        .length = length,
    };
}

GradientLine radial_gradient_line(const Image& image, const rkui_rect& tile,
                                  const LengthFormulas* formulas) noexcept {
    const auto width = static_cast<double>(tile.width);
    const auto height = static_cast<double>(tile.height);
    const auto place = [&](std::size_t axis, double size) noexcept {
        const double offset = resolve_length(image.position.offsets.at(axis), size, formulas);
        return image.position.from_end.at(axis) ? size - offset : offset;
    };
    const double center_x = static_cast<double>(tile.x) + place(0, width);
    const double center_y = static_cast<double>(tile.y) + place(1, height);
    const double left =
        std::max(center_x - static_cast<double>(tile.x), static_cast<double>(tile.x) - center_x);
    const double right = std::max(width - left, left - width);
    const double top =
        std::max(center_y - static_cast<double>(tile.y), static_cast<double>(tile.y) - center_y);
    const double bottom = std::max(height - top, top - height);
    const double closest_x = std::min(left, right);
    const double closest_y = std::min(top, bottom);
    const double farthest_x = std::max(left, right);
    const double farthest_y = std::max(top, bottom);
    // An ellipse through a corner keeps the ratio of its side size.
    constexpr double root_two = square_root(2.0);
    const bool circle = image.shape == RadialShape::circle;
    double radius_x = 0.0;
    double radius_y = 0.0;
    switch (image.size) {
    case RadialSize::lengths:
        // A calc() can be below 0: a radius is 0 then.
        radius_x = std::max(resolve_length(image.radii[0], width, formulas), 0.0);
        radius_y =
            circle ? radius_x : std::max(resolve_length(image.radii[1], height, formulas), 0.0);
        break;
    case RadialSize::closest_side:
        radius_x = circle ? std::min(closest_x, closest_y) : closest_x;
        radius_y = circle ? radius_x : closest_y;
        break;
    case RadialSize::farthest_side:
        radius_x = circle ? std::max(farthest_x, farthest_y) : farthest_x;
        radius_y = circle ? radius_x : farthest_y;
        break;
    case RadialSize::closest_corner:
        radius_x = circle ? square_root((closest_x * closest_x) + (closest_y * closest_y))
                          : closest_x * root_two;
        radius_y = circle ? radius_x : closest_y * root_two;
        break;
    case RadialSize::farthest_corner:
        radius_x = circle ? square_root((farthest_x * farthest_x) + (farthest_y * farthest_y))
                          : farthest_x * root_two;
        radius_y = circle ? radius_x : farthest_y * root_two;
        break;
    }
    return GradientLine{
        .geometry =
            {
                static_cast<float>(center_x),
                static_cast<float>(center_y),
                static_cast<float>(radius_x),
                static_cast<float>(radius_y),
            },
        .length = radius_x,
    };
}

// Gives each stop with no known offset its place between the known stops
// before and after it, at equal steps.
void share_space(std::span<double> offsets, std::span<const bool> known) noexcept {
    std::size_t previous = 0;
    for (std::size_t number = 1; number < offsets.size(); ++number) {
        if (!known[number]) {
            continue;
        }
        const double start = offsets[previous];
        const double step = (offsets[number] - start) / static_cast<double>(number - previous);
        for (std::size_t between = previous + 1; between < number; ++between) {
            offsets[between] = start + (step * static_cast<double>(between - previous));
        }
        previous = number;
    }
}

// The offsets of the color stops of a gradient on its line, with the rules of
// CSS Images 3, section 3.5.3: the first and last stops with no position go
// to the ends, a stop does not come before an earlier one, and the other
// stops with no position share the space between their neighbors.
std::array<float, max_gradient_stops> stop_offsets(const Image& image, double length,
                                                   const LengthFormulas* formulas) noexcept {
    constexpr double hundred = 100.0;
    const auto offset_of = [&](const GradientStop& stop) noexcept {
        if (stop.position.type == LengthType::percent) {
            return static_cast<double>(stop.position.value) / hundred;
        }
        return length > 0.0 ? resolve_length(stop.position, length, formulas) / length : 0.0;
    };
    // The color stops, with no hints: their indices in the stop list.
    std::array<std::size_t, max_gradient_stops> color_storage{};
    const std::span<std::size_t> colors(color_storage);
    std::size_t count = 0;
    for (std::size_t index = 0; index < image.stop_count; ++index) {
        if (!std::span(image.stops)[index].hint) {
            colors[count++] = index;
        }
    }
    std::array<double, max_gradient_stops> offset_storage{};
    std::array<bool, max_gradient_stops> known_storage{};
    const std::span<double> offsets(offset_storage);
    const std::span<bool> known(known_storage);
    double largest = 0.0;
    for (std::size_t number = 0; number < count; ++number) {
        const GradientStop& stop = std::span(image.stops)[colors[number]];
        double offset = 0.0;
        if (stop.has_position) {
            offset = offset_of(stop);
        } else if (number == 0 || number + 1 == count) {
            offset = number == 0 ? 0.0 : 1.0;
        } else {
            continue;
        }
        largest = number == 0 ? offset : std::max(largest, offset);
        offsets[number] = largest;
        known[number] = true;
    }
    share_space(offsets.first(count), known.first(count));
    // A hint stays between the color stops before and after it.
    std::array<float, max_gradient_stops> result{};
    std::size_t number = 0;
    for (std::size_t index = 0; index < image.stop_count; ++index) {
        const GradientStop& stop = std::span(image.stops)[index];
        if (!stop.hint) {
            result.at(index) = static_cast<float>(offsets[number++]);
            continue;
        }
        const double low = number > 0 ? offsets[number - 1] : 0.0;
        const double high = number < count ? offsets[number] : low;
        result.at(index) =
            static_cast<float>(std::clamp(offset_of(stop), low, std::max(low, high)));
    }
    return result;
}

// The rectangle of one copy of a background image of `width` x `height` px
// in a box: its size from background-size and its place from
// background-position, in the padding box (CSS Backgrounds 3, sections 3.6
// and 3.9).
rkui_rect background_tile(const LayoutBox& box, const Style& style, float width,
                          float height) noexcept {
    const rkui_rect area{
        .x = box.x + box.border.left,
        .y = box.y + box.border.top,
        .width = box.width - box.border.left - box.border.right,
        .height = box.height - box.border.top - box.border.bottom,
    };
    const BackgroundSize& size = style.background_size;
    float tile_width = width;
    float tile_height = height;
    if (size.kind != BackgroundSizeKind::lengths && width > 0.0F && height > 0.0F) {
        const float horizontal = area.width / width;
        const float vertical = area.height / height;
        const float scale = size.kind == BackgroundSizeKind::cover ? std::max(horizontal, vertical)
                                                                   : std::min(horizontal, vertical);
        tile_width = width * scale;
        tile_height = height * scale;
    } else if (size.kind == BackgroundSizeKind::lengths) {
        const bool auto_width = size.lengths[0].is_auto();
        const bool auto_height = size.lengths[1].is_auto();
        if (!auto_width) {
            tile_width = static_cast<float>(std::max(
                resolve_length(size.lengths[0], static_cast<double>(area.width), style.formulas),
                0.0));
        }
        if (!auto_height) {
            tile_height = static_cast<float>(std::max(
                resolve_length(size.lengths[1], static_cast<double>(area.height), style.formulas),
                0.0));
        }
        // One auto size keeps the aspect ratio of the image.
        if (auto_width != auto_height && width > 0.0F && height > 0.0F) {
            if (auto_height) {
                tile_height = tile_width * height / width;
            } else {
                tile_width = tile_height * width / height;
            }
        }
    }
    // A percentage of the position is a part of the free space. An offset
    // from the right or bottom side is the free space less the offset.
    const auto place = [&](std::size_t axis, float free) noexcept {
        const auto offset = static_cast<float>(resolve_length(
            style.background_position.offsets.at(axis), static_cast<double>(free), style.formulas));
        return style.background_position.from_end.at(axis) ? free - offset : offset;
    };
    return rkui_rect{
        .x = area.x + place(0, area.width - tile_width),
        .y = area.y + place(1, area.height - tile_height),
        .width = tile_width,
        .height = tile_height,
    };
}

// The element whose background color fills the viewport: the html root
// element, or its body element when the root has a transparent background.
// no_node when neither has a background color.
NodeIndex canvas_node(const Document& document) noexcept {
    const std::span<const Node> nodes = document.dom().nodes();
    const std::span<const Style> styles = document.styles();
    NodeIndex root = 0;
    while (root < nodes.size() &&
           (nodes[root].parent != no_node || nodes[root].kind != NodeKind::element)) {
        ++root;
    }
    // A browser always has an html root. A document with other top-level
    // elements has no canvas element.
    if (root == nodes.size() || nodes[root].name_or_text != "html") {
        return no_node;
    }
    if (styles[root].background_color.alpha != 0) {
        return root;
    }
    for (NodeIndex child = nodes[root].first_child; child != no_node;
         child = nodes[child].next_sibling) {
        if (nodes[child].kind == NodeKind::element && nodes[child].name_or_text == "body") {
            return styles[child].background_color.alpha != 0 ? child : no_node;
        }
    }
    return no_node;
}

// The images of a node of a document, or none before its first image pass.
Document::NodeImages images_of(const Document& document, NodeIndex node) noexcept {
    const std::span<const Document::NodeImages> images = document.node_images();
    return node < images.size() ? images[node] : Document::NodeImages{};
}

// Gives a value back its old value at the end of a scope.
template <class T> class RestoreValue {
  public:
    explicit RestoreValue(T& value) noexcept : value_(value), saved_(value) {}
    RestoreValue(const RestoreValue&) = delete;
    RestoreValue& operator=(const RestoreValue&) = delete;
    RestoreValue(RestoreValue&&) = delete;
    RestoreValue& operator=(RestoreValue&&) = delete;
    ~RestoreValue() { value_ = saved_; }

  private:
    T& value_;
    T saved_;
};

// The border box of a layout box as a rectangle for spatial navigation.
NavRect border_rect(const LayoutBox& box) noexcept {
    return {
        .left = box.x,
        .top = box.y,
        .right = box.x + box.width,
        .bottom = box.y + box.height,
    };
}

// A glyph that ends this little past a limit only shows a rounding
// difference, not overflow.
constexpr float cut_slack = 0.01F;

// A handle is the generation of its slot in bits 32 to 63, a tag of its
// context in bits 16 to 31, and the slot index plus one in bits 0 to 15, so
// that zero is never a handle.
constexpr unsigned handle_generation_shift = 32;
constexpr unsigned handle_tag_shift = 16;
constexpr std::uint64_t handle_tag_mask = 0xFFFFU;
constexpr std::uint64_t handle_index_mask = 0xFFFFU;
// The index plus one must fit in its 16 bits.
constexpr std::size_t max_documents = 0xFFFF;

std::uint64_t make_handle(std::size_t index, std::uint16_t tag, std::uint32_t generation) noexcept {
    return (std::uint64_t{generation} << handle_generation_shift) |
           (std::uint64_t{tag} << handle_tag_shift) | (std::uint64_t{index} + 1);
}

// A tag for the handles of a context, from its address: two contexts almost
// always get different tags, so a handle of one context does not find a
// document of another. There is no global state for a counter.
std::uint16_t context_tag(const void* context) noexcept {
    constexpr unsigned skip_alignment_bits = 4;
    constexpr unsigned fold_shift = 16;
    std::uint64_t bits = reinterpret_cast<std::uintptr_t>(context) >> skip_alignment_bits;
    bits ^= bits >> fold_shift;
    bits ^= bits >> (fold_shift * 2);
    return static_cast<std::uint16_t>(bits & handle_tag_mask);
}

// A handle of an element is the slot index of its document in bits 32 to
// 47, a check value in bits 48 to 63, and the node index plus one in bits 0
// to 31, so that zero is never a handle. The check value is the low 16 bits
// of the generation of the slot, mixed with the tag of the context. A slot
// is not used again when these 16 bits would repeat (see
// unload_document()), so a handle of an unloaded document never finds a new
// one.
constexpr unsigned element_slot_shift = 32;
constexpr unsigned element_check_shift = 48;
constexpr std::uint64_t element_node_mask = 0xFFFFFFFFU;
constexpr std::uint64_t element_slot_mask = 0xFFFFU;

constexpr std::uint32_t element_generation_mask = 0xFFFFU;

std::uint16_t element_check(std::uint32_t generation, std::uint16_t tag) noexcept {
    return static_cast<std::uint16_t>((generation ^ tag) & element_generation_mask);
}

// The node field of an element handle is the source node of the element,
// which stays the same when the bindings change the tree. An element of a
// data-for copy has no source node of its own: its field is this bit, the
// low 11 bits of the structure generation of its document and its node in
// the bound tree (a bound tree has at most 2^20 nodes). The check value has
// the other bits of the structure generation, so that the handle stops when
// the nodes change, for the next 2^27 changes.
constexpr std::uint64_t element_copy_bit = 0x80000000U;
constexpr unsigned copy_structure_shift = 20;
constexpr std::uint32_t copy_structure_mask = 0x7FFU;
constexpr std::uint32_t copy_node_mask = (1U << copy_structure_shift) - 1;
constexpr unsigned copy_structure_bits = 11;

std::uint16_t copy_check(std::uint32_t generation, std::uint16_t tag,
                         std::uint32_t structure) noexcept {
    // Odd, so that each step of the structure generation changes the value.
    constexpr std::uint32_t structure_mix = 0x9E37U;
    return element_check(generation ^ ((structure >> copy_structure_bits) * structure_mix), tag);
}

// The node field of a copy handle.
std::uint64_t copy_field(NodeIndex node, std::uint32_t structure) noexcept {
    return element_copy_bit |
           (std::uint64_t{structure & copy_structure_mask} << copy_structure_shift) | node;
}

std::uint64_t make_element_handle(std::size_t slot, std::uint16_t check,
                                  std::uint64_t field) noexcept {
    return (std::uint64_t{check} << element_check_shift) |
           (std::uint64_t{slot} << element_slot_shift) | (field + 1);
}

// True when the rel attribute `rel` has the keyword `keyword` in its list.
// Keywords do not depend on ASCII case.
bool has_rel_keyword(std::string_view rel, std::string_view keyword) noexcept {
    return any_word(rel, [&](std::string_view word) noexcept {
        return equals_ignoring_ascii_case(word, keyword);
    });
}

// A stylesheet link that a browser applies.
struct StylesheetLink {
    // The href with no white space at its ends and no query or fragment,
    // which have no meaning for the file interface. Empty when the link has
    // no path.
    std::string_view path;
    // The place of the href, or of the link when it has no href.
    SourcePosition position{.line = 0, .column = 0};
    // The media attribute when it has a media query, else null. The sheet
    // loads, and applies when the viewport matches the query.
    const Attribute* media = nullptr;
};

// `value` with no white space at its ends.
std::string_view trimmed_value(std::string_view value) noexcept {
    while (!value.empty() && is_white_space(value.front())) {
        value.remove_prefix(1);
    }
    while (!value.empty() && is_white_space(value.back())) {
        value.remove_suffix(1);
    }
    return value;
}

// True when a browser applies a stylesheet link with these attributes to a
// screen: it is not disabled, its type is CSS, and its media is the screen.
// Sets `media_query` to a media attribute that is not a plain media type, or
// to null.
bool applies_to_screen(const Dom& dom, const Node& node, const Attribute*& media_query) noexcept {
    media_query = nullptr;
    if (dom.find_attribute(node, "disabled") != nullptr) {
        return false;
    }
    if (const Attribute* type = dom.find_attribute(node, "type"); type != nullptr) {
        const std::string_view value = trimmed_value(type->value);
        if (!value.empty() && !equals_ignoring_ascii_case(value, "text/css")) {
            return false;
        }
    }
    const Attribute* media = dom.find_attribute(node, "media");
    if (media == nullptr) {
        return true;
    }
    const std::string_view value = trimmed_value(media->value);
    if (value.empty() || equals_ignoring_ascii_case(value, "all") ||
        equals_ignoring_ascii_case(value, "screen")) {
        return true;
    }
    // Another media type, such as print, is never a screen.
    if (std::ranges::all_of(value, is_ascii_alpha)) {
        return false;
    }
    media_query = media;
    return true;
}

// True when `node` is in the content of a template, which a browser does not
// use.
bool is_in_template(const Dom& dom, const Node& node) noexcept {
    for (NodeIndex parent = node.parent; parent != no_node; parent = dom.nodes()[parent].parent) {
        if (dom.nodes()[parent].name_or_text == "template") {
            return true;
        }
    }
    return false;
}

// Gives true and the link when `node` is a stylesheet link that a browser
// applies. An alternate style sheet is off until the user selects it, so the
// library does not use it.
bool find_stylesheet_link(const Dom& dom, const Node& node, StylesheetLink& out) noexcept {
    if (node.kind != NodeKind::element || node.name_or_text != "link") {
        return false;
    }
    const Attribute* rel = dom.find_attribute(node, "rel");
    const Attribute* media_query = nullptr;
    if (rel == nullptr || !has_rel_keyword(rel->value, "stylesheet") ||
        has_rel_keyword(rel->value, "alternate") || is_in_template(dom, node) ||
        !applies_to_screen(dom, node, media_query)) {
        return false;
    }
    const Attribute* href = dom.find_attribute(node, "href");
    out = StylesheetLink{.path = {}, .position = node.position, .media = media_query};
    if (href == nullptr) {
        return true;
    }
    const std::string_view value = trimmed_value(href->value);
    out = StylesheetLink{
        .path = trimmed_value(value.substr(0, value.find_first_of("?#"))),
        .position = href->value_position,
        .media = media_query,
    };
    return true;
}

// True for a path relative to a folder: not a URL, and not a path from a
// root or a drive.
bool is_relative_path(std::string_view path) noexcept {
    return !path.starts_with('/') && !path.starts_with('\\') && !path.contains(':');
}

// Removes the "./" parts of a path, and each "name/../" part, as a browser
// does with a URL: "ui/css/../images/a.png" becomes "ui/images/a.png". A
// ".." with no name before it stays.
void normalize_path(Array<char>& path) noexcept {
    std::size_t read = 0;
    std::size_t write = 0;
    const std::span<char> text = path.span();
    while (read < text.size()) {
        std::size_t end = read;
        while (end < text.size() && text[end] != '/' && text[end] != '\\') {
            ++end;
        }
        const std::string_view part(text.data() + read, end - read);
        const bool has_separator = end < text.size();
        const std::size_t next = has_separator ? end + 1 : end;
        if (part == "." && has_separator) {
            read = next;
            continue;
        }
        if (part == ".." && write != 0) {
            // The folder before: from the separator before it.
            std::size_t start = write - 1;
            while (start > 0 && text[start - 1] != '/' && text[start - 1] != '\\') {
                --start;
            }
            const std::string_view previous(text.data() + start, write - 1 - start);
            if (previous != "..") {
                write = start;
                read = next;
                continue;
            }
        }
        for (std::size_t index = read; index < next; ++index) {
            text[write++] = text[index];
        }
        read = next;
    }
    path.truncate(write);
}

// The folder part of a path, with its last separator: "ui/" for
// "ui/menu.html", empty for "menu.html".
std::string_view folder_of(std::string_view path) noexcept {
    const std::size_t separator = path.find_last_of("/\\");
    return separator == std::string_view::npos ? std::string_view() : path.substr(0, separator + 1);
}

} // namespace

std::expected<Context*, Error> Context::create(const HostAllocator& allocator,
                                               const HostInterfaces& host) noexcept {
    const std::expected<Context*, Error> context =
        allocator.create<Context>(RKUI_MEMORY_TAG_CONTEXT, allocator, host);
    if (!context) {
        return context;
    }
    // The built-in sheet has no warnings, so its diagnostics go nowhere.
    const std::expected<StyleSheet*, Error> sheet = StyleSheet::create(
        user_agent_sheet(), allocator, DiagnosticSink::none(), RKUI_MEMORY_TAG_CONTEXT);
    if (!sheet) {
        destroy(*context);
        return std::unexpected(sheet.error());
    }
    (*context)->user_agent_sheet_ = *sheet;
    return context;
}

void Context::destroy(Context* context) noexcept {
    context->allocator_.destroy(context, RKUI_MEMORY_TAG_CONTEXT);
}

Context::~Context() {
    for (const OwnedText& text : call_texts_.span()) {
        if (text.data != nullptr) {
            allocator_.deallocate_array(text.data, text.capacity, RKUI_MEMORY_TAG_BINDING);
        }
    }
    for (const HostFunction& function : functions_.span()) {
        allocator_.deallocate_array(function.name, function.name_size, RKUI_MEMORY_TAG_CONTEXT);
    }
    for (const DocumentSlot& slot : documents_.span()) {
        if (slot.document != nullptr) {
            destroy_document(slot.document);
        }
    }
    for (const ImageFile& image : images_.span()) {
        if (image.texture != 0) {
            host_.textures.destroy(host_.textures.user_data, image.texture);
        }
        allocator_.deallocate_array(image.path, image.path_size, RKUI_MEMORY_TAG_IMAGE);
    }
    if (atlas_ != nullptr) {
        allocator_.destroy(atlas_, RKUI_MEMORY_TAG_TEXT);
    }
    if (text_engine_ != nullptr) {
        TextEngine::destroy(text_engine_);
    }
    // The documents use the user agent sheet, so it goes last.
    if (user_agent_sheet_ != nullptr) {
        allocator_.destroy(user_agent_sheet_, RKUI_MEMORY_TAG_CONTEXT);
    }
}

void Context::report(std::string_view file, const Diagnostic& diagnostic) const noexcept {
    if (host_.diagnostics.report == nullptr) {
        return;
    }
    const rkui_diagnostic out{
        .struct_size = sizeof(rkui_diagnostic),
        // The C constants are enum values; a braced init needs the exact
        // type.
        .severity = static_cast<rkui_severity>(
            diagnostic.severity == Severity::error ? RKUI_SEVERITY_ERROR : RKUI_SEVERITY_WARNING),
        .file = file.data(),
        .file_length = file.size(),
        .line = diagnostic.position.line,
        .column = diagnostic.position.column,
        .message = diagnostic.message.data(),
        .message_length = diagnostic.message.size(),
    };
    host_.diagnostics.report(host_.diagnostics.user_data, &out);
}

std::expected<Context::FileData, Context::FileFailure>
Context::read_file(std::string_view path) const noexcept {
    if (host_.files.load == nullptr) {
        return std::unexpected(FileFailure::no_interface);
    }
    const void* data = nullptr;
    std::size_t size = 0;
    if (host_.files.load(host_.files.user_data, path.data(), path.size(), &data, &size) !=
            RKUI_OK ||
        (data == nullptr && size != 0)) {
        return std::unexpected(FileFailure::not_given);
    }
    return FileData{.data = data, .size = size};
}

std::expected<Font*, Context::FontFailure> Context::acquire_font(std::string_view path) noexcept {
    for (FontFile& file : font_files_.span()) {
        if (std::string_view(file.path, file.path_size) == path) {
            ++file.users;
            return file.font;
        }
    }
    if (const std::expected<void, Error> reserved = font_files_.reserve_one_more(); !reserved) {
        return std::unexpected(FontFailure::out_of_memory);
    }
    if (text_engine_ == nullptr) {
        const std::expected<TextEngine*, Error> engine = TextEngine::create(allocator_);
        if (!engine) {
            return std::unexpected(FontFailure::out_of_memory);
        }
        text_engine_ = *engine;
    }
    const std::expected<char*, Error> copy =
        allocator_.allocate_array<char>(path.size(), RKUI_MEMORY_TAG_TEXT);
    if (!copy) {
        return std::unexpected(FontFailure::out_of_memory);
    }
    std::ranges::copy(path, *copy);
    const std::expected<FileData, FileFailure> file = read_file(path);
    if (!file) {
        allocator_.deallocate_array(*copy, path.size(), RKUI_MEMORY_TAG_TEXT);
        return std::unexpected(FontFailure::not_given);
    }
    const std::expected<Font*, Error> font = Font::create(
        *text_engine_,
        std::span<const unsigned char>(static_cast<const unsigned char*>(file->data), file->size));
    // The font has its own copy of the bytes.
    host_.files.release(host_.files.user_data, file->data, file->size);
    if (!font) {
        allocator_.deallocate_array(*copy, path.size(), RKUI_MEMORY_TAG_TEXT);
        return std::unexpected(font.error() == Error::out_of_memory ? FontFailure::out_of_memory
                                                                    : FontFailure::not_a_font);
    }
    font_files_.push_back_within_capacity(
        FontFile{.path = *copy, .path_size = path.size(), .font = *font, .users = 1});
    return *font;
}

void Context::release_font(Font* font) noexcept {
    for (std::size_t index = 0; index < font_files_.size(); ++index) {
        FontFile& file = font_files_[index];
        if (file.font != font) {
            continue;
        }
        if (--file.users == 0) {
            if (atlas_ != nullptr) {
                atlas_->forget(*file.font);
            }
            Font::destroy(file.font);
            allocator_.deallocate_array(file.path, file.path_size, RKUI_MEMORY_TAG_TEXT);
            // The order of the files has no meaning, so the last one takes
            // the free place.
            file = font_files_[font_files_.size() - 1];
            font_files_.truncate(font_files_.size() - 1);
        }
        return;
    }
}

void Context::release_fonts(std::span<const FontFace> faces) noexcept {
    for (const FontFace& face : faces) {
        release_font(face.font);
    }
}

void Context::destroy_document(Document* document) noexcept {
    release_fonts(document->font_faces());
    release_images(document);
    allocator_.destroy(document, RKUI_MEMORY_TAG_DOCUMENT);
}

std::expected<Font*, Context::FaceFailure> Context::load_face(const FontFaceRule& rule,
                                                              const StyleSheetInput& input,
                                                              std::string_view folder,
                                                              Array<char>& path) noexcept {
    FaceFailure failure = FaceFailure::not_a_font;
    for (const FontSource& source : input.sheet->sources(rule)) {
        // A URL or a path from a root has no meaning for the file interface.
        if (!is_relative_path(source.url)) {
            input.diagnostics.report(
                Severity::warning, source.position,
                MessageBuilder()
                    .append("the font '")
                    .append(source.url)
                    .append("' is not loaded: use a path relative to the CSS file")
                    .view());
            continue;
        }
        path.clear();
        if (!path.append(std::span<const char>(folder.data(), folder.size())) ||
            !path.append(std::span<const char>(source.url.data(), source.url.size()))) {
            return std::unexpected(FaceFailure::out_of_memory);
        }
        const std::string_view resolved(path.data(), path.size());
        const std::expected<Font*, FontFailure> acquired = acquire_font(resolved);
        if (acquired) {
            return *acquired;
        }
        if (acquired.error() == FontFailure::out_of_memory) {
            return std::unexpected(FaceFailure::out_of_memory);
        }
        const bool not_given = acquired.error() == FontFailure::not_given;
        if (not_given) {
            failure = FaceFailure::no_file;
        }
        input.diagnostics.report(Severity::warning, source.position,
                                 MessageBuilder()
                                     .append(not_given
                                                 ? "the file interface could not give the font '"
                                                 : "the file is not a TTF or OTF font that the "
                                                   "library can use: '")
                                     .append(resolved)
                                     .append("'")
                                     .view());
    }
    input.diagnostics.report(Severity::error, rule.position,
                             rule.source_count == 0
                                 ? "the @font-face rule has no source that the library can use: "
                                   "give a TTF or OTF file with url()"
                                 : "no source of the @font-face rule loads");
    return std::unexpected(failure);
}

std::expected<Array<FontFace>, Error> Context::load_fonts(const LoadedSheets& sheets) noexcept {
    Array<FontFace> faces(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    Array<char> path(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    // The error of the first face with no font.
    bool failed = false;
    Error failure = Error::parse;
    bool full = false;
    for (std::size_t number = 0; number < sheets.inputs.size() && !full; ++number) {
        const StyleSheetInput& input = sheets.inputs[number];
        const std::string_view folder = folder_of(sheets.diagnostics[number].path);
        for (const FontFaceRule& rule : input.sheet->font_faces()) {
            if (faces.size() == max_font_faces) {
                input.diagnostics.report(Severity::warning, rule.position,
                                         "the document has more than 1024 @font-face rules: the "
                                         "library uses only the first ones");
                full = true;
                break;
            }
            const std::expected<Font*, FaceFailure> font = load_face(rule, input, folder, path);
            if (!font && font.error() == FaceFailure::out_of_memory) {
                release_fonts(faces.span());
                return std::unexpected(Error::out_of_memory);
            }
            // Try the other faces too, so that one load reports each one
            // that has no font.
            if (!font) {
                failure = failed ? failure : load_error(font.error());
                failed = true;
                continue;
            }
            if (const std::expected<void, Error> added = faces.push_back(FontFace{
                    .family = rule.family,
                    .min_weight = rule.min_weight,
                    .max_weight = rule.max_weight,
                    .style = rule.style,
                    .font = *font,
                });
                !added) {
                release_font(*font);
                release_fonts(faces.span());
                return std::unexpected(Error::out_of_memory);
            }
        }
    }
    if (failed) {
        release_fonts(faces.span());
        return std::unexpected(failure);
    }
    return faces;
}

std::expected<void, Error> Context::load_style_sheet(std::string_view path,
                                                     SourcePosition link_position,
                                                     const Attribute* media,
                                                     const DiagnosticSink& html_diagnostics,
                                                     LoadedSheets& sheets) noexcept {
    const std::expected<FileData, FileFailure> file = read_file(path);
    // The document came through the file interface, so the context has one.
    if (!file) {
        html_diagnostics.report(Severity::error, link_position,
                                MessageBuilder()
                                    .append("the file interface could not give the style sheet '")
                                    .append(path)
                                    .append("'")
                                    .view());
        return std::unexpected(Error::file_read);
    }
    sheets.diagnostics.push_back_within_capacity(FileDiagnostics{.context = this, .path = path});
    const DiagnosticSink sink(&FileDiagnostics::report,
                              &sheets.diagnostics[sheets.diagnostics.size() - 1]);
    const std::expected<StyleSheet*, Error> sheet = StyleSheet::create(
        std::string_view(static_cast<const char*>(file->data), file->size), allocator_, sink);
    // The sheet has its own copy of the text, so the file can go back now.
    host_.files.release(host_.files.user_data, file->data, file->size);
    if (!sheet) {
        return std::unexpected(sheet.error());
    }
    // The warnings of the media query are about the HTML file.
    if (media != nullptr) {
        if (const std::expected<void, Error> parsed = (*sheet)->set_link_media(
                media->value, media->value_position, media->value_is_source_text, html_diagnostics);
            !parsed) {
            allocator_.destroy(*sheet, RKUI_MEMORY_TAG_DOCUMENT);
            return parsed;
        }
    }
    if (const std::expected<void, Error> reserved = sheets.list.reserve_one_more(); !reserved) {
        allocator_.destroy(*sheet, RKUI_MEMORY_TAG_DOCUMENT);
        return reserved;
    }
    sheets.list.add(*sheet);
    sheets.inputs.push_back_within_capacity(
        StyleSheetInput{.sheet = *sheet, .diagnostics = sink, .user_agent = false});
    return {};
}

std::expected<void, Error> Context::load_style_sheets(const Dom& dom, std::string_view html_path,
                                                      const DiagnosticSink& html_diagnostics,
                                                      LoadedSheets& sheets) noexcept {
    const std::string_view folder = folder_of(html_path);
    // Get all memory for the paths and the sinks first, so that the views
    // into it never move.
    std::size_t link_count = 0;
    std::size_t path_bytes = 0;
    for (const Node& node : dom.nodes()) {
        StylesheetLink link;
        if (find_stylesheet_link(dom, node, link)) {
            ++link_count;
            path_bytes += folder.size() + link.path.size();
        }
    }
    if (link_count == 0) {
        return {};
    }
    if (const std::expected<void, Error> reserved = sheets.paths.reserve(path_bytes); !reserved) {
        return reserved;
    }
    if (const std::expected<void, Error> reserved = sheets.diagnostics.reserve(link_count);
        !reserved) {
        return reserved;
    }
    if (const std::expected<void, Error> reserved = sheets.inputs.reserve(link_count); !reserved) {
        return reserved;
    }
    std::expected<void, Error> first_failure;
    for (const Node& node : dom.nodes()) {
        StylesheetLink stylesheet;
        if (!find_stylesheet_link(dom, node, stylesheet)) {
            continue;
        }
        const std::string_view link = stylesheet.path;
        if (link.empty()) {
            html_diagnostics.report(Severity::warning, stylesheet.position,
                                    "the stylesheet link has no path: it loads no file");
            continue;
        }
        // Only a path relative to the document can come from the file
        // interface: a URL or a path from a root has no meaning there.
        if (!is_relative_path(link)) {
            html_diagnostics.report(Severity::warning, stylesheet.position,
                                    MessageBuilder()
                                        .append("the style sheet '")
                                        .append(link)
                                        .append("' is not loaded: use a path relative to the "
                                                "HTML file")
                                        .view());
            continue;
        }
        const std::size_t first = sheets.paths.size();
        // The capacity has room for all paths, so the append needs no memory
        // and the views of the paths before stay valid.
        if (const std::expected<void, Error> added =
                sheets.paths.append(std::span<const char>(folder.data(), folder.size()));
            !added) {
            return added;
        }
        if (const std::expected<void, Error> added =
                sheets.paths.append(std::span<const char>(link.data(), link.size()));
            !added) {
            return added;
        }
        const std::string_view path(sheets.paths.data() + first, sheets.paths.size() - first);

        // Try the other links too, so that one load reports each bad style
        // sheet.
        if (const std::expected<void, Error> loaded =
                load_style_sheet(path, node.position, stylesheet.media, html_diagnostics, sheets);
            !loaded && first_failure) {
            first_failure = loaded;
        }
    }
    return first_failure;
}

std::expected<Context::DocumentStyles, Error>
Context::load_styles(const Dom& dom, std::string_view html_path,
                     const DiagnosticSink& html_diagnostics) noexcept {
    LoadedSheets sheets{
        .list = StyleSheetList(allocator_),
        .paths = Array<char>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
        .diagnostics = Array<FileDiagnostics>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
        .inputs = Array<StyleSheetInput>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
    };
    if (const std::expected<void, Error> loaded =
            load_style_sheets(dom, html_path, html_diagnostics, sheets);
        !loaded) {
        return std::unexpected(loaded.error());
    }
    // The user agent sheet comes first.
    Array<StyleSheetInput> inputs(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = inputs.reserve(sheets.inputs.size() + 1);
        !reserved) {
        return std::unexpected(reserved.error());
    }
    inputs.push_back_within_capacity(StyleSheetInput{
        .sheet = user_agent_sheet_,
        .diagnostics = DiagnosticSink::none(),
        .user_agent = true,
    });
    for (const StyleSheetInput& input : sheets.inputs.span()) {
        inputs.push_back_within_capacity(input);
    }
    std::expected<Array<FontFace>, Error> faces = load_fonts(sheets);
    if (!faces) {
        return std::unexpected(faces.error());
    }
    return DocumentStyles{
        .sheets = std::move(sheets),
        .inputs = std::move(inputs),
        .faces = std::move(*faces),
    };
}

std::expected<Array<std::string_view>, Error>
Context::sheet_path_views(const LoadedSheets& sheets) const noexcept {
    Array<std::string_view> views(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = views.reserve(sheets.diagnostics.size());
        !reserved) {
        return std::unexpected(reserved.error());
    }
    for (const FileDiagnostics& sheet : sheets.diagnostics.span()) {
        views.push_back_within_capacity(sheet.path);
    }
    return views;
}

std::expected<Dom, Error> Context::read_html(std::string_view path,
                                             const DiagnosticSink& html_diagnostics) noexcept {
    const std::expected<FileData, FileFailure> file = read_file(path);
    if (!file) {
        // Line and column 0: the diagnostic is about the full file.
        report(path, Diagnostic{
                         .severity = Severity::error,
                         .position = SourcePosition{.line = 0, .column = 0},
                         .message = file.error() == FileFailure::no_interface
                                        ? "the context has no file interface"
                                        : "the file interface could not give the file",
                     });
        return std::unexpected(Error::file_read);
    }
    std::expected<Dom, Error> dom =
        parse_html(std::string_view(static_cast<const char*>(file->data), file->size), allocator_,
                   html_diagnostics);
    // The tree has its own copy of all text, so the file can go back now.
    host_.files.release(host_.files.user_data, file->data, file->size);
    return dom;
}

std::expected<Document*, Error> Context::make_document(Dom dom, std::string_view path,
                                                       const DiagnosticSink& html_diagnostics,
                                                       std::uint32_t slot, bool reload) noexcept {
    std::expected<DocumentStyles, Error> styles = load_styles(dom, path, html_diagnostics);
    if (!styles) {
        return std::unexpected(styles.error());
    }
    LoadedSheets& sheets = styles->sheets;
    Array<FontFace>& faces = styles->faces;
    if (const std::expected<void, Error> read = read_models(); !read) {
        release_fonts(faces.span());
        return std::unexpected(read.error());
    }
    BindingCall binding_call{.context = this, .slot = slot, .next_tree = reload};
    std::expected<Document*, Error> document = std::unexpected(Error::out_of_memory);
    {
        const BusyScope busy(busy_);
        document = Document::create(std::move(dom), std::move(sheets.list), styles->inputs.span(),
                                    faces.span(), viewport_, allocator_, html_diagnostics,
                                    binding_host(binding_call));
    }
    if (!document) {
        release_fonts(faces.span());
        return std::unexpected(document.error());
    }
    (*document)->set_font_faces(std::move(faces));
    if (const std::expected<void, Error> named = (*document)->set_path(path); !named) {
        destroy_document(*document);
        return std::unexpected(named.error());
    }
    std::expected<Array<std::string_view>, Error> sheet_paths = sheet_path_views(sheets);
    if (!sheet_paths) {
        destroy_document(*document);
        return std::unexpected(sheet_paths.error());
    }
    (*document)->set_sheet_paths(std::move(sheets.paths), std::move(*sheet_paths));
    return *document;
}

std::expected<std::uint64_t, Error> Context::load_document(std::string_view path) noexcept {
    FileDiagnostics file_diagnostics{.context = this, .path = path};
    const DiagnosticSink html_diagnostics(&FileDiagnostics::report, &file_diagnostics);
    std::expected<Dom, Error> dom = read_html(path, html_diagnostics);
    if (!dom) {
        return std::unexpected(dom.error());
    }
    // Get the memory for the draw order and the slot first, so that no step
    // after the document can fail. The bindings need the slot for the
    // handles of their host function calls.
    if (const std::expected<void, Error> reserved = draw_order_.reserve_one_more(); !reserved) {
        return std::unexpected(reserved.error());
    }
    // Look for a free place only when there is one: each loaded document is
    // in the draw order.
    std::size_t index = draw_order_.size() < documents_.size() ? 0 : documents_.size();
    while (index < documents_.size() &&
           (documents_[index].document != nullptr || documents_[index].retired)) {
        ++index;
    }
    if (index == max_documents) {
        return std::unexpected(Error::out_of_memory);
    }
    if (index == documents_.size()) {
        const std::expected<void, Error> added = documents_.push_back(
            DocumentSlot{.document = nullptr, .generation = 1, .element_generation = 1});
        if (!added) {
            return std::unexpected(added.error());
        }
    }
    const std::expected<Document*, Error> document = make_document(
        std::move(*dom), path, html_diagnostics, static_cast<std::uint32_t>(index), false);
    if (!document) {
        return std::unexpected(document.error());
    }
    DocumentSlot& slot = documents_[index];
    slot.document = *document;
    draw_order_.push_back_within_capacity(static_cast<std::uint32_t>(index));
    dirty_ = true;
    full_paint_ = true;
    return make_handle(index, context_tag(this), slot.generation);
}

namespace {

// True when the element `node` of the new tree of a document can get the
// focus, before its first layout gives it a box.
bool focusable_before_layout(const Document* document, NodeIndex node) noexcept {
    const Dom& dom = document->dom();
    return dom.nodes()[node].kind == NodeKind::element && dom.is_focusable(dom.nodes()[node]);
}

// The number of elements before `node` among the children of its parent,
// or among the top-level nodes.
std::size_t element_number(std::span<const Node> nodes, NodeIndex node) noexcept {
    const NodeIndex parent = nodes[node].parent;
    std::size_t number = 0;
    for (NodeIndex sibling = parent == no_node ? 0 : nodes[parent].first_child; sibling != node;
         sibling = nodes[sibling].next_sibling) {
        if (nodes[sibling].kind == NodeKind::element) {
            ++number;
        }
    }
    return number;
}

// The element of `after` at the same place as the element `node` of
// `before`: on each level from the top, the element with the same number
// among the elements of its parent, and the same tag name. Gives no_node
// when `after` has no such element.
NodeIndex same_place(const Dom& before, NodeIndex node, const Dom& after) noexcept {
    const std::span<const Node> old_nodes = before.nodes();
    const std::span<const Node> new_nodes = after.nodes();
    std::size_t depth = 0;
    for (NodeIndex up = old_nodes[node].parent; up != no_node; up = old_nodes[up].parent) {
        ++depth;
    }
    NodeIndex first = new_nodes.empty() ? no_node : 0;
    NodeIndex found = no_node;
    for (std::size_t level = 0; level <= depth; ++level) {
        // The element of the old tree on this level: walk up from `node`.
        NodeIndex step = node;
        for (std::size_t up = level; up < depth; ++up) {
            step = old_nodes[step].parent;
        }
        std::size_t number = element_number(old_nodes, step);
        found = no_node;
        for (NodeIndex sibling = first; sibling != no_node;
             sibling = new_nodes[sibling].next_sibling) {
            if (new_nodes[sibling].kind != NodeKind::element) {
                continue;
            }
            if (number == 0) {
                found = sibling;
                break;
            }
            --number;
        }
        if (found == no_node || new_nodes[found].name_or_text != old_nodes[step].name_or_text) {
            return no_node;
        }
        first = new_nodes[found].first_child;
    }
    return found;
}

// Scrolls each panel of `now` that has the id, else the place in the tree,
// of a scrolled panel of `old` to the offset of that panel.
void keep_scroll(const Document& old, Document& now) noexcept {
    const Dom& old_dom = old.dom();
    const std::span<const LayoutBox> old_boxes = old.boxes();
    for (NodeIndex node = 0; node < old_boxes.size(); ++node) {
        const ScrollArea& scroll = old_boxes[node].scroll;
        if (scroll.next_x() == 0.0F && scroll.next_y() == 0.0F) {
            continue;
        }
        const Attribute* element_id = old_dom.find_attribute(old_dom.nodes()[node], "id");
        NodeIndex target =
            element_id == nullptr ? no_node : now.dom().find_by_id(element_id->value);
        if (target == no_node) {
            target = same_place(old_dom, node, now.dom());
        }
        if (target != no_node) {
            now.scroll_to(target, scroll.next_x(), scroll.next_y());
        }
    }
}

} // namespace

void Context::set_focus_quietly(const PointerTarget& target) noexcept {
    focus_target_ = target;
    documents_[target.slot].document->set_focus_visible(focus_visible_);
    set_target_state(focus_target_, &Document::set_focus, target.node);
    focus_handle_ = element_handle(target.slot, target.node);
    focus_source_ = documents_[target.slot].document->source_of(target.node);
}

std::expected<void, Error> Context::settle_reload_focus() noexcept {
    const ReloadFocus reload = reload_focus_;
    reload_focus_ = ReloadFocus{};
    if (reload.slot == no_slot || documents_[reload.slot].document == nullptr ||
        (focus_target_.slot == reload.slot && can_focus(reload.slot, focus_target_.node))) {
        return {};
    }
    NodeIndex chosen = next_in_order(reload.slot, no_node, true);
    for (const NodeIndex node : {reload.by_id, reload.by_place}) {
        if (can_focus(reload.slot, node)) {
            chosen = node;
            break;
        }
    }
    set_target_state(focus_target_, &Document::set_focus, no_node);
    focus_target_ = PointerTarget{};
    focus_handle_ = 0;
    focus_source_ = no_node;
    if (chosen != no_node) {
        set_focus_quietly(PointerTarget{.slot = reload.slot, .node = chosen});
    }
    // The document gets its styles and boxes with the new focus.
    Document& document = *documents_[reload.slot].document;
    if (const std::expected<void, Error> restyled = document.restyle(viewport_); !restyled) {
        return restyled;
    }
    if (const std::expected<void, Error> shown = document.show_transitions(viewport_); !shown) {
        return shown;
    }
    return document.layout(viewport_);
}

std::expected<void, Error> Context::reload_document(std::uint32_t index) noexcept {
    Document* old = documents_[index].document;
    FileDiagnostics file_diagnostics{.context = this, .path = old->path()};
    const DiagnosticSink html_diagnostics(&FileDiagnostics::report, &file_diagnostics);
    std::expected<Dom, Error> dom = read_html(old->path(), html_diagnostics);
    if (!dom) {
        return std::unexpected(dom.error());
    }
    const std::expected<Document*, Error> document =
        make_document(std::move(*dom), old->path(), html_diagnostics, index, true);
    if (!document) {
        return std::unexpected(document.error());
    }
    // Each scrolled panel keeps its offset in the new tree, by the rule of
    // the focus.
    keep_scroll(*old, **document);
    // The focus follows the element with the same id, else the element at
    // the same place in the tree. Can the element get the focus? Its box
    // tells that only after the next layout, which checks it again.
    const bool focused_here = focus_target_.slot == index && focus_target_.node != no_node;
    ReloadFocus reload_focus;
    if (focused_here) {
        const Dom& before = old->dom();
        const Dom& after = (*document)->dom();
        const Attribute* element_id =
            before.find_attribute(before.nodes()[focus_target_.node], "id");
        reload_focus = ReloadFocus{
            .slot = index,
            .by_id = element_id == nullptr ? no_node : after.find_by_id(element_id->value),
            .by_place = same_place(before, focus_target_.node, after),
        };
    }
    DocumentSlot& slot = documents_[index];
    slot.document = *document;
    forget_tree(index);
    // The update finds the element under the pointer in the new tree.
    reloaded_ = true;
    if (!focused_here && reload_focus_.slot == index) {
        // The focus of an earlier reload has no choice in this tree yet.
        reload_focus_ = ReloadFocus{.slot = index};
    }
    if (focused_here) {
        reload_focus_ = reload_focus;
        focus_target_ = PointerTarget{};
        focus_handle_ = 0;
        focus_source_ = no_node;
        for (const NodeIndex node : {reload_focus.by_id, reload_focus.by_place}) {
            if (node != no_node && focusable_before_layout(*document, node)) {
                set_focus_quietly(PointerTarget{.slot = index, .node = node});
                break;
            }
        }
    }
    // The element handles of the old tree stop. When the check values come
    // round to the first ones, the slot is not used again after an unload.
    ++slot.element_generation;
    slot.element_wrapped =
        slot.element_wrapped || (slot.element_generation & element_generation_mask) == 0;
    destroy_document(old);
    dirty_ = true;
    full_paint_ = true;
    return {};
}

std::expected<void, Error> Context::unload_document(std::uint64_t handle) noexcept {
    DocumentSlot* slot = find_slot(handle);
    if (slot == nullptr) {
        return std::unexpected(Error::invalid_handle);
    }
    // A host function that runs now can point into the document: it goes
    // when the outermost function with the document returns.
    CallFrame* frame = nullptr;
    for (CallFrame* call = calls_; call != nullptr; call = call->outer) {
        if (call->document == slot->document) {
            frame = call;
        }
    }
    if (frame != nullptr) {
        frame->unloaded = true;
    } else {
        destroy_document(slot->document);
    }
    slot->document = nullptr;
    slot->reload_failed = false;
    ++slot->generation;
    ++slot->element_generation;
    // The next generation would give the same element check values as the
    // first ones of this slot.
    slot->retired =
        slot->element_wrapped || (slot->element_generation & element_generation_mask) == 0;
    const auto index = static_cast<std::uint32_t>(slot - documents_.data());
    draw_order_.erase_first(index);
    forget_tree(index);
    if (focus_target_.slot == index) {
        focus_target_ = PointerTarget{};
    }
    if (reload_focus_.slot == index) {
        reload_focus_ = ReloadFocus{};
    }
    dirty_ = true;
    full_paint_ = true;
    return {};
}

void Context::forget_tree(std::uint32_t index) noexcept {
    listeners_.remove_if([index](const ListenerStore::Listener& listener) noexcept {
        return listener.slot == index;
    });
    // A new document or tree can be in this slot: the pointer must not find
    // its elements with the old node indices. The UI still uses the release
    // of a press that started in the old tree.
    if (hover_target_.slot == index) {
        hover_target_ = PointerTarget{};
        pointer_used_ = false;
    }
    if (press_target_.slot == index) {
        press_target_ = PointerTarget{};
    }
    if (pointer_press_.target.slot == index) {
        pointer_press_ = HeldPress{};
    }
    if (accept_press_.target.slot == index) {
        accept_press_ = HeldPress{};
    }
    if (accept_target_.slot == index) {
        accept_target_ = PointerTarget{};
    }
    if (slide_target_.slot == index) {
        slide_target_ = PointerTarget{};
    }
}

std::expected<void, Error> Context::file_changed(std::string_view path) noexcept {
    // The host callbacks of a reload (diagnostics, files, bindings) must not
    // change or unload a document that the reload replaces.
    const BusyScope busy(busy_);
    std::expected<void, Error> first = {};
    for (const std::uint32_t index : draw_order_.span()) {
        Document& document = *documents_[index].document;
        const std::span<const std::string_view> sheets = document.sheet_paths();
        std::expected<void, Error> reloaded = {};
        if (document.path() == path || documents_[index].reload_failed) {
            reloaded = reload_document(index);
            documents_[index].reload_failed = !reloaded;
        } else if (std::ranges::find(sheets, path) != sheets.end()) {
            reloaded = reload_style_sheets(document);
        }
        if (!reloaded && first) {
            first = reloaded;
        }
    }
    return first;
}

std::expected<void, Error> Context::reload_style_sheets(Document& document) noexcept {
    FileDiagnostics file_diagnostics{.context = this, .path = document.path()};
    const DiagnosticSink html_diagnostics(&FileDiagnostics::report, &file_diagnostics);
    std::expected<DocumentStyles, Error> styles =
        load_styles(document.source(), document.path(), html_diagnostics);
    if (!styles) {
        return std::unexpected(styles.error());
    }
    std::expected<Array<std::string_view>, Error> sheet_paths = sheet_path_views(styles->sheets);
    if (!sheet_paths) {
        release_fonts(styles->faces.span());
        return std::unexpected(sheet_paths.error());
    }
    if (const std::expected<void, Error> replaced = document.replace_style_sheets(
            styles->sheets.list, styles->inputs.span(), styles->faces, viewport_);
        !replaced) {
        release_fonts(styles->faces.span());
        return replaced;
    }
    // The old faces and sheets came back: they go now.
    release_fonts(styles->faces.span());
    document.set_sheet_paths(std::move(styles->sheets.paths), std::move(*sheet_paths));
    dirty_ = true;
    full_paint_ = true;
    return {};
}

std::expected<std::uint64_t, Error>
Context::find_element_by_id(std::uint64_t document, std::string_view element_id) noexcept {
    const DocumentSlot* slot = find_slot(document);
    if (slot == nullptr) {
        return std::unexpected(Error::invalid_handle);
    }
    const NodeIndex node = slot->document->dom().find_by_id(element_id);
    if (node == no_node) {
        return 0;
    }
    return element_handle(static_cast<std::uint32_t>(slot - documents_.data()), node);
}

std::expected<std::uint64_t, Error> Context::query_selector(std::uint64_t document,
                                                            std::string_view selector) noexcept {
    std::uint64_t found = 0;
    const std::expected<void, Error> done =
        visit_matches(document, selector, [&found](std::uint64_t element) noexcept {
            found = element;
            return false;
        });
    if (!done) {
        return std::unexpected(done.error());
    }
    return found;
}

std::expected<std::size_t, Error>
Context::query_selector_all(std::uint64_t document, std::string_view selector,
                            std::span<std::uint64_t> out) noexcept {
    std::size_t count = 0;
    const std::expected<void, Error> counted =
        visit_matches(document, selector, [&count](std::uint64_t /*element*/) noexcept {
            ++count;
            return true;
        });
    if (!counted) {
        return std::unexpected(counted.error());
    }
    // Write nothing when the array is too small, as the reads of text do.
    if (count == 0 || count > out.size()) {
        return count;
    }
    std::size_t written = 0;
    const std::expected<void, Error> done =
        visit_matches(document, selector, [&written, out](std::uint64_t element) noexcept {
            out[written] = element;
            ++written;
            return true;
        });
    if (!done) {
        return std::unexpected(done.error());
    }
    return count;
}

template <class Visit>
std::expected<void, Error> Context::visit_matches(std::uint64_t document, std::string_view selector,
                                                  Visit visit) noexcept {
    const DocumentSlot* slot = find_slot(document);
    if (slot == nullptr) {
        return std::unexpected(Error::invalid_handle);
    }
    const std::expected<StyleSheet*, Error> query =
        StyleSheet::create_selector_query(selector, allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    if (!query) {
        return std::unexpected(query.error());
    }
    const Document& tree = *slot->document;
    Array<SiblingPlaces> places(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    if ((*query)->tests_places()) {
        std::expected<Array<SiblingPlaces>, Error> counted = count_siblings(tree.dom(), allocator_);
        if (!counted) {
            allocator_.destroy(*query, RKUI_MEMORY_TAG_DOCUMENT);
            return std::unexpected(counted.error());
        }
        places = std::move(*counted);
    }
    const SelectorMatcher matcher(
        tree.dom(), ElementStates{.bits = tree.states(), .all = 0, .tested = {}}, places.span());
    const Rule& rule = (*query)->rules().front();
    const std::span<const Node> nodes = tree.dom().nodes();
    const auto slot_index = static_cast<std::uint32_t>(slot - documents_.data());
    for (NodeIndex node = 0; node < nodes.size(); ++node) {
        if (nodes[node].kind == NodeKind::element && matcher.matches_rule(**query, rule, node) &&
            !visit(element_handle(slot_index, node))) {
            break;
        }
    }
    allocator_.destroy(*query, RKUI_MEMORY_TAG_DOCUMENT);
    return {};
}

namespace {

// True for a class name that a class list can hold: not empty, valid UTF-8
// and with no ASCII white space, as in a browser.
bool is_class_name(std::string_view name) noexcept {
    return !name.empty() && first_invalid_utf8(name) == std::string_view::npos &&
           name.find_first_of(" \t\n\f\r") == std::string_view::npos;
}

// True for an attribute name that HTML allows: not empty, valid UTF-8, and
// with no white space, '"', '\'', '>', '/', '=' or control character.
bool is_attribute_name(std::string_view name) noexcept {
    if (name.empty() || first_invalid_utf8(name) != std::string_view::npos) {
        return false;
    }
    constexpr unsigned char first_printable = 0x20;
    constexpr unsigned char delete_character = 0x7F;
    return std::ranges::none_of(name, [](char character) noexcept {
        const auto byte = static_cast<unsigned char>(character);
        return byte < first_printable || byte == delete_character ||
               std::string_view(" \"'>/=").contains(character);
    });
}

} // namespace

std::expected<Context::ElementRef, Error>
Context::find_source_element(std::uint64_t handle) const noexcept {
    const std::expected<ElementRef, Error> found = find_element(handle);
    if (!found) {
        return found;
    }
    // A copy has no place in the source tree for a change or a listener.
    if (found->document->is_copy(found->node)) {
        return std::unexpected(Error::invalid_argument);
    }
    if (found->document->removed_by_text(found->document->source_of(found->node))) {
        return std::unexpected(Error::invalid_handle);
    }
    return found;
}

template <class Change>
std::expected<void, Error> Context::edit_element(std::uint64_t element, Change change) noexcept {
    const std::expected<ElementRef, Error> found = find_source_element(element);
    if (!found) {
        return std::unexpected(found.error());
    }
    Document& document = *documents_[found->slot].document;
    const std::expected<bool, Error> changed =
        change(document, document.source_of(found->node), found->slot);
    if (!changed) {
        return std::unexpected(changed.error());
    }
    if (*changed) {
        document.edits_changed();
    }
    return {};
}

std::expected<void, Error> Context::add_class(std::uint64_t element,
                                              std::string_view name) noexcept {
    if (!is_class_name(name)) {
        return std::unexpected(Error::invalid_argument);
    }
    return edit_element(
        element, [name](Document& document, NodeIndex node, std::uint32_t /*slot*/) noexcept {
            return document.edits().add_class(node, name);
        });
}

std::expected<void, Error> Context::remove_class(std::uint64_t element,
                                                 std::string_view name) noexcept {
    if (!is_class_name(name)) {
        return std::unexpected(Error::invalid_argument);
    }
    return edit_element(
        element, [name](Document& document, NodeIndex node, std::uint32_t /*slot*/) noexcept {
            return document.edits().remove_class(node, name);
        });
}

std::expected<void, Error> Context::set_attribute(std::uint64_t element, std::string_view name,
                                                  std::string_view value) noexcept {
    if (!is_attribute_name(name) || is_binding_attribute(name) ||
        first_invalid_utf8(value) != std::string_view::npos) {
        return std::unexpected(Error::invalid_argument);
    }
    return edit_element(element, [name, value](Document& document, NodeIndex node,
                                               std::uint32_t /*slot*/) noexcept {
        return document.edits().set_attribute(node, name, value);
    });
}

std::expected<void, Error> Context::remove_attribute(std::uint64_t element,
                                                     std::string_view name) noexcept {
    if (!is_attribute_name(name) || is_binding_attribute(name)) {
        return std::unexpected(Error::invalid_argument);
    }
    return edit_element(
        element, [name](Document& document, NodeIndex node, std::uint32_t /*slot*/) noexcept {
            return document.edits().remove_attribute(node, name);
        });
}

std::expected<void, Error> Context::set_text(std::uint64_t element,
                                             std::string_view text) noexcept {
    if (first_invalid_utf8(text) != std::string_view::npos) {
        return std::unexpected(Error::invalid_argument);
    }
    return edit_element(element, [this, text](Document& document, NodeIndex node,
                                              std::uint32_t slot) noexcept {
        const std::expected<bool, Error> set = document.edits().set_text(node, text);
        if (!set) {
            return set;
        }
        // The listeners of the old children go with them.
        const std::span<const Node> nodes = document.source().nodes();
        listeners_.remove_if([&](const ListenerStore::Listener& listener) noexcept {
            if (listener.slot != slot) {
                return false;
            }
            for (NodeIndex up = nodes[listener.node].parent; up != no_node; up = nodes[up].parent) {
                if (up == node) {
                    return true;
                }
            }
            return false;
        });
        return set;
    });
}

namespace {

// The tag of the listener handles of a context: a document or model handle
// never finds a listener.
constexpr std::uint16_t listener_tag_bit = 0x4000U;

} // namespace

std::expected<std::uint64_t, Error> Context::add_listener(std::uint64_t element,
                                                          rkui_event_type type,
                                                          rkui_listener_function function,
                                                          void* user_data) noexcept {
    if (function == nullptr || type > RKUI_EVENT_RELEASE) {
        return std::unexpected(Error::invalid_argument);
    }
    const std::expected<ElementRef, Error> found = find_source_element(element);
    if (!found) {
        return std::unexpected(found.error());
    }
    return listeners_.add(
        ListenerStore::Listener{
            .function = function,
            .user_data = user_data,
            .slot = found->slot,
            .node = found->document->source_of(found->node),
            .type = type,
            .serial = 0,
            .generation = 0,
        },
        context_tag(this) ^ listener_tag_bit);
}

std::expected<void, Error> Context::remove_listener(std::uint64_t listener) noexcept {
    return listeners_.remove(listener, context_tag(this) ^ listener_tag_bit);
}

bool Context::dispatch(rkui_event_type type, std::uint32_t slot, NodeIndex node,
                       std::uint64_t target, const EndDetails& details) noexcept {
    // A listener that the event adds gets only the next events.
    const std::uint64_t before = listeners_.next_serial();
    const std::uint32_t generation = documents_[slot].element_generation;
    const auto document_alive = [&] noexcept {
        return documents_[slot].document != nullptr &&
               documents_[slot].element_generation == generation;
    };
    bool called = false;
    for (NodeIndex current = node; current != no_node;
         current = documents_[slot].document->source().nodes()[current].parent) {
        std::uint64_t after = 0;
        while (const ListenerStore::Listener* listener =
                   listeners_.next(slot, current, type, after, before)) {
            after = listener->serial;
            const rkui_event event{
                .struct_size = sizeof(rkui_event),
                .type = type,
                .document = make_handle(slot, context_tag(this), documents_[slot].generation),
                .target = target,
                .current_element = source_element_handle(slot, current),
                .property_name = details.property.empty() ? nullptr : details.property.data(),
                .property_name_length = details.property.size(),
                .elapsed_time = details.elapsed,
                .animation_name = details.animation.empty() ? nullptr : details.animation.data(),
                .animation_name_length = details.animation.size(),
            };
            called = true;
            listener->function(listener->user_data, &event);
            // The listener can unload the document.
            if (!document_alive()) {
                return called;
            }
        }
    }
    return called;
}

void Context::add_pending(rkui_event_type type, std::uint32_t slot) noexcept {
    // When the host has no memory, the event is lost.
    if (!pending_events_.push_back(PendingEvent{
            .type = type,
            .slot = slot,
            .generation = documents_[slot].element_generation,
            .source = focus_source_,
            .target = focus_handle_,
        })) {
        return;
    }
}

std::expected<void, Error> Context::add_transition_ends() noexcept {
    std::size_t count = 0;
    for (const std::uint32_t slot : draw_order_.span()) {
        // With no listener for the event, the transitions that ended give
        // no work.
        Document& document = *documents_[slot].document;
        if (!listeners_.has_type(slot, RKUI_EVENT_TRANSITION_END)) {
            document.clear_ended_transitions();
        }
        count += document.ended_transitions().size();
    }
    if (count == 0) {
        return {};
    }
    if (const std::expected<void, Error> reserved = pending_events_.reserve_more(count);
        !reserved) {
        return reserved;
    }
    for (const std::uint32_t slot : draw_order_.span()) {
        Document& document = *documents_[slot].document;
        for (const EndedTransition& ended : document.ended_transitions()) {
            pending_events_.push_back_within_capacity(PendingEvent{
                .type = RKUI_EVENT_TRANSITION_END,
                .slot = slot,
                .generation = documents_[slot].element_generation,
                .source = document.source_of(ended.node),
                .target = element_handle(slot, ended.node),
                .property = ended.property,
                .elapsed = ended.elapsed,
            });
        }
        document.clear_ended_transitions();
    }
    return {};
}

void Context::dispatch_pending() noexcept {
    // A listener can move the focus again: its call dispatches its own
    // events, after the ones before it. A call inside a listener goes on
    // from the same next event, so that each event goes out once.
    while (pending_head_ < pending_events_.size()) {
        const PendingEvent event = pending_events_[pending_head_++];
        const DocumentSlot& slot = documents_[event.slot];
        if (slot.document == nullptr || slot.element_generation != event.generation) {
            continue;
        }
        dispatch(event.type, event.slot, event.source, event.target,
                 EndDetails{
                     .property = event.type == RKUI_EVENT_TRANSITION_END
                                     ? property_name(event.property)
                                     : std::string_view(),
                     .animation = {},
                     .elapsed = event.elapsed,
                 });
        // The change of a text input at a blur runs its data-on-change too.
        // The handle finds the input also in a data-for copy.
        if (event.type == RKUI_EVENT_CHANGE) {
            run_handler(event.slot, event.generation, event.target, HandlerEvent::change);
        }
    }
    pending_events_.clear();
    pending_head_ = 0;
}

void Context::run_handler(std::uint32_t slot, std::uint32_t generation, std::uint64_t target,
                          HandlerEvent event) noexcept {
    const Document* now = documents_[slot].document;
    if (now == nullptr || documents_[slot].element_generation != generation) {
        return;
    }
    const std::expected<ElementRef, Error> element = find_element(target);
    if (!element || element->document != now) {
        return;
    }
    for (NodeIndex node = element->node; node != no_node; node = now->dom().nodes()[node].parent) {
        if (const BindingPlan::HandlerCall* call = now->find_call(node, event); call != nullptr) {
            call_function(slot, node, *call);
            return;
        }
    }
}

std::expected<void, Error> Context::dispatch_animation_ends() noexcept {
    struct End {
        std::uint32_t slot;
        std::uint32_t generation;
        NodeIndex source;
        std::uint64_t target;
        std::size_t first_character;
        std::size_t name_length;
        float elapsed;
    };
    // Copies, because a function can change the documents and their styles, or
    // call rkui_update.
    Array<End> ends(allocator_, RKUI_MEMORY_TAG_CONTEXT);
    Array<char> names(allocator_, RKUI_MEMORY_TAG_CONTEXT);
    for (const std::uint32_t slot : draw_order_.span()) {
        const Document& document = *documents_[slot].document;
        if (!listeners_.has_type(slot, RKUI_EVENT_ANIMATION_END) &&
            !document.plan().has_call(HandlerEvent::animation_end)) {
            continue;
        }
        for (const EndedAnimation& ended : document.ended_animations()) {
            const std::string_view name = document.ended_name(ended);
            const std::size_t first = names.size();
            if (const std::expected<void, Error> added = names.append(name); !added) {
                return added;
            }
            if (const std::expected<void, Error> added = ends.push_back(End{
                    .slot = slot,
                    .generation = documents_[slot].element_generation,
                    .source = document.source_of(ended.node),
                    .target = element_handle(slot, ended.node),
                    .first_character = first,
                    .name_length = name.size(),
                    .elapsed = ended.elapsed,
                });
                !added) {
                return added;
            }
        }
    }
    for (const std::uint32_t slot : draw_order_.span()) {
        documents_[slot].document->clear_ended_animations();
    }
    for (const End& end : ends.span()) {
        const DocumentSlot& slot = documents_[end.slot];
        if (slot.document == nullptr || slot.element_generation != end.generation) {
            continue;
        }
        dispatch(RKUI_EVENT_ANIMATION_END, end.slot, end.source, end.target,
                 EndDetails{
                     .property = {},
                     .animation = std::string_view(names.data(), names.size())
                                      .substr(end.first_character, end.name_length),
                     .elapsed = end.elapsed,
                 });
        run_handler(end.slot, end.generation, end.target, HandlerEvent::animation_end);
    }
    return {};
}

// The items of one list are the item scopes with the same parent scope and
// list name.
Context::ListSizes Context::list_sizes(const BoundTree& tree, NodeIndex node) noexcept {
    ListSizes result;
    const std::span<const BindingScope> scopes = tree.scopes.span();
    for (std::uint32_t scope = tree.scope[node]; scopes[scope].kind != BindingScope::Kind::root;
         scope = scopes[scope].parent) {
        const BindingScope& item = scopes[scope];
        if (item.kind != BindingScope::Kind::item) {
            continue;
        }
        if (result.count == result.sizes.size()) {
            result.overflow = true;
            return result;
        }
        result.items.at(result.count) = item.item_index;
        result.sizes.at(result.count++) = static_cast<std::uint32_t>(
            std::ranges::count_if(scopes, [&](const BindingScope& other) noexcept {
                return other.kind == BindingScope::Kind::item && other.parent == item.parent &&
                       other.name.data() == item.name.data();
            }));
    }
    return result;
}

NodeIndex Context::keep_item(const Document& document, NodeIndex now,
                             const ListSizes& sizes) noexcept {
    return now != no_node && !sizes.overflow && list_sizes(document.tree(), now) == sizes ? now
                                                                                          : no_node;
}

NodeIndex Context::dispatch_event(rkui_event_type type, std::uint32_t slot, NodeIndex node,
                                  HandlerEvent event, bool* out_heard) noexcept {
    const Document& document = *documents_[slot].document;
    NodeIndex outside = node;
    bool copy_handler = false;
    while (outside != no_node && document.is_copy(outside)) {
        copy_handler = copy_handler || document.find_call(outside, event) != nullptr;
        outside = document.dom().nodes()[outside].parent;
    }
    EventFrame frame{
        .target = PointerTarget{.slot = slot, .node = node},
        .generation = documents_[slot].element_generation,
        .outside_source = outside == no_node ? no_node : document.source_of(outside),
        .list_sizes = list_sizes(document.tree(), node),
        .copy_handler = copy_handler,
        .outer = events_,
    };
    events_ = &frame;
    const bool heard =
        dispatch(type, slot, document.source_of(node), element_handle(slot, node), EndDetails{});
    events_ = frame.outer;
    if (out_heard != nullptr) {
        *out_heard = heard;
    }
    // The listeners can unload the document, or change its nodes.
    const DocumentSlot& entry = documents_[slot];
    if (entry.document == nullptr || entry.element_generation != frame.generation) {
        return no_node;
    }
    if (frame.target.node != no_node) {
        return frame.target.node;
    }
    if (frame.copy_handler) {
        return no_node;
    }
    // The element is gone: the handlers of the elements around it still
    // run, as in a browser.
    const std::span<const Node> source = entry.document->source().nodes();
    for (NodeIndex up = frame.outside_source; up != no_node; up = source[up].parent) {
        if (const NodeIndex now = entry.document->bound_of_source(up); now != no_node) {
            return now;
        }
    }
    return no_node;
}

std::uint64_t Context::source_element_handle(std::uint32_t slot, NodeIndex node) const noexcept {
    return make_element_handle(
        slot, element_check(documents_[slot].element_generation, context_tag(this)), node);
}

std::expected<Context::ElementRef, Error>
Context::find_element(std::uint64_t handle) const noexcept {
    const std::uint64_t slot_index = (handle >> element_slot_shift) & element_slot_mask;
    const std::uint64_t node_plus_one = handle & element_node_mask;
    if (node_plus_one == 0 || slot_index >= documents_.size()) {
        return std::unexpected(Error::invalid_handle);
    }
    const DocumentSlot& slot = documents_[static_cast<std::size_t>(slot_index)];
    if (slot.document == nullptr) {
        return std::unexpected(Error::invalid_handle);
    }
    const std::uint64_t field = node_plus_one - 1;
    const Document& document = *slot.document;
    NodeIndex node = no_node;
    if ((field & element_copy_bit) != 0) {
        node = static_cast<NodeIndex>(field & copy_node_mask);
        if (field != copy_field(node, document.structure_generation()) ||
            static_cast<std::uint16_t>(handle >> element_check_shift) !=
                copy_check(slot.element_generation, context_tag(this),
                           document.structure_generation()) ||
            node >= document.dom().nodes().size() || !document.is_copy(node)) {
            return std::unexpected(Error::invalid_handle);
        }
    } else {
        if ((handle >> element_check_shift) !=
            element_check(slot.element_generation, context_tag(this))) {
            return std::unexpected(Error::invalid_handle);
        }
        // While data-if removes the element, the handle finds nothing.
        node = document.bound_of_source(static_cast<NodeIndex>(field));
    }
    if (node == no_node || document.dom().nodes()[node].kind != NodeKind::element) {
        return std::unexpected(Error::invalid_handle);
    }
    return ElementRef{
        .document = &document,
        .slot = static_cast<std::uint32_t>(slot_index),
        .node = node,
    };
}

std::expected<std::size_t, Error> Context::computed_style(std::uint64_t element,
                                                          std::string_view name, char* buffer,
                                                          std::size_t capacity) noexcept {
    const std::expected<ElementRef, Error> found = find_element(element);
    if (!found) {
        return std::unexpected(found.error());
    }
    const ComputedStyles& computed = found->document->computed();
    const LayoutBox* box = &found->document->boxes()[found->node];
    const bool is_item = found->document->is_item(found->node);
    // Measure first, so that a buffer that is too small gets no part of the
    // value.
    TextWriter measure(nullptr, 0);
    if (const std::expected<void, Error> written = computed.write_property(
            found->node, name, measure, box, is_item, found->document->styles());
        !written) {
        return std::unexpected(written.error());
    }
    if (measure.length() <= capacity) {
        TextWriter writer(buffer, capacity);
        if (const std::expected<void, Error> written = computed.write_property(
                found->node, name, writer, box, is_item, found->document->styles());
            !written) {
            return std::unexpected(written.error());
        }
    }
    return measure.length();
}

std::expected<LayoutBox, Error> Context::element_layout(std::uint64_t element) noexcept {
    const std::expected<ElementRef, Error> found = find_element(element);
    if (!found) {
        return std::unexpected(found.error());
    }
    return found->document->boxes()[found->node];
}

std::expected<void, Error> Context::set_scroll(std::uint64_t element, float x_offset,
                                               float y_offset) noexcept {
    const std::expected<ElementRef, Error> found = find_element(element);
    if (!found) {
        return std::unexpected(found.error());
    }
    documents_[found->slot].document->scroll_to(found->node, x_offset, y_offset);
    dirty_ = true;
    full_paint_ = true;
    scrolled_ = true;
    show_focus_ = false;
    return {};
}

void Context::set_viewport(const Viewport& viewport) noexcept {
    const bool same_media = viewport.width == viewport_.width &&
                            viewport.height == viewport_.height &&
                            viewport.pixel_ratio == viewport_.pixel_ratio;
    if (same_media && viewport.bitmap_text_limit == viewport_.bitmap_text_limit) {
        return;
    }
    viewport_ = viewport;
    // The bitmap text limit changes only the glyphs of the draw list.
    viewport_changed_ = viewport_changed_ || !same_media;
    dirty_ = true;
    full_paint_ = true;
}

std::expected<void, Error> Context::read_models() noexcept {
    struct Warner {
        static void warn(void* user_data, std::string_view message) noexcept {
            static_cast<const Context*>(user_data)->report(
                {}, Diagnostic{
                        .severity = Severity::warning,
                        .position = SourcePosition{.line = 0, .column = 0},
                        .message = message,
                    });
        }
    };
    const BusyScope busy(busy_);
    return models_.read(WarningSink{.user_data = this, .warn = &Warner::warn});
}

BindingHost Context::binding_host(BindingCall& call) noexcept {
    return BindingHost{
        .models = &models_,
        .user_data = &call,
        .call = &call_for_binding,
        .end_values = &end_binding_values,
        .localize = localization_.has_lookup() ? &localize_for_binding : nullptr,
    };
}

std::expected<std::string_view, Error> Context::keep_call_text(std::string_view text) noexcept {
    if (call_texts_used_ == call_texts_.size()) {
        if (!call_texts_.push_back(OwnedText{.data = nullptr, .size = 0, .capacity = 0})) {
            return std::unexpected(Error::out_of_memory);
        }
    }
    OwnedText& block = call_texts_[call_texts_used_];
    const std::size_t size = valid_utf8_size(text);
    if (size > block.capacity) {
        const std::expected<char*, Error> data =
            allocator_.allocate_array<char>(size, RKUI_MEMORY_TAG_BINDING);
        if (!data) {
            return std::unexpected(data.error());
        }
        if (block.data != nullptr) {
            allocator_.deallocate_array(block.data, block.capacity, RKUI_MEMORY_TAG_BINDING);
        }
        block = OwnedText{.data = *data, .size = 0, .capacity = size};
    }
    copy_valid_utf8(text, block.data);
    block.size = size;
    ++call_texts_used_;
    return block.view();
}

std::expected<rkui_value, NotFound> Context::call_for_binding(void* user_data,
                                                              std::string_view name,
                                                              std::span<const rkui_value> arguments,
                                                              NodeIndex element) noexcept {
    const auto* call = static_cast<const BindingCall*>(user_data);
    Context& context = *call->context;
    const HostFunction* function = context.find_function(name);
    if (function == nullptr) {
        return std::unexpected(NotFound::not_found);
    }
    const DocumentSlot& slot = context.documents_[call->slot];
    rkui_value result = boolean_value(false);
    const rkui_call data{
        .struct_size = sizeof(rkui_call),
        .argument_count = static_cast<std::uint32_t>(arguments.size()),
        .name = name.data(),
        .name_length = name.size(),
        .arguments = arguments.data(),
        .document = make_handle(call->slot, context_tag(&context), slot.generation),
        .element = element == no_node
                       ? 0
                       : make_element_handle(
                             call->slot,
                             element_check(slot.element_generation + (call->next_tree ? 1U : 0U),
                                           context_tag(&context)),
                             element),
        .result = &result,
    };
    function->function(function->user_data, &data);
    if (result.type == RKUI_VALUE_STRING) {
        const std::string_view text = result.string == nullptr
                                          ? std::string_view()
                                          : std::string_view(result.string, result.string_length);
        const bool bad = first_invalid_utf8(text) != std::string_view::npos;
        if (bad && !function->reported_bad_text) {
            context.report({}, Diagnostic{
                                   .severity = Severity::warning,
                                   .position = SourcePosition{.line = 0, .column = 0},
                                   .message = MessageBuilder()
                                                  .append("the text result of the function '")
                                                  .append(name)
                                                  .append("' is not valid UTF-8: each bad byte "
                                                          "shows as U+FFFD")
                                                  .view(),
                               });
        }
        // One warning for each function: its calls run at each update.
        function->reported_bad_text = function->reported_bad_text || bad;
        const std::expected<std::string_view, Error> kept = context.keep_call_text(text);
        // With no memory for the text, the result is an empty text.
        result = string_value(kept ? *kept : std::string_view());
    } else if (result.type != RKUI_VALUE_NUMBER && result.type != RKUI_VALUE_BOOLEAN) {
        result = boolean_value(false);
    }
    // Only the field of the type has a meaning.
    if (result.type == RKUI_VALUE_BOOLEAN) {
        result = boolean_value(result.boolean != 0);
    } else if (result.type == RKUI_VALUE_NUMBER) {
        result = number_value(result.number);
    }
    return result;
}

void Context::end_binding_values(void* user_data) noexcept {
    static_cast<const BindingCall*>(user_data)->context->call_texts_used_ = 0;
}

std::expected<BindingHost::LocalizedText, NotFound>
Context::localize_for_binding(void* user_data, std::string_view key) noexcept {
    Context& context = *static_cast<const BindingCall*>(user_data)->context;
    const std::expected<std::string_view, NotFound> text = context.localization_.lookup(key);
    if (!text) {
        return std::unexpected(text.error());
    }
    const std::expected<std::string_view, Error> kept = context.keep_call_text(*text);
    // With no memory for the text, the text is empty.
    return BindingHost::LocalizedText{
        .text = kept ? *kept : std::string_view(),
        .bad_utf8 = first_invalid_utf8(*text) != std::string_view::npos,
    };
}

std::expected<void, Error> Context::set_language(std::string_view language) noexcept {
    if (const std::expected<void, Error> set = localization_.set_language(language); !set) {
        return set;
    }
    for (const DocumentSlot& slot : documents_.span()) {
        if (slot.document != nullptr) {
            slot.document->language_changed();
        }
    }
    return {};
}

std::expected<bool, Error> Context::bind_documents() noexcept {
    bool changed_any = false;
    for (const std::uint32_t index : draw_order_.span()) {
        Document& document = *documents_[index].document;
        if (!document.needs_bind(models_.version())) {
            continue;
        }
        FileDiagnostics file_diagnostics{.context = this, .path = document.path()};
        const DiagnosticSink diagnostics(&FileDiagnostics::report, &file_diagnostics);
        BindingCall call{.context = this, .slot = index};
        busy_ = true;
        const std::expected<Document::BindChange, Error> changed =
            document.bind(binding_host(call), models_.version(), viewport_, diagnostics);
        busy_ = false;
        if (!changed) {
            return std::unexpected(changed.error());
        }
        if (*changed != Document::BindChange::none) {
            remap_events(index, document, *changed);
        }
        if (*changed == Document::BindChange::nodes) {
            remap_targets(index, document);
        }
        if (*changed != Document::BindChange::none) {
            changed_any = true;
            dirty_ = true;
            // A change of only text can patch the draw list.
            full_paint_ = full_paint_ || *changed != Document::BindChange::text;
        }
    }
    for (const std::uint32_t index : draw_order_.span()) {
        if (documents_[index].document->end_pending()) {
            dirty_ = true;
            full_paint_ = true;
        }
    }
    return changed_any;
}

void Context::remap_events(std::uint32_t slot, const Document& document,
                           Document::BindChange change) noexcept {
    // The items of a list can also change with the same nodes, when data-if
    // hides some of them.
    const auto now = [&](NodeIndex node, const ListSizes& sizes) noexcept {
        return keep_item(
            document, change == Document::BindChange::nodes ? document.remap(node) : node, sizes);
    };
    for (EventFrame* frame = events_; frame != nullptr; frame = frame->outer) {
        if (frame->target.slot == slot && frame->target.node != no_node) {
            frame->target.node = now(frame->target.node, frame->list_sizes);
        }
    }
    for (HeldPress* press : {&pointer_press_, &accept_press_}) {
        if (press->target.slot == slot) {
            press->target.node = now(press->target.node, press->list_sizes);
            if (press->target.node == no_node) {
                *press = HeldPress{};
            }
        }
    }
}

void Context::remap_targets(std::uint32_t slot, const Document& document) noexcept {
    const bool focused_here = focus_target_.slot == slot && focus_target_.node != no_node;
    for (PointerTarget* target : {
             &hover_target_,
             &press_target_,
             &focus_target_,
             &accept_target_,
             &slide_target_,
         }) {
        if (target->slot == slot && target->node != no_node) {
            target->node = document.remap(target->node);
            if (target->node == no_node) {
                *target = PointerTarget{};
            }
        }
    }
    if (!focused_here) {
        return;
    }
    if (has_focus()) {
        // A copy gets a new handle when the nodes change.
        focus_handle_ = element_handle(slot, focus_target_.node);
    } else {
        // The bindings removed the focused element, as a removal in a
        // browser: it gets a blur event.
        add_pending(RKUI_EVENT_BLUR, slot);
        focus_handle_ = 0;
        focus_source_ = no_node;
    }
}

std::expected<void, Error> Context::style_and_layout() noexcept {
    for (const std::uint32_t index : draw_order_.span()) {
        Document& document = *documents_[index].document;
        if (document.needs_restyle() && !viewport_changed_) {
            if (const std::expected<void, Error> restyled = document.restyle(viewport_);
                !restyled) {
                return restyled;
            }
        }
    }
    if (viewport_changed_) {
        // Lengths in vw and vh depend on the viewport. When the host has no
        // memory, the next update computes all styles again.
        for (const std::uint32_t index : draw_order_.span()) {
            if (const std::expected<void, Error> restyled =
                    documents_[index].document->restyle(viewport_, true);
                !restyled) {
                return restyled;
            }
        }
        viewport_changed_ = false;
    }
    for (const std::uint32_t index : draw_order_.span()) {
        Document& document = *documents_[index].document;
        // The shown styles of a restyle or a bind that had no memory for
        // the values of the transitions: never draw the styles without them.
        if (const std::expected<void, Error> shown = document.show_transitions(viewport_); !shown) {
            return shown;
        }
        if (document.needs_layout()) {
            if (const std::expected<void, Error> loaded = load_images(document); !loaded) {
                return loaded;
            }
            // Hit tests need the work space of the paint walk.
            const std::expected<void, Error> done =
                document.layout(viewport_).and_then([&] noexcept { return grow_layers(document); });
            if (!done) {
                return done;
            }
        }
    }
    return {};
}

std::expected<std::uint32_t, Error> Context::find_image(std::string_view url, std::string_view file,
                                                        SourcePosition position) noexcept {
    const std::string_view folder = folder_of(file);
    if (url.empty() || host_.textures.create == nullptr || host_.files.load == nullptr) {
        return 0;
    }
    Array<char> path(allocator_, RKUI_MEMORY_TAG_IMAGE);
    if (is_relative_path(url) &&
        !path.append(std::span<const char>(folder.data(), folder.size()))) {
        return std::unexpected(Error::out_of_memory);
    }
    if (!path.append(std::span<const char>(url.data(), url.size()))) {
        return std::unexpected(Error::out_of_memory);
    }
    normalize_path(path);
    const std::string_view resolved(path.data(), path.size());
    std::size_t index = 0;
    while (index < images_.size() &&
           std::string_view(images_[index].path, images_[index].path_size) != resolved) {
        ++index;
    }
    if (index < images_.size() && !images_[index].released) {
        return images_[index].texture != 0 ? static_cast<std::uint32_t>(index + 1) : 0;
    }
    if (index == images_.size()) {
        if (const std::expected<void, Error> reserved = images_.reserve_one_more(); !reserved) {
            return std::unexpected(reserved.error());
        }
        const std::expected<char*, Error> copy =
            allocator_.allocate_array<char>(resolved.size(), RKUI_MEMORY_TAG_IMAGE);
        if (!copy) {
            return std::unexpected(copy.error());
        }
        std::ranges::copy(resolved, *copy);
        images_.push_back_within_capacity(ImageFile{
            .path = *copy,
            .path_size = resolved.size(),
            .texture = 0,
            .width = 0,
            .height = 0,
            .released = true,
        });
    }
    ImageFile& image = images_[index];
    const std::expected<std::string_view, Error> problem = load_image_file(image);
    if (!problem) {
        return std::unexpected(problem.error());
    }
    image.released = false;
    if (!problem->empty()) {
        report(file, Diagnostic{
                         .severity = Severity::warning,
                         .position = position,
                         .message = MessageBuilder()
                                        .append("the image '")
                                        .append(resolved)
                                        .append("' is not loaded: ")
                                        .append(*problem)
                                        .view(),
                     });
    }
    return image.texture != 0 ? static_cast<std::uint32_t>(index + 1) : 0;
}

std::expected<std::string_view, Error> Context::load_image_file(ImageFile& image) noexcept {
    image.texture = 0;
    image.width = 0;
    image.height = 0;
    const std::expected<FileData, FileFailure> bytes =
        read_file(std::string_view(image.path, image.path_size));
    if (!bytes) {
        return "the file interface cannot give it";
    }
    const std::expected<DecodedImage, ImageFailure> decoded =
        decode_png(std::span(static_cast<const unsigned char*>(bytes->data), bytes->size),
                   image_work_, image_pixels_);
    host_.files.release(host_.files.user_data, bytes->data, bytes->size);
    if (!decoded) {
        switch (decoded.error()) {
        case ImageFailure::out_of_memory:
            return std::unexpected(Error::out_of_memory);
        case ImageFailure::too_large:
            return "it is larger than 8192 x 8192 px";
        case ImageFailure::not_png:
            break;
        }
        return "it is not a PNG file that the library can read";
    }
    std::uint64_t texture = 0;
    if (host_.textures.create(host_.textures.user_data, decoded->width, decoded->height,
                              RKUI_TEXTURE_FORMAT_RGBA8, &texture) != RKUI_OK) {
        // As for the glyph atlas: the image is not drawn, with no warning.
        return std::string_view();
    }
    constexpr std::size_t bytes_per_pixel = 4;
    image.texture = texture;
    image.width = decoded->width;
    image.height = decoded->height;
    host_.textures.update(host_.textures.user_data, texture, 0, 0, image.width, image.height,
                          image_pixels_.data(), std::size_t{image.width} * bytes_per_pixel);
    return std::string_view();
}

void Context::release_images(const Document* gone) noexcept {
    for (std::size_t index = 0; index < images_.size(); ++index) {
        ImageFile& image = images_[index];
        if (image.released) {
            continue;
        }
        const auto number = static_cast<std::uint32_t>(index + 1);
        bool used = false;
        for (const DocumentSlot& slot : documents_.span()) {
            if (slot.document == nullptr || slot.document == gone) {
                continue;
            }
            used =
                used || std::ranges::any_of(slot.document->node_images(),
                                            [number](const Document::NodeImages& images) noexcept {
                                                return images.background == number ||
                                                       images.content == number ||
                                                       images.frame == number;
                                            });
        }
        if (!used) {
            if (image.texture != 0) {
                host_.textures.destroy(host_.textures.user_data, image.texture);
            }
            image.texture = 0;
            image.released = true;
        }
    }
}

std::expected<void, Error> Context::load_images(Document& document) noexcept {
    if (const std::expected<void, Error> cleared = document.clear_images(); !cleared) {
        return cleared;
    }
    const std::span<const Node> nodes = document.dom().nodes();
    const std::span<const Style> styles = document.styles();
    for (NodeIndex node = 0; node < nodes.size(); ++node) {
        if (nodes[node].kind != NodeKind::element) {
            continue;
        }
        const Image& background = styles[node].background_image;
        if (background.type == ImageType::url) {
            // The value keeps no place in its file.
            const std::expected<std::uint32_t, Error> found =
                find_image(background.url, document.source_path(background.source),
                           SourcePosition{.line = 0, .column = 0});
            if (!found) {
                return std::unexpected(found.error());
            }
            document.node_images()[node].background = *found;
        }
        const NineSlice& slice = styles[node].nine_slice;
        if (!slice.url.empty()) {
            const std::expected<std::uint32_t, Error> found =
                find_image(slice.url, document.source_path(slice.source),
                           SourcePosition{.line = 0, .column = 0});
            if (!found) {
                return std::unexpected(found.error());
            }
            document.node_images()[node].frame = *found;
        }
        if (nodes[node].name_or_text != "img") {
            continue;
        }
        const Attribute* source = document.dom().find_attribute(nodes[node], "src");
        if (source == nullptr) {
            continue;
        }
        const std::expected<std::uint32_t, Error> found =
            find_image(source->value, document.path(), source->value_position);
        if (!found) {
            return std::unexpected(found.error());
        }
        document.node_images()[node].content = *found;
        if (*found != 0) {
            const ImageFile& image = images_[*found - 1];
            document.replaced_sizes()[node] = ReplacedSize{
                .width = static_cast<float>(image.width),
                .height = static_cast<float>(image.height),
            };
        }
    }
    return {};
}

std::expected<void, Error> Context::update(float delta_time) noexcept {
    // Time moves before the changes of this update: a transition that a
    // change starts now shows its start value in this frame.
    for (const std::uint32_t index : draw_order_.span()) {
        const std::expected<bool, Error> advanced =
            documents_[index].document->advance(static_cast<double>(delta_time), viewport_);
        if (!advanced) {
            return std::unexpected(advanced.error());
        }
        if (*advanced) {
            dirty_ = true;
            full_paint_ = true;
        }
    }
    // A function for an ended animation often removes its element: it runs
    // before the bindings, so that no frame shows the element after its end.
    if (const std::expected<void, Error> dispatched = dispatch_animation_ends(); !dispatched) {
        return dispatched;
    }
    // The events know their elements before the bindings change the nodes.
    if (const std::expected<void, Error> added = add_transition_ends(); !added) {
        return added;
    }
    const std::expected<void, Error> updated = update_frame();
    // The blur of a focused element that the update took away.
    dispatch_pending();
    return updated;
}

std::expected<void, Error> Context::update_frame() noexcept {
    if (const std::expected<void, Error> read = read_models(); !read) {
        return read;
    }
    const std::expected<bool, Error> bound = bind_documents();
    if (!bound) {
        return std::unexpected(bound.error());
    }
    if (!dirty_) {
        return {};
    }
    // After a failure, give an empty draw list, never a part of one or an
    // old one. The next update tries again, because the context is still
    // dirty.
    const auto fail = [this](Error error) noexcept {
        const bool had_draw_list = !commands_.empty();
        clear_draw_list();
        draw_groups_.clear();
        runs_kept_ = false;
        full_paint_ = true;
        draw_list_changed_ = draw_list_changed_ || had_draw_list;
        return std::unexpected(error);
    };
    if (const std::expected<void, Error> done = style_and_layout(); !done) {
        return fail(done.error());
    }
    // A focus move scrolls with the boxes of the focus style, as Chrome lays
    // out before focus() scrolls.
    if (show_focus_) {
        show_focus_ = false;
        scroll_into_view(focus_target_);
        if (const std::expected<void, Error> done = style_and_layout(); !done) {
            return fail(done.error());
        }
    }
    // A binding, a scroll or a reload can move an element under a pointer
    // that did not move, as in a browser: find the hover again with the new
    // boxes.
    const bool scrolled = scrolled_ || reloaded_;
    scrolled_ = false;
    reloaded_ = false;
    if ((*bound || scrolled) && pointer_inside_) {
        // The pointer did not move, so the new hover plays no sound.
        (void)move_pointer(pointer_x_, pointer_y_, false);
        if (const std::expected<void, Error> done = style_and_layout(); !done) {
            return fail(done.error());
        }
    }
    if (const std::expected<void, Error> settled = settle_reload_focus(); !settled) {
        return fail(settled.error());
    }
    // The new boxes can take the focus away, for example with display:
    // none or a data-if. Its document then gets its styles and boxes again.
    if (const std::uint32_t slot = focus_target_.slot; drop_lost_focus()) {
        Document& document = *documents_[slot].document;
        if (const std::expected<void, Error> restyled = document.restyle(viewport_); !restyled) {
            return fail(restyled.error());
        }
        if (const std::expected<void, Error> shown = document.show_transitions(viewport_); !shown) {
            return fail(shown.error());
        }
        if (const std::expected<void, Error> done = document.layout(viewport_); !done) {
            return fail(done.error());
        }
    }
    if (const std::expected<void, Error> painted = paint_frame(); !painted) {
        return fail(painted.error());
    }
    // Glyphs that did not fit in a full atlas are missing: the next update
    // draws again with a clear atlas. When the glyphs of one draw list do not
    // fit in a clear atlas, they stay missing.
    dirty_ = atlas_ != nullptr && atlas_->full() && !atlas_cleared_;
    full_paint_ = dirty_;
    draw_list_changed_ = true;
    return {};
}

std::expected<void, Error> Context::paint_frame() noexcept {
    // After a change of only text, only the runs of its containers paint
    // again, when nothing else changed.
    bool patched = false;
    if (!full_paint_) {
        const std::expected<bool, Error> done = patch_draw_list();
        if (!done) {
            return std::unexpected(done.error());
        }
        patched = *done;
    }
    if (!patched) {
        if (const std::expected<void, Error> built = build_draw_list(); !built) {
            return built;
        }
    }
    for (const std::uint32_t index : draw_order_.span()) {
        documents_[index].document->clear_paint_change();
    }
    full_paint_ = false;
    return {};
}

bool Context::pointer_move(float x_position, float y_position) noexcept {
    return move_pointer(x_position, y_position, true);
}

bool Context::move_pointer(float x_position, float y_position, bool hover_sound) noexcept {
    pointer_x_ = x_position;
    pointer_y_ = y_position;
    pointer_inside_ = true;
    // The element under the pointer is in the top document whose hit uses
    // the event. When no document uses it, it is the hit of the top
    // document, for example its body.
    std::size_t target_order = draw_order_.size();
    NodeIndex target = no_node;
    bool used = false;
    for (std::size_t order = draw_order_.size(); order-- > 0 && !used;) {
        const Document& document = *documents_[draw_order_[order]].document;
        const NodeIndex node = document.hit_test(x_position, y_position, viewport_, layers_.span(),
                                                 hit_points_.span());
        used = node != no_node && !Dom::is_html_or_body(document.dom().nodes()[node]);
        if (used || target == no_node) {
            target_order = order;
            target = node;
        }
    }
    for (std::size_t order = 0; order < draw_order_.size(); ++order) {
        Document& document = *documents_[draw_order_[order]].document;
        if (document.set_hover(order == target_order ? target : no_node)) {
            dirty_ = true;
            full_paint_ = true;
        }
    }
    const PointerTarget before = hover_target_;
    hover_target_ = target_order < draw_order_.size()
                        ? PointerTarget{.slot = draw_order_[target_order], .node = target}
                        : PointerTarget{};
    pointer_used_ = used;
    if (hover_sound) {
        play_hover_sound(before);
    }
    slide();
    return pointer_or_press_used();
}

bool Context::in_disabled_control(const Document& document, NodeIndex node) noexcept {
    const std::span<const Node> nodes = document.dom().nodes();
    for (NodeIndex up = node; up != no_node; up = nodes[up].parent) {
        if (document.dom().is_disabled(nodes[up])) {
            return true;
        }
    }
    return false;
}

Context::HeldPress Context::begin_press(const PointerTarget& target) noexcept {
    if (target.slot == no_slot || target.node == no_node) {
        return HeldPress{};
    }
    const Document& document = *documents_[target.slot].document;
    const bool enabled = !in_disabled_control(document, target.node);
    if (enabled) {
        (void)play_sound(RKUI_SOUND_PRESS, target.slot, target.node);
    }
    return HeldPress{
        .target = target,
        .list_sizes = list_sizes(document.tree(), target.node),
        .enabled = enabled,
        .sent = false,
        // A press in a disabled control and a release outside it can click
        // a parent of both.
        .clicks = true,
    };
}

void Context::send_press(HeldPress& press) noexcept {
    if (press.enabled && !press.sent) {
        press.sent = true;
        send_event(RKUI_EVENT_PRESS, HandlerEvent::press, press.target.slot, press.target.node);
    }
}

void Context::end_press(const HeldPress& press, const PointerTarget& release) noexcept {
    // The release function can move the elements under the pointer, so the
    // element of the click is known before it.
    PointerTarget clicked = press.clicks ? clicked_element(press.target, release) : PointerTarget{};
    if (press.sent && clicked.node == no_node) {
        send_event(RKUI_EVENT_RELEASE, HandlerEvent::release, press.target.slot, press.target.node);
    } else if (press.sent) {
        EventFrame frame = follow(clicked);
        events_ = &frame;
        const PointerTarget pressed =
            track_event(RKUI_EVENT_RELEASE, HandlerEvent::release, press.target);
        events_ = frame.outer;
        clicked = pressed.node == no_node ? PointerTarget{} : followed(frame, clicked.slot);
    }
    if (clicked.node != no_node) {
        click(clicked);
    }
}

void Context::play_hover_sound(const PointerTarget& before) noexcept {
    const PointerTarget& now = hover_target_;
    if (now.slot == no_slot || now.node == no_node) {
        return;
    }
    // The elements that had :hover before keep it: the walk stops at the
    // nearest element that holds the old and the new target. A parent comes
    // before its children, so the node with the larger index cannot hold the
    // other one.
    NodeIndex kept = no_node;
    if (before.slot == now.slot && before.node != no_node) {
        const std::span<const Node> nodes = documents_[now.slot].document->dom().nodes();
        NodeIndex first = before.node;
        NodeIndex second = now.node;
        while (first != second && first != no_node && second != no_node) {
            if (first > second) {
                first = nodes[first].parent;
            } else {
                second = nodes[second].parent;
            }
        }
        kept = first == second ? first : no_node;
    }
    (void)play_sound(RKUI_SOUND_HOVER, now.slot, now.node, kept);
}

bool Context::pointer_button(std::uint32_t button, bool pressed) noexcept {
    const bool used = press_or_release(button, pressed);
    dispatch_pending();
    return used;
}

bool Context::press_or_release(std::uint32_t button, bool pressed) noexcept {
    if (pressed) {
        pointer_input_ = true;
    }
    const std::uint32_t bit = 1U << button;
    // As in a browser, each press moves :active to the element under the
    // pointer, each release takes it away, and a press of another button
    // while the primary button is held stops its click.
    if (pressed && (buttons_held_ & bit) == 0) {
        // The press takes :active from the element of a held accept key, so
        // its release does not click, as in a browser.
        cancel_accept();
        if (button == RKUI_POINTER_BUTTON_PRIMARY) {
            // The sound comes first, before the events of the focus and of
            // a range under the pointer.
            pointer_press_ = begin_press(hover_target_);
            focus_on_press(hover_target_);
        } else {
            pointer_press_.clicks = false;
        }
        set_target_state(press_target_, &Document::set_active, no_node);
        press_target_ = hover_target_;
        press_used_ = pointer_or_press_used();
        set_target_state(press_target_, &Document::set_active, press_target_.node);
        buttons_held_ |= bit;
        // The host functions come last, so that they see the state after the
        // press. They can change that state, also with a release or a new
        // press.
        const bool used = pointer_or_press_used();
        if (button == RKUI_POINTER_BUTTON_PRIMARY) {
            start_slide(hover_target_);
            send_press(pointer_press_);
        }
        return used;
    }
    if (!pressed && (buttons_held_ & bit) != 0) {
        buttons_held_ &= ~bit;
        const bool used = pointer_used_ || press_used_;
        set_target_state(press_target_, &Document::set_active, no_node);
        press_target_ = PointerTarget{};
        if (button == RKUI_POINTER_BUTTON_PRIMARY) {
            // A host function can start a new press, so this one is out of
            // its place before the first function runs.
            HeldPress press = std::exchange(pointer_press_, HeldPress{});
            if (press.target.node == no_node) {
                end_slide();
                return used;
            }
            EventFrame frame = follow(press.target);
            frame.list_sizes = press.list_sizes;
            events_ = &frame;
            end_slide();
            events_ = frame.outer;
            press.target = followed(frame, press.target.slot);
            // The release and the click come last, so that the host
            // functions see the state after the release.
            if (press.target.node != no_node) {
                end_press(press, hover_target_);
            }
        }
        return used;
    }
    return pointer_or_press_used();
}

Context::PointerTarget Context::clicked_element(const PointerTarget& press,
                                                const PointerTarget& release) const noexcept {
    if (press.slot == no_slot || press.slot != release.slot || press.node == no_node ||
        release.node == no_node) {
        return PointerTarget{};
    }
    const Document& document = *documents_[press.slot].document;
    const std::span<const Node> nodes = document.dom().nodes();
    // A parent always comes before its children, so the node with the
    // larger index cannot hold the other one.
    NodeIndex first = press.node;
    NodeIndex second = release.node;
    while (first != second) {
        if (first == no_node || second == no_node) {
            return PointerTarget{};
        }
        if (first > second) {
            first = nodes[first].parent;
        } else {
            second = nodes[second].parent;
        }
    }
    return PointerTarget{.slot = press.slot, .node = first};
}

void Context::click(const PointerTarget& target) noexcept {
    const Document& document = *documents_[target.slot].document;
    const std::span<const Node> nodes = document.dom().nodes();
    // A label click that also clicks its control plays one click sound:
    // the sound of the label itself, else the sound of the control.
    bool click_sound = false;
    bool label_sound = false;
    if (label_click_control(document, target.node) != no_node) {
        label_sound =
            play_sound(RKUI_SOUND_CLICK, target.slot, target.node, nodes[target.node].parent);
        click_sound = true;
    }
    const PointerTarget clicked = activate(target, click_sound);
    if (clicked.node == no_node) {
        return;
    }
    // A click on a label that is not on its control focuses the control and
    // clicks it, as in a browser.
    const NodeIndex control = label_click_control(*documents_[clicked.slot].document, clicked.node);
    if (control == no_node) {
        return;
    }
    click_sound = label_sound;
    if (can_focus(clicked.slot, control)) {
        move_focus(PointerTarget{.slot = clicked.slot, .node = control});
    }
    (void)activate(PointerTarget{.slot = clicked.slot, .node = control}, click_sound);
}

NodeIndex Context::label_click_control(const Document& document, NodeIndex node) noexcept {
    const NodeIndex control = labeled_control(document, node);
    for (NodeIndex up = node; up != no_node && control != no_node;
         up = document.dom().nodes()[up].parent) {
        if (up == control) {
            return no_node;
        }
    }
    return control;
}

NodeIndex Context::labeled_control(const Document& document, NodeIndex node) noexcept {
    const Dom& dom = document.dom();
    const std::span<const Node> nodes = dom.nodes();
    NodeIndex label = node;
    while (label != no_node && nodes[label].name_or_text != "label") {
        label = nodes[label].parent;
    }
    if (label == no_node) {
        return no_node;
    }
    // The element of the for attribute, or the first form control in the
    // label.
    if (const Attribute* target = dom.find_attribute(nodes[label], "for"); target != nullptr) {
        const NodeIndex found = dom.find_by_id(target->value);
        return found != no_node && Dom::is_form_control(nodes[found]) ? found : no_node;
    }
    for (NodeIndex inside = label + 1; inside < nodes.size(); ++inside) {
        NodeIndex parent = nodes[inside].parent;
        while (parent != no_node && parent != label) {
            parent = nodes[parent].parent;
        }
        if (parent == no_node) {
            return no_node;
        }
        if (Dom::is_form_control(nodes[inside])) {
            return inside;
        }
    }
    return no_node;
}

Context::PointerTarget Context::activate(const PointerTarget& target, bool& click_sound) noexcept {
    const Document& document = *documents_[target.slot].document;
    const std::span<const Node> nodes = document.dom().nodes();
    // A click in a disabled form control does nothing, as in a browser.
    if (in_disabled_control(document, target.node)) {
        return PointerTarget{.slot = target.slot, .node = no_node};
    }
    if (!click_sound) {
        click_sound = play_sound(RKUI_SOUND_CLICK, target.slot, target.node);
    }
    // A click toggles a checkbox before the listeners run, so that they see
    // the new state, and then gives input and change, as in a browser.
    const bool toggled =
        control_type(document.dom(), nodes[target.node]) == ControlType::checkbox &&
        toggle_checkbox(target.slot, target.node);
    const PointerTarget clicked = track_event(RKUI_EVENT_CLICK, HandlerEvent::click, target);
    if (toggled && clicked.node != no_node) {
        (void)play_sound(RKUI_SOUND_INPUT, clicked.slot, clicked.node);
        const PointerTarget changed = track_event(RKUI_EVENT_INPUT, HandlerEvent::input, clicked);
        // The listeners can unload the document or change its nodes: the
        // caller gets the element after them.
        return changed.node != no_node
                   ? track_event(RKUI_EVENT_CHANGE, HandlerEvent::change, changed)
                   : changed;
    }
    return clicked;
}

bool Context::play_sound(rkui_sound_event event, std::uint32_t slot, NodeIndex node,
                         NodeIndex stop) noexcept {
    if (host_.sounds.play == nullptr || slot == no_slot) {
        return false;
    }
    const Document& document = *documents_[slot].document;
    const std::span<const Node> nodes = document.dom().nodes();
    const ComputedStyles& computed = document.computed();
    for (NodeIndex up = node; up != no_node && up != stop; up = nodes[up].parent) {
        // A node that the last update did not style has no sound yet.
        if (up >= computed.styles().size()) {
            continue;
        }
        const std::string_view name = computed.sound_name(up, event);
        if (name.empty()) {
            continue;
        }
        const rkui_sound sound{
            .struct_size = sizeof(rkui_sound),
            .event = event,
            .name = name.data(),
            .name_length = name.size(),
            .document = make_handle(slot, context_tag(this), documents_[slot].generation),
            .element = element_handle(slot, up),
        };
        // The callback can only read, so the document stays as it is.
        const BusyScope busy(busy_);
        host_.sounds.play(host_.sounds.user_data, &sound);
        return true;
    }
    return false;
}

void Context::send_event(rkui_event_type type, HandlerEvent event, std::uint32_t slot,
                         NodeIndex node) noexcept {
    const NodeIndex from = dispatch_event(type, slot, node, event);
    if (from == no_node) {
        return;
    }
    const Document& now = *documents_[slot].document;
    for (NodeIndex up = from; up != no_node; up = now.dom().nodes()[up].parent) {
        if (const BindingPlan::HandlerCall* call = now.find_call(up, event); call != nullptr) {
            call_function(slot, up, *call);
            return;
        }
    }
}

Context::PointerTarget Context::track_event(rkui_event_type type, HandlerEvent event,
                                            const PointerTarget& target) noexcept {
    // The frame follows the element when the listeners or the function
    // change the nodes.
    EventFrame frame = follow(target);
    events_ = &frame;
    send_event(type, event, target.slot, target.node);
    events_ = frame.outer;
    return followed(frame, target.slot);
}

Context::EventFrame Context::follow(const PointerTarget& target) const noexcept {
    return EventFrame{
        .target = target,
        .generation = documents_[target.slot].element_generation,
        .outside_source = no_node,
        .list_sizes = list_sizes(documents_[target.slot].document->tree(), target.node),
        .copy_handler = false,
        .outer = events_,
    };
}

Context::PointerTarget Context::followed(const EventFrame& frame,
                                         std::uint32_t slot) const noexcept {
    const DocumentSlot& entry = documents_[slot];
    if (entry.document == nullptr || entry.element_generation != frame.generation) {
        return PointerTarget{.slot = slot, .node = no_node};
    }
    return frame.target;
}

void Context::start_slide(const PointerTarget& press) noexcept {
    if (press.slot == no_slot || press.node == no_node) {
        return;
    }
    const Document& document = *documents_[press.slot].document;
    const Node& element = document.dom().nodes()[press.node];
    if (control_type(document.dom(), element) != ControlType::range ||
        document.dom().is_disabled(element)) {
        return;
    }
    slide_target_ = press;
    slide_start_ = document.range_value(press.node);
    slide();
}

void Context::end_slide() noexcept {
    const PointerTarget target = slide_target_;
    slide_target_ = PointerTarget{};
    if (target.slot == no_slot || target.node == no_node ||
        documents_[target.slot].document->range_value(target.node) == slide_start_) {
        return;
    }
    send_event(RKUI_EVENT_CHANGE, HandlerEvent::change, target.slot, target.node);
}

void Context::slide() noexcept {
    if (slide_target_.slot == no_slot || slide_target_.node == no_node) {
        return;
    }
    const Document& document = *documents_[slide_target_.slot].document;
    const NodeIndex node = slide_target_.node;
    // A range that got disabled stops the move, and gives change for the
    // value so far, as in Chrome.
    if (document.dom().is_disabled(document.dom().nodes()[node])) {
        end_slide();
        return;
    }
    // A transform with no inverse leaves the value as it is.
    const std::expected<Point, NoInverse> local =
        document.local_point(node, pointer_x_, pointer_y_);
    if (!local) {
        return;
    }
    const LayoutBox& box = document.boxes()[node];
    const float track = box.width - range_thumb_width;
    const float offset = static_cast<float>(local->x) - box.x - (range_thumb_width / 2.0F);
    const double fraction =
        track > 0.0F ? std::clamp(static_cast<double>(offset / track), 0.0, 1.0) : 0.0;
    const Node& element = document.dom().nodes()[node];
    const RangeRules rules = RangeRules::of(document.dom(), element);
    (void)change_range(slide_target_.slot, node,
                       rules.sanitize((rules.min * (1.0 - fraction)) + (rules.max * fraction)));
}

void Context::note_key_input() noexcept {
    // As in Chrome, input from a key also shows the focus ring of the
    // element that has the focus now.
    pointer_input_ = false;
    // The draw list then needs the ring.
    if ((!focus_visible_ && has_focus())) {
        dirty_ = true;
        full_paint_ = true;
        documents_[focus_target_.slot].document->set_focus_visible(true);
    }
    focus_visible_ = true;
}

bool Context::key(std::uint32_t key) noexcept {
    note_key_input();
    if (!has_focus()) {
        return false;
    }
    const std::uint32_t slot = focus_target_.slot;
    const NodeIndex node = focus_target_.node;
    Document& document = *documents_[slot].document;
    if (control_type(document.dom(), document.dom().nodes()[node]) != ControlType::text) {
        return false;
    }
    const std::string_view text = document.input_text(node);
    const std::uint32_t caret = document.input_caret(node);
    // The start of the character before the caret, and the end of the
    // character after it.
    std::uint32_t before = caret;
    while (before > 0) {
        --before;
        if (!is_utf8_continuation_byte(text[before])) {
            break;
        }
    }
    const std::uint32_t after =
        caret < text.size() ? caret + static_cast<std::uint32_t>(utf8_form_length(text, caret))
                            : caret;
    switch (key) {
    case RKUI_KEY_BACKSPACE:
    case RKUI_KEY_DELETE: {
        const std::uint32_t from = key == RKUI_KEY_BACKSPACE ? before : caret;
        const std::uint32_t until = key == RKUI_KEY_BACKSPACE ? caret : after;
        edit_text_.clear();
        if (from != until && edit_text_.append(std::span<const char>(text.substr(0, from))) &&
            edit_text_.append(std::span<const char>(text.substr(until)))) {
            change_input(slot, node, from);
        }
        break;
    }
    case RKUI_KEY_LEFT:
        document.set_input_caret(node, before);
        break;
    case RKUI_KEY_RIGHT:
        document.set_input_caret(node, after);
        break;
    case RKUI_KEY_HOME:
        document.set_input_caret(node, 0);
        break;
    case RKUI_KEY_END:
        document.set_input_caret(node, static_cast<std::uint32_t>(text.size()));
        break;
    default:
        if (const std::uint64_t hash = text_hash(text);
            hash != document.control(node).change_base) {
            document.control(node).change_base = hash;
            send_event(RKUI_EVENT_CHANGE, HandlerEvent::change, slot, node);
        }
        break;
    }
    dirty_ = true;
    full_paint_ = true;
    return true;
}

bool Context::text_input(std::string_view text) noexcept {
    note_key_input();
    if (!has_focus()) {
        return false;
    }
    const Document& document = *documents_[focus_target_.slot].document;
    const NodeIndex node = focus_target_.node;
    if (control_type(document.dom(), document.dom().nodes()[node]) != ControlType::text) {
        return false;
    }
    const std::string_view now = document.input_text(node);
    const std::uint32_t caret = document.input_caret(node);
    // A full bound text takes no more characters: only the whole characters
    // that fit go in.
    const std::size_t room = control_text_room(focus_target_.slot, node);
    const std::size_t free = room > now.size() ? room - now.size() : 0;
    edit_text_.clear();
    bool added = edit_text_.append(std::span<const char>(now.substr(0, caret))).has_value();
    std::size_t inserted = 0;
    // A text input has one line: control characters do not go in.
    for (std::size_t index = 0; index < text.size();) {
        const std::size_t size = utf8_form_length(text, index);
        const auto byte = static_cast<unsigned char>(text[index]);
        constexpr unsigned char first_printable = 0x20;
        constexpr unsigned char delete_character = 0x7f;
        if (inserted + size > free) {
            break;
        }
        if (byte >= first_printable && byte != delete_character) {
            added = added &&
                    edit_text_.append(std::span<const char>(text.data() + index, size)).has_value();
            inserted += size;
        }
        index += size;
    }
    const auto new_caret = static_cast<std::uint32_t>(edit_text_.size());
    added =
        added && edit_text_.append(std::span<const char>(now.data() + caret, now.size() - caret))
                     .has_value();
    if (added) {
        change_input(focus_target_.slot, node, new_caret);
    }
    return true;
}

void Context::change_input(std::uint32_t slot, NodeIndex node, std::uint32_t caret) noexcept {
    Document& document = *documents_[slot].document;
    const std::string_view text(edit_text_.data(), edit_text_.size());
    if (text == document.input_text(node)) {
        return;
    }
    const bool bound = !document.plan().control_value_name(document.source_of(node)).empty();
    if (bound && !write_control(slot, node, string_value(text))) {
        return;
    }
    if (bound) {
        document.set_written_text(node, text);
    }
    if (!document.set_input_text(node, text, caret, bound)) {
        return;
    }
    dirty_ = true;
    full_paint_ = true;
    (void)play_sound(RKUI_SOUND_INPUT, slot, node);
    send_event(RKUI_EVENT_INPUT, HandlerEvent::input, slot, node);
}

std::size_t Context::control_text_room(std::uint32_t slot, NodeIndex node) const noexcept {
    const Document& document = *documents_[slot].document;
    const std::string_view name = document.plan().control_value_name(document.source_of(node));
    if (name.empty()) {
        return std::numeric_limits<std::size_t>::max();
    }
    const WriteTarget target =
        find_write_target(document.tree().scopes.span(), document.tree().scope[node], name);
    return models_.text_room(target.model, name);
}

bool Context::step_focused_range(bool upward) noexcept {
    if (!has_focus()) {
        return false;
    }
    const Document& document = *documents_[focus_target_.slot].document;
    const NodeIndex node = focus_target_.node;
    const Node& element = document.dom().nodes()[node];
    if (control_type(document.dom(), element) != ControlType::range) {
        return false;
    }
    const RangeRules rules = RangeRules::of(document.dom(), element);
    // With step="any", a key moves one hundredth of the range, as in Chrome.
    constexpr double any_steps = 100.0;
    const double step = rules.step > 0.0 ? rules.step : (rules.max - rules.min) / any_steps;
    const double now = document.range_value(node);
    const PointerTarget changed =
        change_range(focus_target_.slot, node, rules.sanitize(upward ? now + step : now - step));
    if (changed.node != no_node) {
        send_event(RKUI_EVENT_CHANGE, HandlerEvent::change, changed.slot, changed.node);
    }
    return true;
}

Context::PointerTarget Context::change_range(std::uint32_t slot, NodeIndex node,
                                             double value) noexcept {
    Document& document = *documents_[slot].document;
    if (value == document.range_value(node)) {
        return PointerTarget{.slot = slot, .node = no_node};
    }
    const bool bound = !document.plan().control_value_name(document.source_of(node)).empty();
    // The host value can hold another number, for example an int32: the
    // range shows that number, and a write that keeps the value changes
    // nothing.
    rkui_value stored = number_value(value);
    if (bound && !write_control(slot, node, number_value(value), &stored)) {
        return PointerTarget{.slot = slot, .node = no_node};
    }
    const double shown = stored.type == RKUI_VALUE_NUMBER ? stored.number : value;
    if (shown == document.range_value(node)) {
        return PointerTarget{.slot = slot, .node = no_node};
    }
    document.set_range_value(node, shown, bound);
    dirty_ = true;
    full_paint_ = true;
    (void)play_sound(RKUI_SOUND_INPUT, slot, node);
    return track_event(RKUI_EVENT_INPUT, HandlerEvent::input,
                       PointerTarget{.slot = slot, .node = node});
}

bool Context::toggle_checkbox(std::uint32_t slot, NodeIndex node) noexcept {
    Document& document = *documents_[slot].document;
    const std::string_view name = document.plan().control_value_name(document.source_of(node));
    if (name.empty()) {
        document.toggle_checked(node);
        dirty_ = true;
        full_paint_ = true;
        return true;
    }
    const bool checked = (document.states()[node] & element_state_checked) == 0;
    if (!write_control(slot, node, boolean_value(checked))) {
        return false;
    }
    document.set_checked(node, checked);
    dirty_ = true;
    full_paint_ = true;
    return true;
}

bool Context::write_control(std::uint32_t slot, NodeIndex node, const rkui_value& value,
                            rkui_value* stored) noexcept {
    Document& document = *documents_[slot].document;
    const std::string_view name = document.plan().control_value_name(document.source_of(node));
    const WriteTarget target =
        find_write_target(document.tree().scopes.span(), document.tree().scope[node], name);
    MessageBuilder message;
    message.append("the player cannot change '").append(name);
    if (target.item) {
        message.append("': the library cannot write a value of a data-for item");
    } else {
        const WriteResult result = models_.write(target.model, name, value, stored);
        if (result == WriteResult::written) {
            return true;
        }
        if (result == WriteResult::not_found) {
            return false;
        }
        message.append("' in the model '").append(target.model).append("': ");
        if (result == WriteResult::not_writable) {
            message.append("its binding needs RKUI_BINDING_WRITABLE");
        } else {
            switch (control_type(document.dom(), document.dom().nodes()[node])) {
            case ControlType::checkbox:
                message.append("a checkbox needs a boolean or number binding");
                break;
            case ControlType::range:
                message.append("a range needs a number binding");
                break;
            default:
                message.append("a text input needs a text binding");
                break;
            }
        }
    }
    if (!document.control(node).reported_write) {
        document.control(node).reported_write = true;
        report(document.path(),
               Diagnostic{
                   .severity = Severity::warning,
                   .position = document.plan().control_value_position(document.source_of(node)),
                   .message = message.view(),
               });
    }
    return false;
}

const Context::HostFunction* Context::find_function(std::string_view name) const noexcept {
    for (const HostFunction& registered : functions_.span()) {
        if (std::string_view(registered.name, registered.name_size) == name) {
            return &registered;
        }
    }
    return nullptr;
}

std::uint64_t Context::element_handle(std::uint32_t slot, NodeIndex node) const noexcept {
    const DocumentSlot& entry = documents_[slot];
    const Document& document = *entry.document;
    if (document.is_copy(node)) {
        return make_element_handle(slot,
                                   copy_check(entry.element_generation, context_tag(this),
                                              document.structure_generation()),
                                   copy_field(node, document.structure_generation()));
    }
    return make_element_handle(slot, element_check(entry.element_generation, context_tag(this)),
                               document.source_of(node));
}

void Context::call_function(std::uint32_t slot, NodeIndex node,
                            const BindingPlan::HandlerCall& call) noexcept {
    Document* document = documents_[slot].document;
    const HostFunction* function = find_function(call.name);
    if (function == nullptr) {
        report(document->path(), Diagnostic{
                                     .severity = Severity::error,
                                     .position = call.position,
                                     .message = MessageBuilder()
                                                    .append("the function '")
                                                    .append(call.name)
                                                    .append("' is not registered")
                                                    .view(),
                                 });
        return;
    }
    // The arguments read the values of the bound tree at the click. A call
    // in an argument runs as a call of a binding.
    struct ClickScope {
        const Context* context = nullptr;
        std::string_view path;
        const ModelStore* models = nullptr;
        const BoundTree* tree = nullptr;
        std::uint32_t scope = 0;
        BindingCall* call = nullptr;
        NodeIndex element = no_node;
        LookupInfo info{};
        static std::expected<rkui_value, NotFound> find(void* user_data,
                                                        std::string_view name) noexcept {
            auto* self = static_cast<ClickScope*>(user_data);
            return find_bound_value(*self->models, self->tree->scopes.span(), self->scope, name,
                                    self->info);
        }
        static void report(void* user_data, const EvaluationError& error) noexcept {
            const auto* self = static_cast<const ClickScope*>(user_data);
            MessageBuilder message;
            write_evaluation_error(message, error, self->info);
            self->context->report(self->path, Diagnostic{
                                                  .severity = Severity::error,
                                                  .position = error.position,
                                                  .message = message.view(),
                                              });
        }
        static std::expected<rkui_value, NotFound> call_host(void* user_data, std::string_view name,
                                                             std::span<const rkui_value> arguments,
                                                             SourcePosition /*position*/) noexcept {
            const auto* self = static_cast<const ClickScope*>(user_data);
            return call_for_binding(self->call, name, arguments, self->element);
        }
    };
    BindingCall binding_call{.context = this, .slot = slot};
    ClickScope click_scope{
        .context = this,
        .path = document->path(),
        .models = &models_,
        .tree = &document->tree(),
        .scope = document->tree().scope[node],
        .call = &binding_call,
        .element = document->is_copy(node) ? no_node : document->source_of(node),
        .info = LookupInfo{.silent = false, .item_name = {}, .model_name = {}},
    };
    const ExpressionScope scope{
        .user_data = &click_scope,
        .find = &ClickScope::find,
        .call = &ClickScope::call_host,
        .report = &ClickScope::report,
    };
    std::array<rkui_value, max_call_arguments> arguments{};
    busy_ = true;
    const std::expected<std::size_t, EvaluationError> count =
        document->plan().expressions().evaluate_arguments(call.call, scope, arguments);
    busy_ = false;
    call_texts_used_ = 0;
    if (!count) {
        MessageBuilder message;
        write_evaluation_error(message, count.error(), click_scope.info);
        report(document->path(), Diagnostic{
                                     .severity = Severity::error,
                                     .position = count.error().position,
                                     .message = message.view(),
                                 });
        return;
    }
    // Copy the texts of the arguments from models and host functions: the
    // function can change the models or run an update. Texts in quotes stay
    // in the document, which stays until the function returns.
    const auto needs_copy = [&](const rkui_value& argument) noexcept {
        return argument.type == RKUI_VALUE_STRING && argument.string_length != 0 &&
               !document->source().owns(argument.string);
    };
    // Each click has its own copy, because the function can click again.
    Array<char> click_text(allocator_, RKUI_MEMORY_TAG_BINDING);
    std::size_t needed = 0;
    for (std::size_t index = 0; index < *count; ++index) {
        needed += needs_copy(arguments.at(index)) ? arguments.at(index).string_length : 0;
    }
    if (!click_text.reserve(needed)) {
        report(document->path(), Diagnostic{
                                     .severity = Severity::error,
                                     .position = call.position,
                                     .message = "out of memory for the arguments: the "
                                                "function is not called",
                                 });
        return;
    }
    for (std::size_t index = 0; index < *count; ++index) {
        rkui_value& argument = arguments.at(index);
        if (needs_copy(argument)) {
            const std::size_t offset = click_text.size();
            click_text.append_within_capacity(
                std::span<const char>(argument.string, argument.string_length));
            argument.string = click_text.data() + offset;
        }
    }
    // A click has no use for a result, but the function can write one.
    rkui_value result = boolean_value(false);
    const rkui_call data{
        .struct_size = sizeof(rkui_call),
        .argument_count = static_cast<std::uint32_t>(*count),
        .name = call.name.data(),
        .name_length = call.name.size(),
        .arguments = arguments.data(),
        .document = make_handle(slot, context_tag(this), documents_[slot].generation),
        .element = element_handle(slot, node),
        .result = &result,
    };
    const rkui_function host_function = function->function;
    void* const user_data = function->user_data;
    CallFrame frame{.document = document, .unloaded = false, .outer = calls_};
    calls_ = &frame;
    host_function(user_data, &data);
    calls_ = frame.outer;
    if (frame.unloaded) {
        destroy_document(document);
    }
}

namespace {

// The tag of the model handles of a context: a document handle never finds
// a model.
constexpr std::uint16_t model_tag_bit = 0x8000U;

} // namespace

std::expected<std::uint64_t, Error> Context::create_model(std::string_view name) noexcept {
    return models_.create(name, context_tag(this) ^ model_tag_bit);
}

std::expected<void, Error> Context::destroy_model(std::uint64_t model) noexcept {
    return models_.destroy(model, context_tag(this) ^ model_tag_bit);
}

std::expected<void, Error> Context::bind_value(std::uint64_t model, std::string_view name,
                                               const rkui_binding* binding) noexcept {
    return models_.bind(model, context_tag(this) ^ model_tag_bit, name, binding);
}

std::expected<void, Error> Context::mark_dirty(std::uint64_t model,
                                               std::string_view name) noexcept {
    return models_.mark_dirty(model, context_tag(this) ^ model_tag_bit, name);
}

std::expected<std::expected<std::size_t, NotFound>, Error>
Context::element_attribute(std::uint64_t element, std::string_view name, char* buffer,
                           std::size_t capacity) noexcept {
    const std::expected<ElementRef, Error> found = find_element(element);
    if (!found) {
        return std::unexpected(found.error());
    }
    const Dom& dom = found->document->dom();
    for (const Attribute& attribute : dom.attributes(dom.nodes()[found->node])) {
        if (equals_ignoring_ascii_case(name, attribute.name)) {
            if (attribute.value.size() <= capacity && !attribute.value.empty()) {
                attribute.value.copy(buffer, attribute.value.size());
            }
            return attribute.value.size();
        }
    }
    return std::expected<std::size_t, NotFound>(std::unexpected(NotFound::not_found));
}

std::expected<std::size_t, Error> Context::element_text(std::uint64_t element, char* buffer,
                                                        std::size_t capacity) noexcept {
    const std::expected<ElementRef, Error> found = find_element(element);
    if (!found) {
        return std::unexpected(found.error());
    }
    const std::span<const Node> nodes = found->document->dom().nodes();
    // The nodes in the element come right after it, in document order.
    std::size_t length = 0;
    const auto inside = [&](NodeIndex node) noexcept {
        for (NodeIndex parent = nodes[node].parent; parent != no_node;
             parent = nodes[parent].parent) {
            if (parent == found->node) {
                return true;
            }
        }
        return false;
    };
    // The value of a text input shows as its child, but it is not text of
    // the document, as in a browser.
    const Dom& dom = found->document->dom();
    const auto counts = [&](NodeIndex node) noexcept {
        return nodes[node].kind == NodeKind::text &&
               control_type(dom, nodes[nodes[node].parent]) != ControlType::text;
    };
    for (NodeIndex node = found->node + 1; node < nodes.size() && inside(node); ++node) {
        if (counts(node)) {
            length += nodes[node].name_or_text.size();
        }
    }
    if (length <= capacity) {
        std::size_t offset = 0;
        for (NodeIndex node = found->node + 1; node < nodes.size() && inside(node); ++node) {
            if (counts(node)) {
                const std::string_view text = nodes[node].name_or_text;
                text.copy(buffer + offset, text.size());
                offset += text.size();
            }
        }
    }
    return length;
}

std::expected<void, Error> Context::register_function(std::string_view name, rkui_function function,
                                                      void* user_data) noexcept {
    for (std::size_t index = 0; index < functions_.size(); ++index) {
        HostFunction& registered = functions_[index];
        if (std::string_view(registered.name, registered.name_size) != name) {
            continue;
        }
        if (function != nullptr) {
            registered.function = function;
            registered.user_data = user_data;
            return {};
        }
        allocator_.deallocate_array(registered.name, registered.name_size, RKUI_MEMORY_TAG_CONTEXT);
        registered = functions_[functions_.size() - 1];
        functions_.truncate(functions_.size() - 1);
        return {};
    }
    if (function == nullptr) {
        return {};
    }
    if (const std::expected<void, Error> reserved = functions_.reserve_one_more(); !reserved) {
        return reserved;
    }
    const std::expected<char*, Error> copy =
        allocator_.allocate_array<char>(name.size(), RKUI_MEMORY_TAG_CONTEXT);
    if (!copy) {
        return std::unexpected(copy.error());
    }
    std::ranges::copy(name, *copy);
    functions_.push_back_within_capacity(HostFunction{
        .name = *copy,
        .name_size = name.size(),
        .function = function,
        .user_data = user_data,
        .reported_bad_text = false,
    });
    return {};
}

void Context::set_target_state(const PointerTarget& target, bool (Document::*set)(NodeIndex),
                               NodeIndex node) noexcept {
    if (target.slot == no_slot || documents_[target.slot].document == nullptr) {
        return;
    }
    if ((documents_[target.slot].document->*set)(node)) {
        dirty_ = true;
        full_paint_ = true;
    }
}

bool Context::wheel(float x_delta, float y_delta) noexcept {
    const PointerTarget start = pointer_inside_ ? hover_target_ : focus_target_;
    if (start.slot == no_slot || (x_delta == 0.0F && y_delta == 0.0F)) {
        return false;
    }
    Document& document = *documents_[start.slot].document;
    const std::span<const Node> nodes = document.dom().nodes();
    // The nearest scroll container that can still move in the direction of
    // the deltas takes them (scroll chaining), on the chain of containing
    // blocks.
    const std::span<const Style> styles = document.styles();
    for (NodeIndex node = start.node; node != no_node;
         node = containing_parent(nodes, styles, node)) {
        const LayoutBox& box = document.boxes()[node];
        const OverflowAxes overflow = computed_overflow(document.styles()[node]);
        // An offset that waits for the next layout counts, so that wheel
        // events before an update add up.
        const float scroll_x = box.scroll.next_x();
        const float scroll_y = box.scroll.next_y();
        const auto moves = [](Overflow axis, float offset, float delta, float room) noexcept {
            const bool scrolls = axis == Overflow::scroll || axis == Overflow::auto_value;
            return scrolls && ((delta > 0.0F && offset < room) || (delta < 0.0F && offset > 0.0F));
        };
        const float room_x = box.scroll.width - (box.width - box.border.left - box.border.right);
        const float room_y = box.scroll.height - (box.height - box.border.top - box.border.bottom);
        const bool moves_x = moves(overflow.x, scroll_x, x_delta, room_x);
        const bool moves_y = moves(overflow.y, scroll_y, y_delta, room_y);
        if (!box.displayed || (!moves_x && !moves_y)) {
            continue;
        }
        const float x_offset = moves_x ? std::clamp(scroll_x + x_delta, 0.0F, room_x) : scroll_x;
        const float y_offset = moves_y ? std::clamp(scroll_y + y_delta, 0.0F, room_y) : scroll_y;
        document.scroll_to(node, x_offset, y_offset);
        dirty_ = true;
        full_paint_ = true;
        scrolled_ = true;
        // A scroll after a focus move wins over the scroll of the focus.
        show_focus_ = false;
        return true;
    }
    return false;
}

bool Context::pointer_leave() noexcept {
    pointer_inside_ = false;
    for (const std::uint32_t index : draw_order_.span()) {
        if (documents_[index].document->set_hover(no_node)) {
            dirty_ = true;
            full_paint_ = true;
        }
    }
    const bool used = pointer_or_press_used();
    pointer_used_ = false;
    // A press or a release with no move after this is outside all elements.
    hover_target_ = PointerTarget{};
    return used;
}

bool Context::can_focus(std::uint32_t slot, NodeIndex node) const noexcept {
    const Document* document = documents_[slot].document;
    return document != nullptr && node != no_node &&
           document->dom().is_focusable(document->dom().nodes()[node]) &&
           document->boxes()[node].displayed;
}

bool Context::can_navigate_to(std::uint32_t slot, NodeIndex node) const noexcept {
    if (!can_focus(slot, node)) {
        return false;
    }
    const Dom& dom = documents_[slot].document->dom();
    const std::int64_t tab_index = dom.tab_index(dom.nodes()[node]);
    return tab_index == no_tab_index || tab_index >= 0;
}

bool Context::move_focus(const PointerTarget& target) noexcept {
    // A focus change after a reload wins over the choice of the reload.
    reload_focus_ = ReloadFocus{};
    if (target.slot == focus_target_.slot && target.node == focus_target_.node) {
        return false;
    }
    // As in a browser, a focus move stops a held accept key.
    cancel_accept();
    set_target_state(focus_target_, &Document::set_focus, no_node);
    if (has_focus()) {
        // A text input that the player changed gives change before blur, as
        // in a browser.
        Document& document = *documents_[focus_target_.slot].document;
        const NodeIndex node = focus_target_.node;
        if (control_type(document.dom(), document.dom().nodes()[node]) == ControlType::text) {
            if (const std::uint64_t hash = text_hash(document.input_text(node));
                hash != document.control(node).change_base) {
                document.control(node).change_base = hash;
                add_pending(RKUI_EVENT_CHANGE, focus_target_.slot);
            }
        }
        add_pending(RKUI_EVENT_BLUR, focus_target_.slot);
    }
    focus_target_ = target;
    focus_visible_ = !pointer_input_;
    if (has_focus()) {
        documents_[focus_target_.slot].document->set_focus_visible(focus_visible_);
    }
    set_target_state(focus_target_, &Document::set_focus, focus_target_.node);
    focus_handle_ = 0;
    focus_source_ = no_node;
    if (has_focus()) {
        Document& document = *documents_[target.slot].document;
        if (control_type(document.dom(), document.dom().nodes()[target.node]) ==
            ControlType::text) {
            document.control(target.node).change_base = text_hash(document.input_text(target.node));
        }
        focus_handle_ = element_handle(target.slot, target.node);
        focus_source_ = document.source_of(target.node);
        add_pending(RKUI_EVENT_FOCUS, target.slot);
    }
    return true;
}

bool Context::navigate(std::uint32_t direction) noexcept {
    note_key_input();
    // Left and right step a focused range, so that a gamepad can change it.
    if ((direction == RKUI_NAV_LEFT || direction == RKUI_NAV_RIGHT) &&
        step_focused_range(direction == RKUI_NAV_RIGHT)) {
        dispatch_pending();
        return true;
    }
    const bool moved = move_focus_in(direction);
    if (moved) {
        show_focus_at_update();
        (void)play_sound(RKUI_SOUND_FOCUS, focus_target_.slot, focus_target_.node);
    }
    dispatch_pending();
    return moved;
}

void Context::show_focus_at_update() noexcept {
    show_focus_ = true;
    dirty_ = true;
    full_paint_ = true;
}

void Context::scroll_into_view(const PointerTarget& target) noexcept {
    if (target.slot == no_slot || target.node == no_node) {
        return;
    }
    Document& document = *documents_[target.slot].document;
    const std::span<const Node> nodes = document.dom().nodes();
    const LayoutBox& element = document.boxes()[target.node];
    if (!element.displayed) {
        return;
    }
    // The least scroll that shows the whole element, or its top left corner
    // when it is larger than the panel, from the nearest scroll container
    // out. A scroll of an inner container moves the element in the outer
    // ones.
    float moved_x = 0.0F;
    float moved_y = 0.0F;
    const auto least = [](float start, float end, float view_start, float view_end) noexcept {
        if (start < view_start) {
            return start - view_start;
        }
        if (end > view_end) {
            return std::min(end - view_end, start - view_start);
        }
        return 0.0F;
    };
    for (NodeIndex node = containing_parent(nodes, document.styles(), target.node); node != no_node;
         node = containing_parent(nodes, document.styles(), node)) {
        const LayoutBox& box = document.boxes()[node];
        if (!box.displayed || !is_scroll_container(nodes[node], document.styles()[node])) {
            continue;
        }
        const float left = box.x + box.border.left;
        const float top = box.y + box.border.top;
        const float client_width = box.width - box.border.left - box.border.right;
        const float client_height = box.height - box.border.top - box.border.bottom;
        // An offset that waits for the next layout moves the element too:
        // the boxes are from the last layout.
        const float scroll_x = box.scroll.next_x();
        const float scroll_y = box.scroll.next_y();
        const float x_position = element.x - moved_x - (scroll_x - box.scroll.x);
        const float y_position = element.y - moved_y - (scroll_y - box.scroll.y);
        const float x_offset = std::clamp(
            scroll_x + least(x_position, x_position + element.width, left, left + client_width),
            0.0F, std::max(box.scroll.width - client_width, 0.0F));
        const float y_offset = std::clamp(
            scroll_y + least(y_position, y_position + element.height, top, top + client_height),
            0.0F, std::max(box.scroll.height - client_height, 0.0F));
        moved_x += x_offset - box.scroll.x;
        moved_y += y_offset - box.scroll.y;
        if (x_offset == scroll_x && y_offset == scroll_y) {
            continue;
        }
        document.scroll_to(node, x_offset, y_offset);
        dirty_ = true;
        full_paint_ = true;
        scrolled_ = true;
    }
}

bool Context::move_focus_in(std::uint32_t direction) noexcept {
    switch (direction) {
    case RKUI_NAV_UP:
        return navigate_spatially(NavDirection::up);
    case RKUI_NAV_DOWN:
        return navigate_spatially(NavDirection::down);
    case RKUI_NAV_LEFT:
        return navigate_spatially(NavDirection::left);
    case RKUI_NAV_RIGHT:
        return navigate_spatially(NavDirection::right);
    case RKUI_NAV_NEXT:
        return navigate_in_order(true);
    default:
        return navigate_in_order(false);
    }
}

bool Context::navigate_spatially(NavDirection direction) noexcept {
    const NavRect viewport = viewport_rect();
    if (!has_focus()) {
        // The document that was loaded last is on top.
        for (std::size_t order = draw_order_.size(); order-- > 0;) {
            const std::uint32_t slot = draw_order_[order];
            const NodeIndex node =
                pick_in_document(slot, search_origin(viewport, nullptr, direction), direction);
            if (node != no_node) {
                return move_focus(PointerTarget{.slot = slot, .node = node});
            }
        }
        return false;
    }
    const std::uint32_t slot = focus_target_.slot;
    const Document& document = *documents_[slot].document;
    const NodeIndex focus = focus_target_.node;
    // A -rk-nav-* property with an id wins over the automatic choice.
    const auto property = static_cast<Property>(static_cast<std::size_t>(Property::rk_nav_up) +
                                                static_cast<std::size_t>(direction));
    if (const NodeIndex target =
            document.dom().find_by_id(nav_target(document.styles()[focus], property));
        target != no_node && can_focus(slot, target)) {
        return move_focus(PointerTarget{.slot = slot, .node = target});
    }
    const NavRect focus_rect = border_rect(document.boxes()[focus]);
    const NodeIndex node =
        pick_in_document(slot, search_origin(viewport, &focus_rect, direction), direction);
    if (node == no_node) {
        return false;
    }
    return move_focus(PointerTarget{.slot = slot, .node = node});
}

NodeIndex Context::pick_in_document(std::uint32_t slot, NavRect origin,
                                    NavDirection direction) const noexcept {
    const NavRect viewport = viewport_rect();
    const Document& document = *documents_[slot].document;
    const std::span<const Node> nodes = document.dom().nodes();
    NavPicker picker(origin, direction, viewport);
    for (NodeIndex index = 0; index < nodes.size(); ++index) {
        // The focused element itself is never in the direction: its box
        // holds the origin. As in Chrome, html and body never get the focus
        // from spatial navigation, because they hold all other elements.
        if (Dom::is_html_or_body(nodes[index]) || !can_navigate_to(slot, index)) {
            continue;
        }
        // A scroll container can scroll a candidate into view: the outermost
        // one around it is its reach.
        NodeIndex reach = index;
        for (NodeIndex outer = containing_parent(nodes, document.styles(), index); outer != no_node;
             outer = containing_parent(nodes, document.styles(), outer)) {
            if (is_scroll_container(nodes[outer], document.styles()[outer])) {
                reach = outer;
            }
        }
        picker.consider(index, border_rect(document.boxes()[index]),
                        border_rect(document.boxes()[reach]));
    }
    return picker.best() == no_candidate ? no_node : static_cast<NodeIndex>(picker.best());
}

bool Context::navigate_in_order(bool forward) noexcept {
    if (has_focus()) {
        const NodeIndex node = next_in_order(focus_target_.slot, focus_target_.node, forward);
        return node != no_node &&
               move_focus(PointerTarget{.slot = focus_target_.slot, .node = node});
    }
    for (std::size_t order = draw_order_.size(); order-- > 0;) {
        const std::uint32_t slot = draw_order_[order];
        if (const NodeIndex node = next_in_order(slot, no_node, forward); node != no_node) {
            return move_focus(PointerTarget{.slot = slot, .node = node});
        }
    }
    return false;
}

NodeIndex Context::next_in_order(std::uint32_t slot, NodeIndex node, bool forward) const noexcept {
    // The place of an element in focus order: the elements with a positive
    // tabindex first, from the smallest, then the others, each group in
    // document order.
    struct OrderKey {
        std::int64_t group;
        std::int64_t index;

        [[nodiscard]] bool before(const OrderKey& other) const noexcept {
            return group < other.group || (group == other.group && index < other.index);
        }
    };
    const Dom& dom = documents_[slot].document->dom();
    const std::span<const Node> nodes = dom.nodes();
    const auto key_of = [&dom, nodes](NodeIndex index) {
        const std::int64_t tab_index = dom.tab_index(nodes[index]);
        // After all positive 32-bit tabindex values.
        constexpr std::int64_t last_group = 0x100000000;
        return OrderKey{
            .group = tab_index > 0 ? tab_index : last_group,
            .index = static_cast<std::int64_t>(index),
        };
    };
    // An element with a negative tabindex is not in focus order. As in
    // Chrome, the search from it goes on in document order to the nearest
    // element that is in focus order.
    if (node != no_node) {
        const std::int64_t tab_index = dom.tab_index(nodes[node]);
        if (const NodeIndex next = tab_index != no_tab_index && tab_index < 0
                                       ? next_in_document(slot, node, forward)
                                       : no_node;
            next != no_node) {
            return next;
        }
    }
    const bool has_current = node != no_node;
    const OrderKey current = has_current ? key_of(node) : OrderKey{};
    // The nearest element after the current one, and the first one for the
    // wrap at the end. Backwards, the same with the order turned around.
    NodeIndex next = no_node;
    OrderKey next_key{};
    NodeIndex first = no_node;
    OrderKey first_key{};
    for (NodeIndex index = 0; index < nodes.size(); ++index) {
        // The current element is never after itself; it is the first one
        // only when it is the only one, and then the focus does not move.
        if (!can_navigate_to(slot, index)) {
            continue;
        }
        const OrderKey key = key_of(index);
        const auto comes_before = [forward](const OrderKey& left, const OrderKey& right) {
            return forward ? left.before(right) : right.before(left);
        };
        if (first == no_node || comes_before(key, first_key)) {
            first = index;
            first_key = key;
        }
        if (has_current && comes_before(current, key) &&
            (next == no_node || comes_before(key, next_key))) {
            next = index;
            next_key = key;
        }
    }
    return next != no_node ? next : first;
}

NodeIndex Context::next_in_document(std::uint32_t slot, NodeIndex node,
                                    bool forward) const noexcept {
    const std::size_t size = documents_[slot].document->dom().nodes().size();
    for (NodeIndex index = node; forward ? ++index < size : index-- > 0;) {
        if (can_navigate_to(slot, index)) {
            return index;
        }
    }
    return no_node;
}

bool Context::accept(bool pressed) noexcept {
    note_key_input();
    if (pressed) {
        if (accept_held_) {
            return accept_used_;
        }
        accept_held_ = true;
        accept_used_ = has_focus();
        // A text input takes Space as text (rkui_text_input), so the accept
        // key does not press or click it.
        accept_target_ =
            has_focus() && control_type(documents_[focus_target_.slot].document->dom(),
                                        documents_[focus_target_.slot]
                                            .document->dom()
                                            .nodes()[focus_target_.node]) == ControlType::text
                ? PointerTarget{}
                : focus_target_;
        set_target_state(accept_target_, &Document::set_key_active, accept_target_.node);
        accept_press_ = begin_press(accept_target_);
        // The function of the press can change the state of the key.
        const bool used = accept_used_;
        send_press(accept_press_);
        return used;
    }
    if (!accept_held_) {
        return false;
    }
    accept_held_ = false;
    const bool used = accept_used_;
    // A focus move or a pointer press during the press stopped the click.
    // The release and the click come last, so that the host functions see
    // the state after the release.
    const HeldPress press = std::exchange(accept_press_, HeldPress{});
    cancel_accept();
    if (press.target.node != no_node) {
        end_press(press, press.target);
    }
    return used;
}

void Context::cancel_accept() noexcept {
    set_target_state(accept_target_, &Document::set_key_active, no_node);
    accept_target_ = PointerTarget{};
    accept_press_.clicks = false;
}

bool Context::back() noexcept {
    note_key_input();
    if (has_focus()) {
        (void)play_sound(RKUI_SOUND_BACK, focus_target_.slot, focus_target_.node);
        return back_from(focus_target_.slot, focus_target_.node);
    }
    // With no focus, the back key goes to the body of the top document, or
    // to its top-level elements when it has no body.
    if (draw_order_.empty()) {
        return false;
    }
    const std::uint32_t slot = draw_order_[draw_order_.size() - 1];
    const std::span<const Node> nodes = documents_[slot].document->dom().nodes();
    for (NodeIndex index = 0; index < nodes.size(); ++index) {
        if (nodes[index].kind == NodeKind::element && nodes[index].name_or_text == "body") {
            (void)play_sound(RKUI_SOUND_BACK, slot, index);
            return back_from(slot, index);
        }
    }
    // With no body, back goes to each top-level element in turn, until one
    // has a listener or a function for it. The sound is the one of the first
    // of these elements that has a sound.
    bool sound = false;
    for (NodeIndex index = 0; index < nodes.size(); ++index) {
        if (nodes[index].parent != no_node || nodes[index].kind != NodeKind::element) {
            continue;
        }
        if (!sound) {
            sound = play_sound(RKUI_SOUND_BACK, slot, index);
        }
        if (back_from(slot, index)) {
            return true;
        }
    }
    return false;
}

bool Context::back_from(std::uint32_t slot, NodeIndex node) noexcept {
    bool heard = false;
    const NodeIndex from = dispatch_event(RKUI_EVENT_BACK, slot, node, HandlerEvent::back, &heard);
    if (from == no_node) {
        return heard;
    }
    const Document& now = *documents_[slot].document;
    for (NodeIndex index = from; index != no_node; index = now.dom().nodes()[index].parent) {
        if (const BindingPlan::HandlerCall* call = now.find_call(index, HandlerEvent::back);
            call != nullptr) {
            call_function(slot, index, *call);
            return true;
        }
    }
    return heard;
}

std::uint64_t Context::focused_element() const noexcept {
    if (!has_focus()) {
        return 0;
    }
    return element_handle(focus_target_.slot, focus_target_.node);
}

std::expected<void, Error> Context::set_focus(std::uint64_t element) noexcept {
    if (element == 0) {
        move_focus(PointerTarget{});
        dispatch_pending();
        return {};
    }
    const std::expected<ElementRef, Error> found = find_element(element);
    if (!found) {
        return std::unexpected(found.error());
    }
    if (!can_focus(found->slot, found->node)) {
        return std::unexpected(Error::invalid_argument);
    }
    move_focus(PointerTarget{.slot = found->slot, .node = found->node});
    show_focus_at_update();
    dispatch_pending();
    return {};
}

bool Context::drop_lost_focus() noexcept {
    if (!has_focus() || can_focus(focus_target_.slot, focus_target_.node)) {
        return false;
    }
    return move_focus(PointerTarget{});
}

void Context::focus_on_press(const PointerTarget& press) noexcept {
    if (press.slot == no_slot || press.node == no_node) {
        move_focus(PointerTarget{});
        return;
    }
    const std::span<const Node> nodes = documents_[press.slot].document->dom().nodes();
    for (NodeIndex node = press.node; node != no_node; node = nodes[node].parent) {
        if (can_focus(press.slot, node)) {
            move_focus(PointerTarget{.slot = press.slot, .node = node});
            return;
        }
    }
    move_focus(PointerTarget{});
}

void Context::render(rkui_draw_list& out) noexcept {
    out.changed = draw_list_changed_ ? 1 : 0;
    draw_list_changed_ = false;
    out.vertices = vertices_.data();
    out.vertex_count = static_cast<std::uint32_t>(vertices_.size());
    out.index_size = host_.index_size;
    if (host_.index_size == 2) {
        out.indices = indices16_.data();
        out.index_count = static_cast<std::uint32_t>(indices16_.size());
    } else {
        out.indices = indices32_.data();
        out.index_count = static_cast<std::uint32_t>(indices32_.size());
    }
    out.commands = commands_.data();
    out.command_count = static_cast<std::uint32_t>(commands_.size());
    out.material_data = material_data_.data();
    out.clips = clips_.data();
    out.gradient_stops = gradient_stops_.data();
    out.gradient_stop_count = static_cast<std::uint32_t>(gradient_stops_.size());
    out.groups = draw_groups_.data();
    out.group_count = static_cast<std::uint32_t>(draw_groups_.size());
}

void Context::clear_draw_list() noexcept {
    vertices_.clear();
    indices16_.clear();
    indices32_.clear();
    commands_.clear();
    material_data_.clear();
    clips_.clear();
    gradient_stops_.clear();
    command_barrier_ = 0;
}

std::expected<void, Error> Context::build_draw_list() noexcept {
    clear_draw_list();
    draw_groups_.clear();
    group_parts_.clear();
    open_groups_ = 0;
    group_bytes_ = 0;
    if (atlas_ == nullptr && host_.textures.create != nullptr) {
        const std::expected<GlyphAtlas*, Error> atlas =
            allocator_.create<GlyphAtlas>(RKUI_MEMORY_TAG_TEXT, allocator_, host_.textures);
        if (!atlas) {
            return std::unexpected(atlas.error());
        }
        atlas_ = *atlas;
    }
    // An atlas that was full in the last draw list starts again, before any
    // quad points into it.
    atlas_cleared_ = atlas_ != nullptr && atlas_->full();
    if (atlas_cleared_) {
        atlas_->clear();
    }
    run_paints_.clear();
    run_paint_starts_.clear();
    // 0 is for the parts of runs that did not paint.
    run_paint_sequence_ = 1;
    runs_kept_ = static_cast<bool>(run_paint_starts_.reserve(draw_order_.size()));
    for (const std::uint32_t index : draw_order_.span()) {
        const Document& document = *documents_[index].document;
        // A part of the draw list for each run, for patch_draw_list().
        run_paint_first_ = static_cast<std::uint32_t>(run_paints_.size());
        run_paint_starts_.push_back_within_capacity(run_paint_first_);
        const std::size_t run_count = document.inline_content().runs().size();
        runs_kept_ = runs_kept_ && run_paints_.reserve_more(run_count);
        for (std::size_t run = 0; runs_kept_ && run < run_count; ++run) {
            run_paints_.push_back_within_capacity(RunPaint{});
        }
        // The background color of the root element, or of the body when the
        // root has none, fills the viewport (CSS Backgrounds 3, section 2.11).
        canvas_node_ = canvas_node(document);
        if (canvas_node_ != no_node) {
            const LayoutBox viewport{
                .displayed = true,
                .x = 0.0F,
                .y = 0.0F,
                .width = viewport_.width,
                .height = viewport_.height,
                .margin = {},
                .border = {},
                .padding = {},
                .scroll = ScrollArea(),
            };
            if (const std::expected<void, Error> added =
                    add_rectangle(viewport, document.styles()[canvas_node_].background_color);
                !added) {
                return added;
            }
        }
        if (const std::expected<void, Error> painted = paint_document(document); !painted) {
            return painted;
        }
        canvas_node_ = no_node;
    }
    // A part is whole commands only when no later box added quads to its last
    // command.
    // An empty part needs the same: a box after it can add its quads to the
    // command before it, and the part is then in the middle of a command.
    for (RunPaint& paint : run_paints_.span()) {
        if (paint.valid && paint.command_end > paint.command_begin) {
            const rkui_draw_command& last = commands_[paint.command_end - 1];
            paint.valid = last.index_offset + last.index_count == paint.index_end;
        } else if (paint.valid && paint.command_begin > 0) {
            const rkui_draw_command& before = commands_[paint.command_begin - 1];
            paint.valid = before.index_offset + before.index_count == paint.index_begin;
        }
    }
    return paint_debug_overlay();
}

std::expected<void, Error> Context::paint_run_kept(const Document& document,
                                                   std::uint32_t run) noexcept {
    const std::size_t record = std::size_t{run_paint_first_} + run;
    if (!runs_kept_ || run == no_run || record >= run_paints_.size()) {
        return paint_run(document, run);
    }
    const auto index_count = [this] noexcept {
        return static_cast<std::uint32_t>(host_.index_size == 2 ? indices16_.size()
                                                                : indices32_.size());
    };
    RunPaint paint{
        .container = document.inline_content().runs()[run].container,
        .valid = false,
        .sequence = run_paint_sequence_++,
        .command_begin = static_cast<std::uint32_t>(commands_.size()),
        .command_end = 0,
        .vertex_begin = static_cast<std::uint32_t>(vertices_.size()),
        .vertex_end = 0,
        .index_begin = index_count(),
        .index_end = 0,
        .transform = transform_,
        .opacity = opacity_,
        .clipped = clipped_,
        .clip = clip_,
        .shape_clip = shape_clip_,
        .canvas_node = canvas_node_,
    };
    const std::size_t groups_before = draw_groups_.size();
    if (const std::expected<void, Error> painted = paint_run(document, run); !painted) {
        return painted;
    }
    paint.command_end = static_cast<std::uint32_t>(commands_.size());
    paint.vertex_end = static_cast<std::uint32_t>(vertices_.size());
    paint.index_end = index_count();
    // The run has whole commands when its first quad started a command. A
    // run that painted nothing has an empty part.
    const bool empty = paint.vertex_end == paint.vertex_begin;
    paint.valid = empty ? paint.command_end == paint.command_begin
                        : paint.command_end > paint.command_begin &&
                              commands_[paint.command_begin].index_offset == paint.index_begin &&
                              commands_[paint.command_begin].vertex_offset == paint.vertex_begin;
    // A run with a group in it, or in a group, is not painted alone again:
    // its new parts can overlap others, and the group can get another size.
    paint.valid = paint.valid && draw_groups_.size() == groups_before;
    if (open_groups_ > 0) {
        paint.whole_commands = paint.valid;
        paint.valid = false;
    }
    last_run_paint_ = record;
    run_paints_[record] = paint;
    return {};
}

void Context::swap_patch_arrays() noexcept {
    std::swap(vertices_, patch_vertices_);
    std::swap(indices16_, patch_indices16_);
    std::swap(indices32_, patch_indices32_);
    std::swap(commands_, patch_commands_);
    std::swap(material_data_, patch_material_data_);
    std::swap(clips_, patch_clips_);
    std::swap(gradient_stops_, patch_gradient_stops_);
}

namespace {

// True when a full build could put the quads of `second` in the command
// `first`: the same material, texture and clip. A material with material
// data never shares a command, but this test is the safe side.
bool can_share(const rkui_draw_command& first, const rkui_command_clip& first_clip,
               const rkui_draw_command& second, const rkui_command_clip& second_clip) noexcept {
    return first.material == second.material && first.texture == second.texture &&
           first.use_scissor == second.use_scissor && first.scissor.x == second.scissor.x &&
           first.scissor.y == second.scissor.y && first.scissor.width == second.scissor.width &&
           first.scissor.height == second.scissor.height && first_clip.kind == second_clip.kind &&
           (first_clip.kind == RKUI_CLIP_NONE || same_shape(first_clip, second_clip));
}

} // namespace

bool Context::can_patch_draw_list() const noexcept {
    if (!runs_kept_ || debug_overlay_ != 0 || run_paint_starts_.size() != draw_order_.size() ||
        (atlas_ != nullptr && atlas_->full())) {
        return false;
    }
    for (std::size_t order = 0; order < draw_order_.size(); ++order) {
        const Document& document = *documents_[draw_order_[order]].document;
        const std::size_t first = run_paint_starts_[order];
        const std::size_t end =
            order + 1 < draw_order_.size() ? run_paint_starts_[order + 1] : run_paints_.size();
        if (document.paint_full() || document.inline_content().runs().size() != end - first) {
            return false;
        }
    }
    return true;
}

std::expected<bool, Error> Context::patch_draw_list() noexcept {
    if (!can_patch_draw_list()) {
        return false;
    }
    for (std::size_t order = 0; order < draw_order_.size(); ++order) {
        const std::expected<bool, Error> patched = patch_document(order);
        if (!patched || !*patched) {
            return patched;
        }
    }
    return true;
}

std::expected<bool, Error> Context::patch_document(std::size_t order) noexcept {
    const Document& document = *documents_[draw_order_[order]].document;
    const std::span<const NodeIndex> lines = document.paint_lines();
    if (lines.empty()) {
        return true;
    }
    // Marks the containers, so that each run is painted once.
    const std::size_t node_count = document.dom().nodes().size();
    patch_marks_.clear();
    if (const std::expected<void, Error> reserved = patch_marks_.reserve(node_count); !reserved) {
        return std::unexpected(reserved.error());
    }
    for (std::size_t node = 0; node < node_count; ++node) {
        patch_marks_.push_back_within_capacity(0);
    }
    for (const NodeIndex container : lines) {
        if (container < node_count) {
            patch_marks_[container] = 1;
        }
    }
    const std::span<const InlineRun> runs = document.inline_content().runs();
    for (std::uint32_t run = 0; run < runs.size(); ++run) {
        if (runs[run].container >= node_count || patch_marks_[runs[run].container] == 0) {
            continue;
        }
        const std::expected<bool, Error> patched =
            patch_run(document, run, std::size_t{run_paint_starts_[order]} + run);
        if (!patched || !*patched) {
            return patched;
        }
    }
    return true;
}

std::expected<bool, Error> Context::patch_run(const Document& document, std::uint32_t run,
                                              std::size_t record) noexcept {
    const RunPaint old = run_paints_[record];
    if (!old.valid || old.container != document.inline_content().runs()[run].container) {
        return false;
    }
    for (std::uint32_t command = old.command_begin; command < old.command_end; ++command) {
        if (commands_[command].material == RKUI_MATERIAL_GRADIENT) {
            return false;
        }
    }
    const std::size_t groups_before = draw_groups_.size();
    if (const std::expected<void, Error> painted = paint_patch(document, run, old); !painted) {
        return std::unexpected(painted.error());
    }
    // The new text can need a group: a full build makes it, or finds that it
    // does not fit.
    if (draw_groups_.size() != groups_before || group_over_limit_ ||
        !patch_gradient_stops_.empty() || (atlas_ != nullptr && atlas_->full()) ||
        patch_shares_command(old)) {
        return false;
    }
    if (const std::expected<void, Error> put = put_patch(old); !put) {
        return std::unexpected(put.error());
    }
    return true;
}

std::expected<void, Error> Context::paint_patch(const Document& document, std::uint32_t run,
                                                const RunPaint& old) noexcept {
    // The run alone, in the work space, with the paint state of the last
    // build.
    swap_patch_arrays();
    clear_draw_list();
    const RestoreValue restore_transform(transform_);
    const RestoreValue restore_opacity(opacity_);
    const RestoreValue restore_clipped(clipped_);
    const RestoreValue restore_clip(clip_);
    const RestoreValue restore_shape_clip(shape_clip_);
    const RestoreValue restore_canvas(canvas_node_);
    transform_ = old.transform;
    opacity_ = old.opacity;
    group_over_limit_ = false;
    clipped_ = old.clipped;
    clip_ = old.clip;
    shape_clip_ = old.shape_clip;
    canvas_node_ = old.canvas_node;
    const bool in_group = fades_as_group(old.group_opacity);
    const OpenGroup group = in_group ? open_group(old.group_opacity) : OpenGroup{};
    std::expected<void, Error> painted = paint_run(document, run);
    if (in_group && painted) {
        painted = close_group(group);
    }
    swap_patch_arrays();
    group_parts_.clear();
    return painted;
}

bool Context::patch_shares_command(const RunPaint& old) const noexcept {
    // A full build would put the first or the last new quads in the command
    // before or after the part when they can share it.
    const std::span<const rkui_draw_command> fresh = patch_commands_.span();
    const bool has_before = old.command_begin > 0;
    const bool has_after = old.command_end < commands_.size();
    if (fresh.empty()) {
        return has_before && has_after && old.command_end > old.command_begin &&
               can_share(commands_[old.command_begin - 1], clips_[old.command_begin - 1],
                         commands_[old.command_end], clips_[old.command_end]);
    }
    return (has_before && can_share(commands_[old.command_begin - 1], clips_[old.command_begin - 1],
                                    fresh[0], patch_clips_[0])) ||
           (has_after && can_share(fresh[fresh.size() - 1], patch_clips_[fresh.size() - 1],
                                   commands_[old.command_end], clips_[old.command_end]));
}

std::expected<void, Error> Context::put_patch(const RunPaint& old) noexcept {
    // The new commands point into the new parts of the vertices and the
    // indices. The indices count from the vertex offset of their command,
    // so they stay.
    for (rkui_draw_command& command : patch_commands_.span()) {
        command.index_offset += old.index_begin;
        command.vertex_offset += old.vertex_begin;
    }
    const bool short_indices = host_.index_size == 2;
    const std::size_t new_indices =
        short_indices ? patch_indices16_.size() : patch_indices32_.size();
    const auto vertex_shift = static_cast<std::int64_t>(patch_vertices_.size()) -
                              (std::int64_t{old.vertex_end} - old.vertex_begin);
    const auto index_shift =
        static_cast<std::int64_t>(new_indices) - (std::int64_t{old.index_end} - old.index_begin);
    const auto command_shift = static_cast<std::int64_t>(patch_commands_.size()) -
                               (std::int64_t{old.command_end} - old.command_begin);
    // Reserves first, so that a failure leaves the draw list as it was.
    const auto grow = [](std::int64_t shift) noexcept {
        return shift > 0 ? static_cast<std::size_t>(shift) : std::size_t{0};
    };
    if (!vertices_.reserve_more(grow(vertex_shift)) ||
        !(short_indices ? indices16_.reserve_more(grow(index_shift))
                        : indices32_.reserve_more(grow(index_shift))) ||
        !commands_.reserve_more(grow(command_shift)) ||
        !material_data_.reserve_more(grow(command_shift)) ||
        !clips_.reserve_more(grow(command_shift))) {
        return std::unexpected(Error::out_of_memory);
    }
    // With the room reserved, these do not fail.
    const bool replaced =
        vertices_.replace(old.vertex_begin, old.vertex_end, patch_vertices_.span()) &&
        (short_indices
             ? indices16_.replace(old.index_begin, old.index_end, patch_indices16_.span())
             : indices32_.replace(old.index_begin, old.index_end, patch_indices32_.span())) &&
        commands_.replace(old.command_begin, old.command_end, patch_commands_.span()) &&
        material_data_.replace(old.command_begin, old.command_end, patch_material_data_.span()) &&
        clips_.replace(old.command_begin, old.command_end, patch_clips_.span());
    if (!replaced) {
        return std::unexpected(Error::out_of_memory);
    }
    const auto moved = [](std::uint32_t value, std::int64_t shift) noexcept {
        return static_cast<std::uint32_t>(std::int64_t{value} + shift);
    };
    for (std::size_t command = old.command_begin + patch_commands_.size();
         command < commands_.size(); ++command) {
        commands_[command].index_offset = moved(commands_[command].index_offset, index_shift);
        commands_[command].vertex_offset = moved(commands_[command].vertex_offset, vertex_shift);
    }
    // A run in a group is never patched, so each group is before or after
    // the part.
    for (rkui_draw_group& group : draw_groups_.span()) {
        if (group.command >= old.command_end) {
            group.command = moved(group.command, command_shift);
        }
    }
    // The parts of the runs that the last build painted after this one move,
    // and the part of this run gets its new end.
    for (RunPaint& paint : run_paints_.span()) {
        if (paint.sequence > old.sequence) {
            paint.command_begin = moved(paint.command_begin, command_shift);
            paint.vertex_begin = moved(paint.vertex_begin, vertex_shift);
            paint.index_begin = moved(paint.index_begin, index_shift);
        }
        if (paint.sequence >= old.sequence) {
            paint.command_end = moved(paint.command_end, command_shift);
            paint.vertex_end = moved(paint.vertex_end, vertex_shift);
            paint.index_end = moved(paint.index_end, index_shift);
        }
    }
    return {};
}

std::expected<void, Error>
Context::paint_canvas_background(const LayoutBox& box, const Style& style,
                                 const Document::NodeImages& images) noexcept {
    // The canvas has the background color of the canvas element already.
    Style canvas_style = style;
    canvas_style.background_color = Color{.red = 0, .green = 0, .blue = 0, .alpha = 0};
    return paint_background(box, canvas_style, images);
}

// Paints the steps of a PaintWalk. The first failure stops the paint.
class PaintVisitor {
  public:
    struct Saved {
        Affine transform{};
        float opacity = 1.0F;
        bool clipped = false;
        rkui_rect clip{};
        rkui_command_clip shape_clip{};
        float clip_margin = 0.0F;
        // The box has a group, for enter_context().
        bool grouped = false;
        Context::OpenGroup group{};
    };

    PaintVisitor(Context& context, const Document& document) noexcept
        : context_(&context), document_(&document) {}

    void box(NodeIndex node) noexcept {
        if (result_ && context_->opacity_ > 0.0F) {
            result_ = context_->paint_own(*document_, node);
        }
    }
    void run(std::uint32_t run) noexcept {
        if (result_ && context_->opacity_ > 0.0F) {
            result_ = context_->paint_run_kept(*document_, run);
        }
    }
    void end_box(NodeIndex node) noexcept {
        if (result_ && context_->opacity_ > 0.0F) {
            result_ = context_->paint_end(*document_, node);
        }
    }
    Saved enter_clip(NodeIndex node) noexcept {
        const Saved saved = save();
        const Style& style = document_->styles()[node];
        const ClipAxes axes = clip_axes(document_->dom(), node, style);
        context_->clip_to(document_->boxes()[node], style, axes.x, axes.y);
        return saved;
    }
    Saved enter_atomic(NodeIndex node) noexcept {
        const Saved saved = save();
        // The inline elements around the box paint in its run, so only the
        // opacities of the nodes have theirs.
        context_->opacity_ = context_->node_opacities_[document_->dom().nodes()[node].parent];
        return saved;
    }

    Saved enter_layer(NodeIndex node) noexcept {
        const Saved saved = save();
        context_->set_layer_state(*document_, node);
        return saved;
    }
    Saved enter_context(NodeIndex node) noexcept {
        Saved saved = save();
        const Style& style = document_->styles()[node];
        if (context_->opacity_ > 0.0F && context_->fades_as_group(style.opacity)) {
            saved.grouped = true;
            saved.group = context_->open_group(style.opacity);
        } else {
            context_->opacity_ *= style.opacity;
        }
        if (takes_transform(document_->dom().nodes()[node], style)) {
            context_->transform_ =
                context_->transform_ * box_transform(document_->boxes()[node], style);
        }
        return saved;
    }
    void leave(const Saved& saved) noexcept {
        if (saved.grouped && result_) {
            result_ = context_->close_group(saved.group);
        }
        context_->transform_ = saved.transform;
        context_->opacity_ = saved.opacity;
        context_->clipped_ = saved.clipped;
        context_->clip_ = saved.clip;
        context_->shape_clip_ = saved.shape_clip;
        context_->clip_margin_ = saved.clip_margin;
    }
    [[nodiscard]] const std::expected<void, Error>& result() const noexcept { return result_; }

  private:
    [[nodiscard]] Saved save() const noexcept {
        return Saved{
            .transform = context_->transform_,
            .opacity = context_->opacity_,
            .clipped = context_->clipped_,
            .clip = context_->clip_,
            .shape_clip = context_->shape_clip_,
            .clip_margin = context_->clip_margin_,
        };
    }

    Context* context_;
    const Document* document_;
    std::expected<void, Error> result_;
};

std::expected<void, Error> Context::paint_document(const Document& document) noexcept {
    if (const std::expected<void, Error> grown = grow_layers(document); !grown) {
        return grown;
    }
    if (const std::expected<void, Error> prepared = prepare_layer_states(document); !prepared) {
        return prepared;
    }
    transform_ = Affine{};
    opacity_ = 1.0F;
    clipped_ = false;
    shape_clip_ = rkui_command_clip{};
    clip_margin_ = 0.0F;
    PaintVisitor visitor(*this, document);
    PaintWalk<PaintVisitor>(document.dom(), document.styles(), document.boxes(),
                            document.inline_content(), layers_.span(), visitor)
        .run();
    return visitor.result();
}

std::expected<void, Error> Context::grow_layers(const Document& document) noexcept {
    const std::size_t count = document.dom().nodes().size();
    if (layers_.size() >= count && hit_points_.size() >= count) {
        return {};
    }
    if (const std::expected<void, Error> reserved = layers_.reserve(count); !reserved) {
        return reserved;
    }
    if (const std::expected<void, Error> reserved = hit_points_.reserve(count); !reserved) {
        return reserved;
    }
    while (layers_.size() < count) {
        layers_.push_back_within_capacity(PaintLayer{.z_index = 0, .node = no_node});
    }
    while (hit_points_.size() < count) {
        hit_points_.push_back_within_capacity(HitPoint{});
    }
    return {};
}

void Context::set_layer_state(const Document& document, NodeIndex node) noexcept {
    const NodeIndex parent = document.dom().nodes()[node].parent;
    transform_ = parent != no_node ? transforms_[node_transforms_[parent]] : Affine{};
    opacity_ = parent != no_node ? node_opacities_[parent] : 1.0F;
    const NodeIndex holder = node_holders_[node];
    const ClipState state = holder != no_node ? clip_states_[node_clips_[holder]] : ClipState{};
    clipped_ = state.clipped;
    clip_ = state.clip;
    shape_clip_ = state.shape;
    clip_margin_ = state.margin;
}

void Context::add_layer_state(const Document& document, NodeIndex node) noexcept {
    const std::span<const Node> nodes = document.dom().nodes();
    const LayoutBox& box = document.boxes()[node];
    const Style& style = document.styles()[node];
    const NodeIndex parent = nodes[node].parent;
    const bool displayed = box.displayed && nodes[node].kind == NodeKind::element;
    std::uint32_t transform = parent != no_node ? node_transforms_[parent] : 0;
    if (displayed && takes_transform(nodes[node], style)) {
        transforms_.push_back_within_capacity(transforms_[transform] * box_transform(box, style));
        transform = static_cast<std::uint32_t>(transforms_.size() - 1);
    }
    node_transforms_.push_back_within_capacity(transform);
    // The content of a group paints with opacity 1: the group has the
    // opacity of the parents.
    const float outer_opacity = parent != no_node ? node_opacities_[parent] : 1.0F;
    const bool in_line = style.display == Display::inline_level && !is_replaced(nodes[node]);
    node_opacities_.push_back_within_capacity(displayed && !in_line && outer_opacity > 0.0F &&
                                                      fades_as_group(style.opacity)
                                                  ? 1.0F
                                                  : outer_opacity * style.opacity);
    const Holders holders =
        holders_of(nodes[node], style, node, parent != no_node ? holder_selves_[parent] : no_node);
    node_holders_.push_back_within_capacity(holders.holder);
    holder_selves_.push_back_within_capacity(holders.holder_self);
    std::uint32_t clip = holders.holder != no_node ? node_clips_[holders.holder] : 0;
    if (const ClipAxes axes =
            displayed ? clip_axes(document.dom(), node, style) : ClipAxes{.x = false, .y = false};
        axes.x || axes.y) {
        const ClipState outer = clip_states_[clip];
        transform_ = transforms_[transform];
        clipped_ = outer.clipped;
        clip_ = outer.clip;
        shape_clip_ = outer.shape;
        clip_margin_ = outer.margin;
        clip_to(box, style, axes.x, axes.y);
        clip_states_.push_back_within_capacity(ClipState{
            .clipped = clipped_,
            .clip = clip_,
            .shape = shape_clip_,
            .margin = clip_margin_,
        });
        clip = static_cast<std::uint32_t>(clip_states_.size() - 1);
    }
    node_clips_.push_back_within_capacity(clip);
}

std::expected<void, Error> Context::prepare_layer_states(const Document& document) noexcept {
    const std::size_t count = document.dom().nodes().size();
    const std::array<std::expected<void, Error>, 7> reserved = {
        node_transforms_.reserve(count), node_clips_.reserve(count),
        transforms_.reserve(count + 1),  clip_states_.reserve(count + 1),
        node_holders_.reserve(count),    holder_selves_.reserve(count),
        node_opacities_.reserve(count),
    };
    for (const std::expected<void, Error>& result : reserved) {
        if (!result) {
            return result;
        }
    }
    node_transforms_.clear();
    node_clips_.clear();
    node_opacities_.clear();
    node_holders_.clear();
    holder_selves_.clear();
    transforms_.clear();
    clip_states_.clear();
    transforms_.push_back_within_capacity(Affine{});
    clip_states_.push_back_within_capacity(ClipState{});
    // A parent comes before its children, so each node finds the values of
    // its parents: the transform and the opacity of its parents and itself,
    // the box that holds it, and the clip of its content on the chain of
    // containing blocks.
    for (NodeIndex node = 0; node < count; ++node) {
        add_layer_state(document, node);
    }
    return {};
}

std::expected<void, Error> Context::paint_own(const Document& document, NodeIndex node) noexcept {
    const LayoutBox box = snapped(document.boxes()[node]);
    const Style& style = document.styles()[node];
    const Document::NodeImages images = images_of(document, node);
    if (const std::expected<void, Error> painted = node == canvas_node_
                                                       ? paint_canvas_background(box, style, images)
                                                       : paint_background(box, style, images);
        !painted) {
        return painted;
    }
    if (images.content != 0) {
        if (const std::expected<void, Error> painted =
                add_content_image(box, style, images_[images.content - 1]);
            !painted) {
            return painted;
        }
    }
    const std::span<const Node> nodes = document.dom().nodes();
    if (nodes[node].kind == NodeKind::text) {
        return paint_run(document, document.inline_content().run_at(node));
    }
    switch (control_type(document.dom(), nodes[node])) {
    case ControlType::checkbox:
        return paint_checkbox(document, node);
    case ControlType::range:
        return paint_range(document, node);
    default:
        return {};
    }
}

std::expected<void, Error> Context::paint_end(const Document& document, NodeIndex node) noexcept {
    if (control_type(document.dom(), document.dom().nodes()[node]) == ControlType::text &&
        focus_target_.node == node && documents_[focus_target_.slot].document == &document) {
        return paint_caret(document, node);
    }
    return {};
}

std::expected<void, Error> Context::paint_run(const Document& document,
                                              std::uint32_t run_index) noexcept {
    if (run_index == no_run) {
        return {};
    }
    const InlineContent& content = document.inline_content();
    const InlineRun& run = content.runs()[run_index];
    const LayoutBox& container = document.boxes()[run.container];
    if (!container.displayed) {
        return {};
    }
    if (const std::expected<void, Error> found = find_line_cuts(document, run); !found) {
        return found;
    }
    // The opacity of an inline element applies from its start to its end:
    // the opacity before each open element, to give back at its end.
    const RestoreValue restore_opacity(opacity_);
    std::array<float, max_layout_depth> outer_opacity{};
    std::size_t open_count = 0;
    inline_groups_.clear();
    for (const InlineItem& item : content.items(run)) {
        switch (item.kind) {
        case InlineItemKind::open: {
            if (open_count < outer_opacity.size()) {
                outer_opacity.at(open_count++) = opacity_;
            }
            if (const std::expected<void, Error> opened =
                    open_inline(open_count, document.styles()[item.node].opacity);
                !opened) {
                return opened;
            }
            if (const std::expected<void, Error> painted =
                    paint_background(snapped(document.boxes()[item.node]),
                                     document.styles()[item.node], images_of(document, item.node));
                !painted) {
                return painted;
            }
            break;
        }
        case InlineItemKind::close:
            if (open_count > 0) {
                opacity_ = outer_opacity.at(open_count - 1);
                if (const std::expected<void, Error> closed = close_inline(open_count); !closed) {
                    return closed;
                }
                --open_count;
            }
            break;
        case InlineItemKind::text:
            if (const std::expected<void, Error> painted = paint_text(document, run, item);
                !painted) {
                return painted;
            }
            break;
        default:
            break;
        }
    }
    return paint_ellipses(document, run);
}

std::expected<void, Error> Context::paint_text(const Document& document, const InlineRun& run,
                                               const InlineItem& item) noexcept {
    const Style& style = document.styles()[item.style_node];
    // The first shadow is on top, so the last one comes first.
    for (std::size_t index = style.text_shadow_count; index > 0; --index) {
        const TextShadow& shadow = std::span(style.text_shadows)[index - 1];
        const Color color = shadow.color.is_current ? style.color : shadow.color.color;
        if (const std::expected<void, Error> painted =
                paint_glyphs(document, run, item, shadow.x, shadow.y, color, shadow.blur);
            !painted) {
            return painted;
        }
    }
    return paint_glyphs(document, run, item, 0.0F, 0.0F, style.color);
}

std::expected<void, Error> Context::paint_ellipses(const Document& document,
                                                   const InlineRun& run) noexcept {
    // The ellipsis of each line that overflows, in the color of the
    // container.
    const InlineContent& content = document.inline_content();
    const Style& style = document.styles()[run.container];
    for (const LineCut& cut : line_cuts_.span()) {
        if (cut.cut < 0.0F) {
            continue;
        }
        float pen = cut.ellipsis_x;
        text_part_open_ = false;
        for (const InlineGlyph& glyph : content.ellipsis(run)) {
            if (const std::expected<void, Error> painted =
                    paint_glyph(document, glyph, pen, cut.baseline, style.color, 0.0F);
                !painted) {
                return painted;
            }
            pen += glyph.advance;
        }
    }
    return {};
}

std::expected<void, Error> Context::find_line_cuts(const Document& document,
                                                   const InlineRun& run) noexcept {
    line_cuts_.clear();
    const Style& style = document.styles()[run.container];
    const InlineContent& content = document.inline_content();
    if (style.text_overflow != TextOverflow::ellipsis ||
        computed_overflow(style).x == Overflow::visible || run.ellipsis_glyph_count == 0) {
        return {};
    }
    const LayoutBox& container = document.boxes()[run.container];
    const float limit =
        container.x + container.width - container.border.right - container.padding.right;
    float ellipsis_width = 0.0F;
    for (const InlineGlyph& glyph : content.ellipsis(run)) {
        ellipsis_width += glyph.advance;
    }
    if (const std::expected<void, Error> found =
            find_overflow(document, run, limit - ellipsis_width, limit);
        !found) {
        return found;
    }
    place_ellipses(document, run);
    return {};
}

std::expected<void, Error> Context::find_overflow(const Document& document, const InlineRun& run,
                                                  float cut, float limit) noexcept {
    const InlineContent& content = document.inline_content();
    const LayoutBox& container = document.boxes()[run.container];
    const std::span<const GlyphPlace> places = document.glyph_places();
    for (const InlineItem& item : content.items(run)) {
        for (std::uint32_t index = item.first_glyph; index < item.first_glyph + item.glyph_count;
             ++index) {
            const InlineGlyph& glyph = content.glyphs()[index];
            const float x_position = container.x + places[index].x;
            const float baseline = container.y + places[index].y;
            if (line_cuts_.empty() || line_cuts_[line_cuts_.size() - 1].baseline != baseline) {
                if (const std::expected<void, Error> added = line_cuts_.push_back(
                        LineCut{.baseline = baseline, .cut = -1.0F, .ellipsis_x = 0.0F});
                    !added) {
                    return added;
                }
            }
            if ((glyph.flags & glyph_space) == 0 &&
                x_position + glyph.advance > limit + cut_slack) {
                line_cuts_[line_cuts_.size() - 1].cut = cut;
            }
        }
    }
    return {};
}

void Context::place_ellipses(const Document& document, const InlineRun& run) noexcept {
    const InlineContent& content = document.inline_content();
    const LayoutBox& container = document.boxes()[run.container];
    const std::span<const GlyphPlace> places = document.glyph_places();
    // The ellipsis starts after the last glyph that ends before the cut.
    std::size_t line = 0;
    for (const InlineItem& item : content.items(run)) {
        for (std::uint32_t index = item.first_glyph; index < item.first_glyph + item.glyph_count;
             ++index) {
            const float baseline = container.y + places[index].y;
            while (line < line_cuts_.size() && line_cuts_[line].baseline != baseline) {
                ++line;
            }
            if (line == line_cuts_.size()) {
                return;
            }
            LineCut& cut = line_cuts_[line];
            const float end = container.x + places[index].x + content.glyphs()[index].advance;
            if (cut.cut >= 0.0F && end <= cut.cut + cut_slack) {
                cut.ellipsis_x = std::max(cut.ellipsis_x, end);
            }
        }
    }
    for (LineCut& cut : line_cuts_.span()) {
        if (cut.cut >= 0.0F && cut.ellipsis_x == 0.0F) {
            cut.ellipsis_x = container.x + container.border.left + container.padding.left;
        }
    }
}

bool Context::glyph_visible(const Document& document, std::uint32_t index, float x_position,
                            float baseline) const noexcept {
    const float end = x_position + document.inline_content().glyphs()[index].advance;
    for (const LineCut& line : line_cuts_.span()) {
        if (line.baseline == baseline) {
            return line.cut < 0.0F || end <= line.cut + cut_slack;
        }
    }
    return true;
}

std::expected<void, Error> Context::paint_glyphs(const Document& document, const InlineRun& run,
                                                 const InlineItem& item, float offset_x,
                                                 float offset_y, Color color, float blur) noexcept {
    const InlineContent& content = document.inline_content();
    const std::span<const GlyphPlace> places = document.glyph_places();
    if (color.alpha == 0) {
        return {};
    }
    const LayoutBox& container = document.boxes()[run.container];
    text_part_open_ = false;
    for (std::uint32_t index = item.first_glyph; index < item.first_glyph + item.glyph_count;
         ++index) {
        const float x_position = container.x + places[index].x;
        const float baseline = container.y + places[index].y;
        if (!glyph_visible(document, index, x_position, baseline)) {
            continue;
        }
        if (const std::expected<void, Error> painted =
                paint_glyph(document, content.glyphs()[index], x_position + offset_x,
                            baseline + offset_y, color, blur);
            !painted) {
            return painted;
        }
    }
    return {};
}

std::expected<void, Error> Context::paint_glyph(const Document& document, const InlineGlyph& glyph,
                                                float x_position, float baseline, Color color,
                                                float blur) noexcept {
    if (atlas_ == nullptr || (glyph.flags & glyph_space) != 0) {
        return {};
    }
    const Font& font = *document.font_faces()[glyph.face].font;
    // Glyph images and their places use device px. The baseline is on a
    // whole device px, so that all lines are as sharp as each other.
    const float ratio = device_pixel_ratio();
    const float device_size = glyph.size * ratio;
    const float device_x = (x_position + glyph.x_offset) * ratio;
    const float device_baseline = nearest_pixels((baseline - glyph.y_offset) * ratio);
    // A page size is a power of two in practice, and then a product with its
    // inverse is exact. The same is true for a pixel ratio of 1.
    const auto page = static_cast<float>(atlas_->page_size());
    const bool exact_page = std::has_single_bit(atlas_->page_size());
    const float inverse_page = 1.0F / page;
    const auto texture_coordinate = [&](std::uint32_t texel) noexcept {
        return exact_page ? static_cast<float>(texel) * inverse_page
                          : static_cast<float>(texel) / page;
    };
    const auto css_px = [ratio](float device_px) noexcept {
        return ratio == 1.0F ? device_px : device_px / ratio;
    };
    // A scale or a rotation would make coverage images soft, so text under
    // one gets SDF glyphs. A blurred shadow needs a coverage image, which the
    // atlas blurs, also for large text and under a transform: it is soft in
    // any case.
    const bool small = device_size <= viewport_.bitmap_text_limit && transform_.is_translation();
    if ((small || blur > 0.0F) && device_size <= max_bitmap_text_size) {
        // A coverage image at the real size, with its origin at one of
        // subpixel_steps places in a px. Its left side is on a whole px.
        constexpr auto steps = static_cast<float>(subpixel_steps);
        float whole_x = floor_pixels(device_x);
        auto step = static_cast<std::uint32_t>(nearest_pixels((device_x - whole_x) * steps));
        if (step >= subpixel_steps) {
            whole_x += 1.0F;
            step = 0;
        }
        // The CSS blur is twice the standard deviation of the Gaussian blur.
        const GlyphForm form{
            .size = static_cast<std::uint32_t>(nearest_pixels(device_size * GlyphForm::size_units)),
            .step = step,
            .blur = static_cast<std::uint32_t>(
                nearest_pixels(blur / 2.0F * ratio * GlyphForm::blur_units)),
        };
        // Text too small for one size unit would get the form of SDF images.
        if (form.is_sdf()) {
            return {};
        }
        const std::expected<AtlasGlyph, Error> found = atlas_->find(font, glyph.glyph, form);
        if (!found) {
            return std::unexpected(found.error());
        }
        if (found->texture == 0) {
            return {};
        }
        const float left = whole_x + static_cast<float>(found->left);
        const float top = device_baseline - static_cast<float>(found->top);
        return add_quad(RKUI_MATERIAL_GLYPH_COVERAGE, found->texture,
                        Quad{
                            .left = css_px(left),
                            .top = css_px(top),
                            .right = css_px(left + static_cast<float>(found->width)),
                            .bottom = css_px(top + static_cast<float>(found->height)),
                            .u0 = texture_coordinate(found->x),
                            .v0 = texture_coordinate(found->y),
                            .u1 = texture_coordinate(found->x + found->width),
                            .v1 = texture_coordinate(found->y + found->height),
                        },
                        color);
    }
    const std::expected<AtlasGlyph, Error> found = atlas_->find(font, glyph.glyph);
    if (!found) {
        return std::unexpected(found.error());
    }
    if (found->texture == 0) {
        return {};
    }
    const float scale = glyph.size / sdf_em_size;
    const float left = x_position + glyph.x_offset + (static_cast<float>(found->left) * scale);
    const float top = css_px(device_baseline) - (static_cast<float>(found->top) * scale);
    return add_quad(RKUI_MATERIAL_GLYPH, found->texture,
                    Quad{
                        .left = left,
                        .top = top,
                        .right = left + (static_cast<float>(found->width) * scale),
                        .bottom = top + (static_cast<float>(found->height) * scale),
                        .u0 = texture_coordinate(found->x),
                        .v0 = texture_coordinate(found->y),
                        .u1 = texture_coordinate(found->x + found->width),
                        .v1 = texture_coordinate(found->y + found->height),
                    },
                    color);
}

namespace {

// The fill color of the look of a control: accent-color, or Chrome's blue
// for auto. As Chrome does, an accent color that is not opaque is put over
// white, so that the look is opaque.
Color accent_of(const Style& style) noexcept {
    constexpr Color chrome_accent{.red = 0x00, .green = 0x75, .blue = 0xff, .alpha = 255};
    if (style.accent_color_auto) {
        return chrome_accent;
    }
    constexpr std::uint8_t full = 255;
    const Color color = style.accent_color;
    const auto over_white = [&color](std::uint8_t channel) noexcept {
        return static_cast<std::uint8_t>(
            ((unsigned{channel} * color.alpha) + (unsigned{full} * (full - color.alpha))) / full);
    };
    return Color{
        .red = over_white(color.red),
        .green = over_white(color.green),
        .blue = over_white(color.blue),
        .alpha = full,
    };
}

// Chrome's accent color of a pressed control, for accent-color: auto.
constexpr Color chrome_pressed_accent{.red = 0x37, .green = 0x93, .blue = 0xff, .alpha = 255};

// The states that change the look of a control.
enum class LookState : std::uint8_t {
    normal,
    pressed,
    disabled,
};
constexpr std::size_t look_state_count = 3;

// The look state of a checkbox or a range. Chrome also changes a custom
// accent color when the control is pressed, but with a formula that the
// library does not copy. So only a control with accent-color: auto gets the
// pressed look.
LookState look_state(const Document& document, NodeIndex node) noexcept {
    if (document.dom().is_disabled(document.dom().nodes()[node])) {
        return LookState::disabled;
    }
    if ((document.states()[node] & element_state_active) != 0 &&
        document.styles()[node].accent_color_auto) {
        return LookState::pressed;
    }
    return LookState::normal;
}

// The fifth root of a value in (0, 1], by Newton's method from above.
double fifth_root(double value) noexcept {
    constexpr int max_steps = 64;
    constexpr double fifth = 5.0;
    double root = 1.0;
    for (int step = 0; step < max_steps; ++step) {
        const double square = root * root;
        const double next = root - (((square * square * root) - value) / (fifth * square * square));
        if (!(next < root)) {
            break;
        }
        root = next;
    }
    return root;
}

// The linear light of an sRGB channel, as in CSS Color 4: the core has no
// pow(), so x^2.4 is x^2 times the fifth root of x^2.
double linear_channel(std::uint8_t channel) noexcept {
    constexpr double full = 255.0;
    constexpr double linear_limit = 0.04045;
    constexpr double linear_scale = 12.92;
    constexpr double offset = 0.055;
    constexpr double scale = 1.055;
    const double value = static_cast<double>(channel) / full;
    if (value <= linear_limit) {
        return value / linear_scale;
    }
    const double base = (value + offset) / scale;
    return base * base * fifth_root(base * base);
}

// The relative luminance of a color, as in CSS Color 4.
double luminance_of(Color color) noexcept {
    constexpr double red_weight = 0.2126;
    constexpr double green_weight = 0.7152;
    constexpr double blue_weight = 0.0722;
    return (red_weight * linear_channel(color.red)) + (green_weight * linear_channel(color.green)) +
           (blue_weight * linear_channel(color.blue));
}

// True when the contrast of an accent color with a light background is
// below 3. Chrome then draws the part of a control on that background dark:
// the check mark on white, and the track on its light track color. An
// accent color that is lighter than the background has a contrast below
// 1.2 with these backgrounds, so the background is the light color here.
bool low_contrast(Color accent, Color background) noexcept {
    constexpr double offset = 0.05;
    constexpr double limit = 3.0;
    return luminance_of(background) + offset < limit * (luminance_of(accent) + offset);
}

} // namespace

std::expected<void, Error> Context::paint_checkbox(const Document& document,
                                                   NodeIndex node) noexcept {
    // Chrome's look: a white box with a gray border of 1 px, or a filled box
    // with a check mark when checked. The outer radius is 2.5 px, because
    // Chrome draws a border of radius 2 px on the middle of the border.
    // Chrome's dark focus ring goes from 3 px to 1 px out of the box, with
    // an outer radius of 3 px.
    constexpr float radius = 2.5F;
    constexpr float border = 1.0F;
    constexpr float ring_outset = 3.0F;
    constexpr float ring_radius = 3.0F;
    // Chrome draws the look on whole device px, as other boxes.
    const LayoutBox box = snapped_place(document.boxes()[node]);
    const LookState state = look_state(document, node);
    const auto ring = [&] noexcept {
        return paint_focus_ring(document, node, ring_outset, ring_radius);
    };
    // Chrome draws the largest square in the middle of the box.
    const float size = std::min(box.width, box.height);
    const rkui_rect square{
        .x = box.x + ((box.width - size) / 2.0F),
        .y = box.y + ((box.height - size) / 2.0F),
        .width = size,
        .height = size,
    };
    if ((document.states()[node] & element_state_checked) == 0) {
        // A disabled checkbox has Chrome's gray of alpha 0.3 (0x4d) over a
        // light fill.
        constexpr Color white{.red = 255, .green = 255, .blue = 255, .alpha = 255};
        constexpr Color disabled_white{.red = 0xf5, .green = 0xf5, .blue = 0xf5, .alpha = 0xad};
        constexpr std::array<Color, look_state_count> frames = {
            Color{.red = 0x76, .green = 0x76, .blue = 0x76, .alpha = 255},
            Color{.red = 0x8d, .green = 0x8d, .blue = 0x8d, .alpha = 255},
            Color{.red = 0x76, .green = 0x76, .blue = 0x76, .alpha = 0x4d},
        };
        return add_look_box(square, radius, state == LookState::disabled ? disabled_white : white,
                            border, std::span(frames)[static_cast<std::size_t>(state)])
            .and_then(ring);
    }
    // Chrome's disabled check: its gray of alpha 0.3 over the light fill,
    // and a white check mark of alpha 0.6 (0x99).
    constexpr Color disabled_fill{.red = 0xc4, .green = 0xc4, .blue = 0xc4, .alpha = 0xc6};
    constexpr Color white_mark{.red = 255, .green = 255, .blue = 255, .alpha = 255};
    constexpr Color disabled_mark{.red = 255, .green = 255, .blue = 255, .alpha = 0x99};
    constexpr Color dark_mark{.red = 0x3b, .green = 0x3b, .blue = 0x3b, .alpha = 255};
    Color fill = accent_of(document.styles()[node]);
    Color mark = low_contrast(fill, white_mark) ? dark_mark : white_mark;
    if (state == LookState::pressed) {
        fill = chrome_pressed_accent;
    } else if (state == LookState::disabled) {
        fill = disabled_fill;
        mark = disabled_mark;
    }
    if (const std::expected<void, Error> added = add_look_box(square, radius, fill, 0.0F, fill);
        !added) {
        return added;
    }
    return paint_check_mark(square, mark).and_then(ring);
}

std::expected<void, Error> Context::paint_focus_ring(const Document& document, NodeIndex node,
                                                     float outset, float radius) noexcept {
    if ((document.states()[node] & element_state_focus) == 0 || !focus_visible_) {
        return {};
    }
    // Chrome draws the look on whole device px, as other boxes.
    const LayoutBox box = snapped_place(document.boxes()[node]);
    constexpr Color clear{.red = 0, .green = 0, .blue = 0, .alpha = 0};
    constexpr Color white{.red = 255, .green = 255, .blue = 255, .alpha = 255};
    constexpr Color dark{.red = 0x10, .green = 0x10, .blue = 0x10, .alpha = 255};
    constexpr float white_line = 1.0F;
    constexpr float dark_line = 2.0F;
    const auto ring = [&box](float out) noexcept {
        return rkui_rect{
            .x = box.x - out,
            .y = box.y - out,
            .width = box.width + (both_sides * out),
            .height = box.height + (both_sides * out),
        };
    };
    return add_look_box(ring(outset + white_line), radius + white_line, clear, white_line, white)
        .and_then(
            [&] noexcept { return add_look_box(ring(outset), radius, clear, dark_line, dark); });
}

std::expected<void, Error> Context::paint_check_mark(const rkui_rect& square,
                                                     Color color) noexcept {
    // Chrome strokes the path (0.2, 0.5), (0.4, 0.7), (0.8, 0.2) of the box.
    // The stroke is 0.16 of the box wide. One box makes the same shape: its
    // local x axis goes along the second segment of the path and its y axis
    // along the first. Its left border is then the first segment and its
    // bottom border the second. The corner is exact, and no part of the
    // mark is painted two times, which shows when the mark is not opaque.
    // The ends are cut along the other segment, about 6 degrees off the
    // square ends of Chrome.
    constexpr double start_x = 0.2;
    constexpr double start_y = 0.5;
    constexpr double corner_x = 0.4;
    constexpr double corner_y = 0.7;
    constexpr double end_x = 0.8;
    constexpr double end_y = 0.2;
    constexpr double stroke_part = 0.16;
    const auto size = static_cast<double>(square.width);
    const double first_x = (corner_x - start_x) * size;
    const double first_y = (corner_y - start_y) * size;
    const double second_x = (end_x - corner_x) * size;
    const double second_y = (end_y - corner_y) * size;
    const double first_length = square_root((first_x * first_x) + (first_y * first_y));
    const double second_length = square_root((second_x * second_x) + (second_y * second_y));
    if (!(first_length > 0.0) || !(second_length > 0.0)) {
        return {};
    }
    // The unit directions of the two segments. A stroke of width w across
    // a slanted axis is w / sine wide in the local space, where sine is the
    // sine of the angle between the segments.
    const Affine axes{
        .a = second_x / second_length,
        .b = second_y / second_length,
        .c = first_x / first_length,
        .d = first_y / first_length,
    };
    const double sine = (axes.a * axes.d) - (axes.b * axes.c);
    const double border = (stroke_part * size) / sine;
    const double half = border / static_cast<double>(both_sides);
    // The local origin is the outer corner of the box, so that the middles
    // of the borders meet at the corner of the path.
    const double corner_left = static_cast<double>(square.x) + (corner_x * size);
    const double corner_top = static_cast<double>(square.y) + (corner_y * size);
    const RestoreValue restore_transform(transform_);
    transform_ = transform_ *
                 translation(corner_left - (half * axes.a) - (first_length * axes.c),
                             corner_top - (half * axes.b) - (first_length * axes.d)) *
                 axes;
    // The top and right sides get a negative width: the inner shape then
    // goes out of the box there. With a width of 0, the soft edges of the
    // inner and the outer shape are at the same place and leave a thin edge
    // of the mark color along those sides. The soft edge is 1 px of the
    // screen, which is more than 1 px of the box under a small scale, so the
    // inner shape goes out by the size of the box.
    constexpr Color clear{.red = 0, .green = 0, .blue = 0, .alpha = 0};
    const float out_of_box = -square.width;
    const auto width = static_cast<float>(border);
    return add_look_box(
        rkui_rect{
            .x = 0.0F,
            .y = 0.0F,
            .width = static_cast<float>(second_length + half),
            .height = static_cast<float>(first_length + half),
        },
        0.0F, clear, std::array<float, side_count>{out_of_box, out_of_box, width, width}, color);
}

std::expected<void, Error> Context::add_look_box(const rkui_rect& rect, float radius, Color fill,
                                                 float border, Color border_color) noexcept {
    return add_look_box(rect, radius, fill,
                        std::array<float, side_count>{border, border, border, border},
                        border_color);
}

std::expected<void, Error> Context::add_look_box(const rkui_rect& rect, float radius, Color fill,
                                                 std::array<float, side_count> borders,
                                                 Color border_color) noexcept {
    rkui_material_data data{};
    data.shape.rect = rect;
    std::ranges::fill(data.shape.radii, radius);
    const Color faded_border = faded(border_color);
    for (std::size_t side = 0; side < side_count; ++side) {
        std::span(data.border_widths)[side] = std::span(borders)[side];
        const std::span<std::uint8_t, 4> target(std::span(data.border_colors)[side]);
        target[0] = faded_border.red;
        target[1] = faded_border.green;
        target[2] = faded_border.blue;
        target[3] = faded_border.alpha;
    }
    return add_quad(RKUI_MATERIAL_ROUNDED_BOX, 0,
                    Quad{
                        .left = rect.x,
                        .top = rect.y,
                        .right = rect.x + rect.width,
                        .bottom = rect.y + rect.height,
                        .u0 = rect.x,
                        .v0 = rect.y,
                        .u1 = rect.x + rect.width,
                        .v1 = rect.y + rect.height,
                    },
                    fill, &data);
}

std::expected<void, Error> Context::paint_caret(const Document& document, NodeIndex node) noexcept {
    // A line one px wide in the text color, as high as the font, at the
    // caret.
    constexpr float caret_width = 1.0F;
    const LayoutBox& box = document.boxes()[node];
    const Style& style = document.styles()[node];
    const float content_top = box.y + box.border.top + box.padding.top;
    const float content_height =
        box.height - box.border.top - box.padding.top - box.border.bottom - box.padding.bottom;
    const FontBoxMetrics metrics = document.inline_content().metrics(node);
    const float height = metrics.ascent + metrics.descent;
    const float top = content_top + ((content_height - height) / 2.0F);
    const float x_position = nearest_pixels(document.caret_x(node));
    return add_solid(x_position, top, x_position + caret_width, top + height, style.color);
}

std::expected<void, Error> Context::paint_range(const Document& document, NodeIndex node) noexcept {
    // Chrome's look: a track 8 px high with round ends and a border of
    // gray at alpha 0.5, the part of the track up to the center of the
    // thumb in the accent color, and a round thumb. The value part ends
    // under the thumb, so its round end does not show.
    constexpr float track_height = 8.0F;
    constexpr float line = 1.0F;
    // Chrome draws the look on whole device px, as other boxes.
    const LayoutBox box = snapped_place(document.boxes()[node]);
    const Node& element = document.dom().nodes()[node];
    const LookState state = look_state(document, node);
    // The track and its border in each look state. A disabled range has
    // Chrome's colors of alpha 0.3 (0x4d) and a gray thumb.
    constexpr std::array<Color, look_state_count> tracks = {
        Color{.red = 0xef, .green = 0xef, .blue = 0xef, .alpha = 255},
        Color{.red = 0xf5, .green = 0xf5, .blue = 0xf5, .alpha = 255},
        Color{.red = 0xef, .green = 0xef, .blue = 0xef, .alpha = 0x4d},
    };
    constexpr std::array<Color, look_state_count> frames = {
        Color{.red = 0x76, .green = 0x76, .blue = 0x76, .alpha = 0x80},
        Color{.red = 0x8d, .green = 0x8d, .blue = 0x8d, .alpha = 0x80},
        Color{.red = 0x76, .green = 0x76, .blue = 0x76, .alpha = 0x4d},
    };
    constexpr Color disabled_fill{.red = 0xcb, .green = 0xcb, .blue = 0xcb, .alpha = 255};
    // With a light accent color, Chrome draws the track dark, with a light
    // border.
    constexpr Color dark_track{.red = 0x3b, .green = 0x3b, .blue = 0x3b, .alpha = 255};
    constexpr Color dark_frame{.red = 0x85, .green = 0x85, .blue = 0x85, .alpha = 255};
    const auto index = static_cast<std::size_t>(state);
    Color accent = accent_of(document.styles()[node]);
    Color track = std::span(tracks)[index];
    Color frame = std::span(frames)[index];
    if (state == LookState::pressed) {
        accent = chrome_pressed_accent;
    } else if (state == LookState::disabled) {
        accent = disabled_fill;
    } else if (low_contrast(accent, track)) {
        track = dark_track;
        frame = dark_frame;
    }
    const RangeRules rules = RangeRules::of(document.dom(), element);
    const double span = rules.max - rules.min;
    const double fraction = span > 0.0 ? (document.range_value(node) - rules.min) / span : 0.0;
    const float center =
        box.x + (range_thumb_width / 2.0F) +
        static_cast<float>(fraction * static_cast<double>(box.width - range_thumb_width));
    const float middle = box.y + (box.height / 2.0F);
    const float top = middle - (track_height / 2.0F);
    const float half_thumb = range_thumb_width / 2.0F;
    const float track_radius = track_height / 2.0F;
    return add_look_box(rkui_rect{.x = box.x, .y = top, .width = box.width, .height = track_height},
                        track_radius, track, line, frame)
        .and_then([&] noexcept {
            return add_look_box(
                rkui_rect{.x = box.x, .y = top, .width = center - box.x, .height = track_height},
                track_radius, accent, line, frame);
        })
        .and_then([&] noexcept {
            return add_look_box(
                rkui_rect{
                    .x = center - half_thumb,
                    .y = middle - half_thumb,
                    .width = range_thumb_width,
                    .height = range_thumb_width,
                },
                half_thumb, accent, 0.0F, accent);
        })
        .and_then([&] noexcept {
            // Chrome's dark ring of a range goes from 1 px out of the box to
            // 1 px in it, with an outer radius of 4 px.
            constexpr float ring_outset = 1.0F;
            constexpr float ring_radius = 4.0F;
            return paint_focus_ring(document, node, ring_outset, ring_radius);
        });
}

std::expected<void, Error> Context::add_solid(float left, float top, float right, float bottom,
                                              Color color) noexcept {
    // A LayoutBox with only its border box, for add_rectangle(), which
    // also handles a rotation.
    LayoutBox box{};
    box.x = left;
    box.y = top;
    box.width = right - left;
    box.height = bottom - top;
    return add_rectangle(box, color);
}

std::expected<void, Error> Context::paint_background(const LayoutBox& box, const Style& style,
                                                     Document::NodeImages images) noexcept {
    if (box.width <= 0.0F || box.height <= 0.0F) {
        return {};
    }
    const Color color = style.background_color;
    const std::array<float, radius_count> radii = used_radii(box, style);
    if (const std::expected<void, Error> painted = paint_box_shadows(box, style, radii, false);
        !painted) {
        return painted;
    }
    const bool has_radius =
        std::ranges::any_of(radii, [](float radius) noexcept { return radius > 0.0F; });
    // A nine-slice image takes the place of the border.
    const bool has_frame = images.frame != 0;
    bool has_border = false;
    for (std::size_t side = 0; side < side_count; ++side) {
        has_border = has_border || (style.border_width(side) > 0.0F && !has_frame);
    }
    const bool has_inset = has_visible_inset_shadow(style);
    const ImageType image = style.background_image.type;
    const bool has_gradient =
        image == ImageType::linear_gradient || image == ImageType::radial_gradient;
    const bool has_image = image == ImageType::url && images.background != 0;
    if (!has_inset && !has_gradient && !has_image) {
        const std::expected<void, Error> painted =
            has_border ? add_rounded_box(box, style, radii, color, true)
                       : paint_background_color(box, style, radii, has_radius);
        if (!painted || !has_frame) {
            return painted;
        }
        return add_nine_slice(box, style, images_[images.frame - 1]);
    }
    // The background image and the inset shadows go between the background
    // color and the border, so these are separate commands.
    if (const std::expected<void, Error> painted =
            paint_background_color(box, style, radii, has_radius);
        !painted) {
        return painted;
    }
    if (has_gradient) {
        if (const std::expected<void, Error> painted = add_gradient(box, style, radii); !painted) {
            return painted;
        }
    }
    if (has_image) {
        if (const std::expected<void, Error> painted =
                add_background_image(box, style, radii, images_[images.background - 1]);
            !painted) {
            return painted;
        }
    }
    if (const std::expected<void, Error> painted = paint_box_shadows(box, style, radii, true);
        !painted) {
        return painted;
    }
    if (has_frame) {
        return add_nine_slice(box, style, images_[images.frame - 1]);
    }
    if (!has_border) {
        return {};
    }
    return add_rounded_box(box, style, radii, Color{.red = 0, .green = 0, .blue = 0, .alpha = 0},
                           true);
}

std::expected<void, Error> Context::add_nine_slice(const LayoutBox& box, const Style& style,
                                                   const ImageFile& image) noexcept {
    rkui_material_data data{};
    data.shape.rect = rkui_rect{.x = box.x, .y = box.y, .width = box.width, .height = box.height};
    const std::array<float, side_count> sizes = {
        static_cast<float>(image.height),
        static_cast<float>(image.width),
        static_cast<float>(image.height),
        static_cast<float>(image.width),
    };
    for (std::size_t side = 0; side < side_count; ++side) {
        const float inset = std::span(style.nine_slice.insets)[side];
        // An inset larger than the image is all of the image.
        std::span(data.slice)[side] = std::min(inset / std::span(sizes)[side], 1.0F);
        std::span(data.slice_widths)[side] = inset;
    }
    constexpr std::uint8_t opaque = 0xFF;
    return add_quad(RKUI_MATERIAL_NINE_SLICE, image.texture,
                    Quad{
                        .left = box.x,
                        .top = box.y,
                        .right = box.x + box.width,
                        .bottom = box.y + box.height,
                        .u0 = box.x,
                        .v0 = box.y,
                        .u1 = box.x + box.width,
                        .v1 = box.y + box.height,
                    },
                    Color{.red = opaque, .green = opaque, .blue = opaque, .alpha = opaque}, &data);
}

std::expected<void, Error> Context::paint_background_color(const LayoutBox& box, const Style& style,
                                                           std::span<const float> radii,
                                                           bool has_radius) noexcept {
    const Color color = style.background_color;
    if (color.alpha == 0) {
        return {};
    }
    return has_radius ? add_rounded_box(box, style, radii, color, false)
                      : add_rectangle(box, color);
}

std::expected<void, Error> Context::add_rounded_box(const LayoutBox& box, const Style& style,
                                                    std::span<const float> radii, Color color,
                                                    bool border) noexcept {
    rkui_material_data data{};
    data.shape.rect = rkui_rect{.x = box.x, .y = box.y, .width = box.width, .height = box.height};
    std::ranges::copy(radii, std::begin(data.shape.radii));
    for (std::size_t side = 0; side < side_count; ++side) {
        std::span(data.border_widths)[side] = border ? style.border_width(side) : 0.0F;
        const ColorValue& value = std::span(style.border_color)[side];
        const Color side_color = faded(value.is_current ? style.color : value.color);
        const std::span<std::uint8_t, 4> target(std::span(data.border_colors)[side]);
        target[0] = side_color.red;
        target[1] = side_color.green;
        target[2] = side_color.blue;
        target[3] = side_color.alpha;
    }
    // The shader works in the local space of the box, which is the same as
    // the space of the vertices with no transform.
    return add_quad(RKUI_MATERIAL_ROUNDED_BOX, 0,
                    Quad{
                        .left = box.x,
                        .top = box.y,
                        .right = box.x + box.width,
                        .bottom = box.y + box.height,
                        .u0 = box.x,
                        .v0 = box.y,
                        .u1 = box.x + box.width,
                        .v1 = box.y + box.height,
                    },
                    color, &data);
}

std::expected<void, Error> Context::paint_box_shadows(const LayoutBox& box, const Style& style,
                                                      std::span<const float> radii,
                                                      bool inset) noexcept {
    // The first shadow is on top, so the last one comes first.
    for (std::size_t index = style.box_shadow_count; index > 0; --index) {
        const BoxShadow& shadow = std::span(style.box_shadows)[index - 1];
        if (shadow.inset != inset || !is_visible(shadow, style.color)) {
            continue;
        }
        if (const std::expected<void, Error> painted = paint_box_shadow(box, style, radii, shadow);
            !painted) {
            return painted;
        }
    }
    return {};
}

std::expected<void, Error> Context::paint_box_shadow(const LayoutBox& box, const Style& style,
                                                     std::span<const float> radii,
                                                     const BoxShadow& shadow) noexcept {
    const Color color = shadow.color.is_current ? style.color : shadow.color.color;
    // The blur of CSS is twice the standard deviation of the Gaussian blur.
    const float sigma = shadow.blur / 2.0F;
    rkui_material_data data{};
    data.blur = sigma;
    if (shadow.inset) {
        return paint_inset_shadow(box, style, radii, shadow, color, data);
    }
    data.clip.rect = rkui_rect{.x = box.x, .y = box.y, .width = box.width, .height = box.height};
    std::ranges::copy(radii, std::begin(data.clip.radii));
    const float width = box.width + (both_sides * shadow.spread);
    const float height = box.height + (both_sides * shadow.spread);
    if (color.alpha == 0 || width <= 0.0F || height <= 0.0F) {
        return {};
    }
    data.shape.rect = rkui_rect{
        .x = box.x + shadow.x - shadow.spread,
        .y = box.y + shadow.y - shadow.spread,
        .width = width,
        .height = height,
    };
    for (std::size_t index = 0; index < radii.size(); ++index) {
        std::span(data.shape.radii)[index] = spread_radius(radii[index], shadow.spread);
    }
    // The blur goes 3 standard deviations past the shape: past that, it
    // adds less than 1/256 of the color.
    const float margin = 3.0F * sigma;
    const Quad quad{
        .left = data.shape.rect.x - margin,
        .top = data.shape.rect.y - margin,
        .right = data.shape.rect.x + data.shape.rect.width + margin,
        .bottom = data.shape.rect.y + data.shape.rect.height + margin,
        .u0 = data.shape.rect.x - margin,
        .v0 = data.shape.rect.y - margin,
        .u1 = data.shape.rect.x + data.shape.rect.width + margin,
        .v1 = data.shape.rect.y + data.shape.rect.height + margin,
    };
    return add_quad(RKUI_MATERIAL_SHADOW, 0, quad, color, &data);
}

std::expected<void, Error> Context::paint_inset_shadow(const LayoutBox& box, const Style& style,
                                                       std::span<const float> radii,
                                                       const BoxShadow& shadow, Color color,
                                                       rkui_material_data& data) noexcept {
    // An inset shadow is in the padding box, whose radii are the radii of
    // the border box made smaller by the border widths.
    const float top = style.border_width(side_top);
    const float right = style.border_width(side_right);
    const float bottom = style.border_width(side_bottom);
    const float left = style.border_width(side_left);
    const rkui_rect padding{
        .x = box.x + left,
        .y = box.y + top,
        .width = box.width - left - right,
        .height = box.height - top - bottom,
    };
    if (color.alpha == 0 || padding.width <= 0.0F || padding.height <= 0.0F) {
        return {};
    }
    const std::array<float, radius_count> shrink = {
        left, top, right, top, right, bottom, left, bottom,
    };
    data.flags = RKUI_MATERIAL_FLAG_INSET;
    data.clip.rect = padding;
    for (std::size_t index = 0; index < radius_count; ++index) {
        std::span(data.clip.radii)[index] = std::max(radii[index] - std::span(shrink)[index], 0.0F);
        std::span(data.shape.radii)[index] =
            spread_radius(std::span(data.clip.radii)[index], -shadow.spread);
    }
    data.shape.rect = rkui_rect{
        .x = padding.x + shadow.x + shadow.spread,
        .y = padding.y + shadow.y + shadow.spread,
        .width = std::max(padding.width - (both_sides * shadow.spread), 0.0F),
        .height = std::max(padding.height - (both_sides * shadow.spread), 0.0F),
    };
    return add_quad(RKUI_MATERIAL_SHADOW, 0,
                    Quad{
                        .left = padding.x,
                        .top = padding.y,
                        .right = padding.x + padding.width,
                        .bottom = padding.y + padding.height,
                        .u0 = padding.x,
                        .v0 = padding.y,
                        .u1 = padding.x + padding.width,
                        .v1 = padding.y + padding.height,
                    },
                    color, &data);
}

std::expected<void, Error> Context::add_content_image(const LayoutBox& box, const Style& style,
                                                      const ImageFile& image) noexcept {
    const float left = box.border.left + box.padding.left;
    const float top = box.border.top + box.padding.top;
    const float right = box.border.right + box.padding.right;
    const float bottom = box.border.bottom + box.padding.bottom;
    const rkui_rect content{
        .x = box.x + left,
        .y = box.y + top,
        .width = box.width - left - right,
        .height = box.height - top - bottom,
    };
    if (content.width <= 0.0F || content.height <= 0.0F) {
        return {};
    }
    // The corners of the content box are the corners of the border box made
    // smaller by the border and the padding.
    const std::array<float, radius_count> radii = used_radii(box, style);
    const std::array<float, radius_count> shrink = {
        left, top, right, top, right, bottom, left, bottom,
    };
    rkui_material_data data{};
    data.shape.rect = content;
    for (std::size_t index = 0; index < radius_count; ++index) {
        std::span(data.shape.radii)[index] =
            std::max(std::span(radii)[index] - std::span(shrink)[index], 0.0F);
    }
    data.geometry[0] = content.x;
    data.geometry[1] = content.y;
    data.geometry[2] = content.width;
    data.geometry[3] = content.height;
    constexpr std::uint8_t opaque = 0xFF;
    return add_quad(RKUI_MATERIAL_TEXTURED, image.texture,
                    Quad{
                        .left = content.x,
                        .top = content.y,
                        .right = content.x + content.width,
                        .bottom = content.y + content.height,
                        .u0 = content.x,
                        .v0 = content.y,
                        .u1 = content.x + content.width,
                        .v1 = content.y + content.height,
                    },
                    Color{.red = opaque, .green = opaque, .blue = opaque, .alpha = opaque}, &data);
}

std::expected<void, Error> Context::add_background_image(const LayoutBox& box, const Style& style,
                                                         std::span<const float> radii,
                                                         const ImageFile& image) noexcept {
    // The image fills the border box, from the top left of the padding box
    // (the background positioning area).
    rkui_material_data data{};
    data.shape.rect = rkui_rect{.x = box.x, .y = box.y, .width = box.width, .height = box.height};
    std::ranges::copy(radii, std::begin(data.shape.radii));
    constexpr rkui_material_flags repeat_x = RKUI_MATERIAL_FLAG_REPEAT_X;
    constexpr rkui_material_flags repeat_y = RKUI_MATERIAL_FLAG_REPEAT_Y;
    data.flags =
        (style.background_repeat[0] ? repeat_x : 0U) | (style.background_repeat[1] ? repeat_y : 0U);
    const rkui_rect tile = background_tile(box, style, static_cast<float>(image.width),
                                           static_cast<float>(image.height));
    data.geometry[0] = tile.x;
    data.geometry[1] = tile.y;
    data.geometry[2] = tile.width;
    data.geometry[3] = tile.height;
    constexpr std::uint8_t opaque = 0xFF;
    return add_quad(RKUI_MATERIAL_TEXTURED, image.texture,
                    Quad{
                        .left = box.x,
                        .top = box.y,
                        .right = box.x + box.width,
                        .bottom = box.y + box.height,
                        .u0 = box.x,
                        .v0 = box.y,
                        .u1 = box.x + box.width,
                        .v1 = box.y + box.height,
                    },
                    Color{.red = opaque, .green = opaque, .blue = opaque, .alpha = opaque}, &data);
}

std::expected<void, Error> Context::add_gradient(const LayoutBox& box, const Style& style,
                                                 std::span<const float> radii) noexcept {
    const Image& image = style.background_image;
    // The gradient fills the border box. Its natural size is the padding box
    // (the background positioning area), and background-size and
    // background-position change it. A gradient does not repeat.
    const float area_width = box.width - box.border.left - box.border.right;
    const float area_height = box.height - box.border.top - box.border.bottom;
    const rkui_rect tile = background_tile(box, style, area_width, area_height);
    const GradientLine line = image.type == ImageType::radial_gradient
                                  ? radial_gradient_line(image, tile, style.formulas)
                                  : linear_gradient_line(image, tile);
    rkui_material_data data{};
    data.shape.rect = rkui_rect{.x = box.x, .y = box.y, .width = box.width, .height = box.height};
    std::ranges::copy(radii, std::begin(data.shape.radii));
    data.flags = image.type == ImageType::radial_gradient ? RKUI_MATERIAL_FLAG_RADIAL : 0;
    std::ranges::copy(line.geometry, std::begin(data.geometry));
    data.first_stop = static_cast<std::uint32_t>(gradient_stops_.size());
    data.stop_count = image.stop_count;
    const std::array<float, max_gradient_stops> offsets =
        stop_offsets(image, line.length, style.formulas);
    for (std::size_t index = 0; index < image.stop_count; ++index) {
        // The opacity goes into the vertex alpha, which the shader multiplies
        // by the color of the stops.
        const Color color = stop_color(image, index, style.color);
        const std::expected<void, Error> added = gradient_stops_.push_back(rkui_gradient_stop{
            .offset = std::span(offsets)[index],
            .color = {color.red, color.green, color.blue, color.alpha},
        });
        if (!added) {
            return added;
        }
    }
    constexpr std::uint8_t opaque = 0xFF;
    return add_quad(RKUI_MATERIAL_GRADIENT, 0,
                    Quad{
                        .left = box.x,
                        .top = box.y,
                        .right = box.x + box.width,
                        .bottom = box.y + box.height,
                        .u0 = box.x,
                        .v0 = box.y,
                        .u1 = box.x + box.width,
                        .v1 = box.y + box.height,
                    },
                    Color{.red = opaque, .green = opaque, .blue = opaque, .alpha = opaque}, &data);
}

std::expected<void, Error> Context::add_rectangle(const LayoutBox& box, Color color) noexcept {
    // Under a transform, the edges can be at part pixels, and a solid
    // rectangle would have hard steps there. A rounded box with no radius
    // gives the edges coverage, as Chrome does for a box with a transform.
    if (!moves_whole_pixels()) {
        rkui_material_data data{};
        data.shape.rect =
            rkui_rect{.x = box.x, .y = box.y, .width = box.width, .height = box.height};
        return add_quad(RKUI_MATERIAL_ROUNDED_BOX, 0,
                        Quad{
                            .left = box.x,
                            .top = box.y,
                            .right = box.x + box.width,
                            .bottom = box.y + box.height,
                            .u0 = box.x,
                            .v0 = box.y,
                            .u1 = box.x + box.width,
                            .v1 = box.y + box.height,
                        },
                        color, &data);
    }
    // Solid rectangles do not read the texture coordinates, so they are 0.
    return add_quad(RKUI_MATERIAL_SOLID, 0,
                    Quad{
                        .left = box.x,
                        .top = box.y,
                        .right = box.x + box.width,
                        .bottom = box.y + box.height,
                        .u0 = 0.0F,
                        .v0 = 0.0F,
                        .u1 = 0.0F,
                        .v1 = 0.0F,
                    },
                    color);
}

// A quad with 1 px more on each side, in its positions and its local u and v.
Context::Quad Context::widened(Quad quad) noexcept {
    quad.left -= 1.0F;
    quad.top -= 1.0F;
    quad.right += 1.0F;
    quad.bottom += 1.0F;
    quad.u0 -= 1.0F;
    quad.v0 -= 1.0F;
    quad.u1 += 1.0F;
    quad.v1 += 1.0F;
    return quad;
}

float Context::device_pixel_ratio() const noexcept {
    return std::clamp(viewport_.pixel_ratio, min_pixel_ratio, max_pixel_ratio);
}

bool Context::moves_whole_pixels() const noexcept {
    if (!transform_.is_translation()) {
        return false;
    }
    const auto ratio = static_cast<double>(device_pixel_ratio());
    const auto x_pixels = static_cast<float>(transform_.e * ratio);
    const auto y_pixels = static_cast<float>(transform_.f * ratio);
    return nearest_pixels(x_pixels) == x_pixels && nearest_pixels(y_pixels) == y_pixels;
}

LayoutBox Context::snapped_place(const LayoutBox& box) const noexcept {
    const float ratio = device_pixel_ratio();
    LayoutBox out = box;
    out.x = nearest_pixels(box.x * ratio) / ratio;
    out.y = nearest_pixels(box.y * ratio) / ratio;
    return out;
}

LayoutBox Context::snapped(const LayoutBox& box) const noexcept {
    const float ratio = device_pixel_ratio();
    // As in Chrome, a size above 1/16 device px that would snap to 0 keeps
    // one device px, so a thin line does not go away.
    constexpr float smallest_kept = 1.0F / 16.0F;
    const auto snap_size = [ratio](float start, float size) noexcept {
        const float snapped_size =
            nearest_pixels((start + size) * ratio) - nearest_pixels(start * ratio);
        return (snapped_size == 0.0F && size * ratio > smallest_kept ? 1.0F : snapped_size) / ratio;
    };
    LayoutBox out = snapped_place(box);
    out.width = snap_size(box.x, box.width);
    out.height = snap_size(box.y, box.height);
    return out;
}

bool Context::on_device_pixels(const Quad& quad) const noexcept {
    const float ratio = device_pixel_ratio();
    const auto whole = [ratio](float value) noexcept {
        const float pixels = value * ratio;
        return nearest_pixels(pixels) == pixels;
    };
    return whole(quad.left) && whole(quad.top) && whole(quad.right) && whole(quad.bottom);
}

void Context::transform_corners(rkui_material material,
                                std::span<rkui_vertex, vertices_per_quad> corners) const noexcept {
    if (transform_.is_identity()) {
        return;
    }
    Affine transform = transform_;
    if (material == RKUI_MATERIAL_GLYPH_COVERAGE) {
        // Coverage glyphs stay on whole device px.
        const auto ratio = static_cast<double>(device_pixel_ratio());
        transform.e =
            static_cast<double>(nearest_pixels(static_cast<float>(transform.e * ratio))) / ratio;
        transform.f =
            static_cast<double>(nearest_pixels(static_cast<float>(transform.f * ratio))) / ratio;
    }
    for (rkui_vertex& corner : corners) {
        const auto x_position = static_cast<double>(corner.x);
        const auto y_position = static_cast<double>(corner.y);
        corner.x = static_cast<float>(transform.x_of(x_position, y_position));
        corner.y = static_cast<float>(transform.y_of(x_position, y_position));
    }
}

Color Context::faded(Color color) const noexcept {
    color.alpha = faded_alpha(color.alpha, opacity_);
    return color;
}

// The padding box has the radii of the border box less the borders (CSS
// Backgrounds 3, section 5.3). Round corners or a turn need the shape clip;
// the scissor holds it.
void Context::set_shape_clip(const LayoutBox& box, const Style& style) noexcept {
    const std::array<float, radius_count> radii = padding_radii(box, style);
    const bool round =
        std::ranges::any_of(radii, [](float radius) noexcept { return radius > 0.0F; });
    // A scissor has hard edges on whole px, so the clip of a box whose
    // edges can be at part px after its transform needs the shape clip too.
    if (round || !moves_whole_pixels()) {
        const std::expected<Affine, NoInverse> back = inverse(transform_);
        const Affine to_shape = back ? *back : Affine{};
        shape_clip_ = rkui_command_clip{};
        shape_clip_.kind = RKUI_CLIP_ROUNDED_RECT;
        shape_clip_.shape.rect = rkui_rect{
            .x = box.x + box.border.left,
            .y = box.y + box.border.top,
            .width = back ? box.width - box.border.left - box.border.right : 0.0F,
            .height = back ? box.height - box.border.top - box.border.bottom : 0.0F,
        };
        std::ranges::copy(radii, std::begin(shape_clip_.shape.radii));
        const std::array<double, 6> matrix = {
            to_shape.a, to_shape.b, to_shape.c, to_shape.d, to_shape.e, to_shape.f,
        };
        for (std::size_t index = 0; index < matrix.size(); ++index) {
            std::span(shape_clip_.to_shape)[index] = static_cast<float>(matrix.at(index));
        }
    }
}

void Context::clip_to(const LayoutBox& layout_box, const Style& style, bool clip_x,
                      bool clip_y) noexcept {
    // The clip has the snapped edges of the box, as its background has.
    const LayoutBox box = snapped(layout_box);
    const rkui_command_clip outer_shape = shape_clip_;
    if (clip_x && clip_y) {
        set_shape_clip(box, style);
    }
    // A side that does not clip is far out of any screen.
    constexpr float far = 1.0e9F;
    const float left = clip_x ? box.x + box.border.left : -far;
    const float top = clip_y ? box.y + box.border.top : -far;
    const float right = clip_x ? box.x + box.width - box.border.right : far;
    const float bottom = clip_y ? box.y + box.height - box.border.bottom : far;
    // The scissor is the bounding box of the clip after the transform.
    std::array<double, 4> x_values{};
    std::array<double, 4> y_values{};
    const std::array<std::pair<float, float>, 4> corners = {
        std::pair{left, top},
        std::pair{right, top},
        std::pair{right, bottom},
        std::pair{left, bottom},
    };
    for (std::size_t index = 0; index < corners.size(); ++index) {
        const auto x_position = static_cast<double>(corners.at(index).first);
        const auto y_position = static_cast<double>(corners.at(index).second);
        x_values.at(index) = transform_.x_of(x_position, y_position);
        y_values.at(index) = transform_.y_of(x_position, y_position);
    }
    auto new_left = static_cast<float>(*std::ranges::min_element(x_values));
    auto new_top = static_cast<float>(*std::ranges::min_element(y_values));
    auto new_right = static_cast<float>(*std::ranges::max_element(x_values));
    auto new_bottom = static_cast<float>(*std::ranges::max_element(y_values));
    float margin = 0.0F;
    if (clip_x && clip_y && !moves_whole_pixels()) {
        // The shape clip gives the soft edge, which can be out of the
        // bounding box by a part of a px: the scissor keeps one device px
        // more on each side for it.
        margin = 1.0F / device_pixel_ratio();
        new_left -= margin;
        new_top -= margin;
        new_right += margin;
        new_bottom += margin;
    }
    // Each command has only the nearest shape clip.
    bool replaced = clip_x && clip_y && !same_shape(outer_shape, shape_clip_);
    rkui_rect outer = clip_;
    if (clipped_ && replaced && outer_shape.kind != RKUI_CLIP_NONE && new_left <= outer.x &&
        new_top <= outer.y && new_right >= outer.x + outer.width &&
        new_bottom >= outer.y + outer.height) {
        // The outer shape clip is inside this one, so it cuts more: it stays.
        shape_clip_ = outer_shape;
        replaced = false;
    } else if (clipped_ && replaced) {
        // This clip takes the place of the outer shape clip, which then
        // limits the quads only with its scissor: the scissor gives up the
        // margin of the outer soft edge, else the quads would paint over
        // that edge.
        outer.x += clip_margin_;
        outer.y += clip_margin_;
        outer.width = std::max(outer.width - (both_sides * clip_margin_), 0.0F);
        outer.height = std::max(outer.height - (both_sides * clip_margin_), 0.0F);
    }
    if (clipped_) {
        new_left = std::max(new_left, outer.x);
        new_top = std::max(new_top, outer.y);
        new_right = std::min(new_right, outer.x + outer.width);
        new_bottom = std::min(new_bottom, outer.y + outer.height);
    }
    // With no shape clip of its own, the outer shape clip and its margin
    // stay.
    if (replaced) {
        clip_margin_ = margin;
    }
    clipped_ = true;
    clip_ = rkui_rect{
        .x = new_left,
        .y = new_top,
        .width = std::max(new_right - new_left, 0.0F),
        .height = std::max(new_bottom - new_top, 0.0F),
    };
}

bool Context::same_clip(const rkui_draw_command& command) const noexcept {
    const rkui_command_clip& shape = clips_[static_cast<std::size_t>(&command - commands_.data())];
    if (shape.kind != shape_clip_.kind ||
        (shape.kind != RKUI_CLIP_NONE && !same_shape(shape, shape_clip_))) {
        return false;
    }
    return command.use_scissor == (clipped_ ? 1U : 0U) &&
           (!clipped_ ||
            (command.scissor.x == clip_.x && command.scissor.y == clip_.y &&
             command.scissor.width == clip_.width && command.scissor.height == clip_.height));
}

std::expected<void, Error> Context::start_command(rkui_material material, std::uint64_t texture,
                                                  const rkui_material_data* data) noexcept {
    const auto index_count =
        static_cast<std::uint32_t>(host_.index_size == 2 ? indices16_.size() : indices32_.size());
    const std::expected<void, Error> added = commands_.push_back(rkui_draw_command{
        .material = material,
        .use_scissor = clipped_ ? 1U : 0U,
        .texture = texture,
        .scissor =
            clipped_ ? clip_ : rkui_rect{.x = 0.0F, .y = 0.0F, .width = 0.0F, .height = 0.0F},
        .index_offset = index_count,
        .index_count = 0,
        .vertex_offset = static_cast<std::uint32_t>(vertices_.size()),
    });
    if (!added) {
        return added;
    }
    if (const std::expected<void, Error> pushed =
            material_data_.push_back(data != nullptr ? *data : rkui_material_data{});
        !pushed) {
        return pushed;
    }
    return clips_.push_back(shape_clip_);
}

std::expected<void, Error> Context::add_quad(rkui_material material, std::uint64_t texture,
                                             const Quad& quad, Color color,
                                             const rkui_material_data* data) noexcept {
    // With 16-bit indices, a command can use at most 65536 vertices. A new
    // command starts at a vertex offset when the current one is full.
    const auto vertex_count = static_cast<std::uint32_t>(vertices_.size());
    if (data != nullptr || commands_.empty() || commands_.size() == command_barrier_ ||
        commands_[commands_.size() - 1].material != material ||
        commands_[commands_.size() - 1].texture != texture ||
        !same_clip(commands_[commands_.size() - 1]) ||
        (host_.index_size == 2 &&
         vertex_count + vertices_per_quad - commands_[commands_.size() - 1].vertex_offset >
             max_vertices_16_bit)) {
        if (const std::expected<void, Error> started = start_command(material, texture, data);
            !started) {
            return started;
        }
    }
    rkui_draw_command& command = commands_[commands_.size() - 1];
    color = faded(color);
    // When a side of the quad is not on whole device px after the
    // transform, the soft edge of the shape goes out of the quad, so the
    // quad of a material with a shape gets 1 px more on each side.
    const Quad area = data != nullptr && (!moves_whole_pixels() || !on_device_pixels(quad))
                          ? widened(quad)
                          : quad;
    // The vertices are written in their place. A copy of them reads each
    // color, just written as four bytes, as one value, and processors wait
    // for that: it made a long list up to 20% slower.
    const std::expected<std::span<rkui_vertex>, Error> added = vertices_.add(vertices_per_quad);
    if (!added) {
        return std::unexpected(added.error());
    }
    const auto corners = added->first<vertices_per_quad>();
    const auto write_vertex = [&color](rkui_vertex& vertex, float x_position, float y_position,
                                       float u_coordinate, float v_coordinate) noexcept {
        vertex.x = x_position;
        vertex.y = y_position;
        vertex.u = u_coordinate;
        vertex.v = v_coordinate;
        vertex.color[0] = color.red;
        vertex.color[1] = color.green;
        vertex.color[2] = color.blue;
        vertex.color[3] = color.alpha;
    };
    write_vertex(corners[0], area.left, area.top, area.u0, area.v0);
    write_vertex(corners[1], area.right, area.top, area.u1, area.v0);
    write_vertex(corners[2], area.right, area.bottom, area.u1, area.v1);
    write_vertex(corners[3], area.left, area.bottom, area.u0, area.v1);
    // The transform moves the positions only: u and v stay in local space.
    transform_corners(material, corners);
    if (open_groups_ > 0) {
        if (const std::expected<void, Error> part = add_group_part(corners, material, data);
            !part) {
            return part;
        }
    }
    if (const std::expected<void, Error> triangles =
            add_triangles(vertex_count - command.vertex_offset);
        !triangles) {
        return triangles;
    }
    command.index_count += static_cast<std::uint32_t>(indices_per_quad);
    return {};
}

std::expected<void, Error> Context::add_triangles(std::uint32_t first) noexcept {
    // The corners of the two triangles.
    static constexpr std::array<std::uint32_t, indices_per_quad> triangles = {0, 1, 2, 0, 2, 3};
    const auto add_to =
        [first]<class Index>(Array<Index>& indices) noexcept -> std::expected<void, Error> {
        const std::expected<std::span<Index>, Error> added = indices.add(triangles.size());
        if (!added) {
            return std::unexpected(added.error());
        }
        const auto places = added->template first<indices_per_quad>();
        for (std::size_t index = 0; index < places.size(); ++index) {
            places[index] = static_cast<Index>(first + triangles.at(index));
        }
        return {};
    };
    return host_.index_size == 2 ? add_to(indices16_) : add_to(indices32_);
}

bool Context::join_first_command(const OpenGroup& group) noexcept {
    if (draw_groups_.size() != group.first_group) {
        return false;
    }
    command_barrier_ = group.outer_barrier;
    // No command before it, or one that belongs to another group.
    if (group.first_command <= command_barrier_) {
        return false;
    }
    rkui_draw_command& previous = commands_[group.first_command - 1];
    const rkui_draw_command moved = commands_[group.first_command];
    const std::uint32_t shift = moved.vertex_offset - previous.vertex_offset;
    const auto vertex_count =
        static_cast<std::uint32_t>(moved.index_count / indices_per_quad * vertices_per_quad);
    // Only the quads of these materials share a command (see add_quad()).
    const bool shares = moved.material == RKUI_MATERIAL_SOLID ||
                        moved.material == RKUI_MATERIAL_GLYPH ||
                        moved.material == RKUI_MATERIAL_GLYPH_COVERAGE;
    if (!shares ||
        !can_share(previous, clips_[group.first_command - 1], moved, clips_[group.first_command]) ||
        (host_.index_size == 2 && shift + vertex_count > max_vertices_16_bit)) {
        return false;
    }
    for (std::uint32_t index = moved.index_offset; index < moved.index_offset + moved.index_count;
         ++index) {
        if (host_.index_size == 2) {
            indices16_[index] = static_cast<std::uint16_t>(indices16_[index] + shift);
        } else {
            indices32_[index] += shift;
        }
    }
    previous.index_count += moved.index_count;
    // An array that gets smaller does not fail.
    const std::size_t next = group.first_command + std::size_t{1};
    return commands_.replace(group.first_command, next, {}) &&
           material_data_.replace(group.first_command, next, {}) &&
           clips_.replace(group.first_command, next, {});
}

Context::DocumentSlot* Context::find_slot(std::uint64_t handle) noexcept {
    const std::uint64_t index_plus_one = handle & handle_index_mask;
    if (((handle >> handle_tag_shift) & handle_tag_mask) != context_tag(this) ||
        index_plus_one == 0 || index_plus_one > documents_.size()) {
        return nullptr;
    }
    DocumentSlot& slot = documents_[static_cast<std::size_t>(index_plus_one - 1)];
    if (slot.document == nullptr ||
        slot.generation != static_cast<std::uint32_t>(handle >> handle_generation_shift)) {
        return nullptr;
    }
    return &slot;
}

} // namespace rakit::ui
