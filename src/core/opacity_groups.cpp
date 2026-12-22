// The opacity groups of the draw list: an element with opacity below 1 and
// parts that overlap fades as one picture (docs/adr/0026-opacity-groups.md).

#include "core/context.hpp"
#include "core/diagnostics.hpp"
#include "core/error.hpp"
#include "core/pixels.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

namespace {

constexpr std::uint8_t opaque = 0xFF;

// The bytes of the picture of a group, as rkui_context_desc.group_memory_limit
// counts them. `width` and `height` are whole device px.
std::uint64_t picture_bytes(float width, float height) noexcept {
    constexpr std::uint64_t step = RKUI_GROUP_SIZE_STEP;
    constexpr std::uint64_t bytes_per_pixel = 4;
    const auto round_up = [](float size) noexcept {
        return (static_cast<std::uint64_t>(size) + step - 1) / step * step;
    };
    return round_up(width) * round_up(height) * bytes_per_pixel;
}

} // namespace

std::uint8_t Context::faded_alpha(std::uint8_t alpha, float opacity) noexcept {
    constexpr float half = 0.5F;
    return static_cast<std::uint8_t>((static_cast<float>(alpha) * opacity) + half);
}

void Context::GroupPart::include(const GroupPart& other) noexcept {
    left = std::min(left, other.left);
    top = std::min(top, other.top);
    right = std::max(right, other.right);
    bottom = std::max(bottom, other.bottom);
}

bool Context::fades_as_group(float opacity) const noexcept {
    return host_.group_memory_limit != 0 && opacity > 0.0F && opacity < 1.0F;
}

Context::OpenGroup Context::open_group(float opacity) noexcept {
    const OpenGroup group{
        .opacity = opacity * opacity_,
        .first_command = static_cast<std::uint32_t>(commands_.size()),
        .first_vertex = static_cast<std::uint32_t>(vertices_.size()),
        .first_part = static_cast<std::uint32_t>(group_parts_.size()),
        .first_group = static_cast<std::uint32_t>(draw_groups_.size()),
        .first_sequence = run_paint_sequence_,
        .outer_barrier = command_barrier_,
    };
    ++open_groups_;
    opacity_ = 1.0F;
    text_part_open_ = false;
    // The first quad of the content starts a command of its own.
    command_barrier_ = commands_.size();
    return group;
}

std::expected<void, Error> Context::close_group(const OpenGroup& group) noexcept {
    --open_groups_;
    text_part_open_ = false;
    if (vertices_.size() == group.first_vertex) {
        command_barrier_ = group.outer_barrier;
        return {};
    }
    // A group out of the viewport needs no picture.
    const PictureArea area = picture_area(group);
    if (area.width > 0.0F && area.height > 0.0F && parts_overlap(group)) {
        const std::uint64_t bytes = picture_bytes(area.width, area.height);
        // group_bytes_ is never more than the limit.
        if (bytes <= host_.group_memory_limit - group_bytes_) {
            group_bytes_ += bytes;
            return add_group(group, area);
        }
        group_over_limit_ = true;
        warn_group_limit();
    }
    fade_parts(group);
    if (!join_first_command(group)) {
        keep_faded_run(group);
    }
    return {};
}

std::expected<void, Error> Context::open_inline(std::size_t depth, float opacity) noexcept {
    // Deeper elements than the run keeps have no group: their end is not known.
    const bool has_group =
        !inline_groups_.empty() && inline_groups_[inline_groups_.size() - 1].depth == depth;
    if (has_group || opacity_ == 0.0F || !fades_as_group(opacity)) {
        opacity_ *= opacity;
        return {};
    }
    if (const std::expected<void, Error> reserved = inline_groups_.reserve_one_more(); !reserved) {
        return reserved;
    }
    inline_groups_.push_back_within_capacity(
        InlineGroup{.depth = depth, .group = open_group(opacity)});
    return {};
}

std::expected<void, Error> Context::close_inline(std::size_t depth) noexcept {
    if (inline_groups_.empty() || inline_groups_[inline_groups_.size() - 1].depth != depth) {
        return {};
    }
    const OpenGroup group = inline_groups_[inline_groups_.size() - 1].group;
    inline_groups_.truncate(inline_groups_.size() - 1);
    return close_group(group);
}

void Context::add_group_part(std::span<const rkui_vertex, vertices_per_quad> corners,
                             rkui_material material, const rkui_material_data* data) noexcept {
    GroupPart part{
        .left = corners[0].x,
        .top = corners[0].y,
        .right = corners[0].x,
        .bottom = corners[0].y,
        .overlaps = false,
    };
    for (const rkui_vertex& corner : corners) {
        part.left = std::min(part.left, corner.x);
        part.top = std::min(part.top, corner.y);
        part.right = std::max(part.right, corner.x);
        part.bottom = std::max(part.bottom, corner.y);
    }
    if (clipped_) {
        part.left = std::max(part.left, clip_.x);
        part.top = std::max(part.top, clip_.y);
        part.right = std::min(part.right, clip_.x + clip_.width);
        part.bottom = std::min(part.bottom, clip_.y + clip_.height);
    }
    if (part.left >= part.right || part.top >= part.bottom) {
        return;
    }
    if (material == RKUI_MATERIAL_ROUNDED_BOX && data != nullptr && corners[0].color[3] != 0) {
        // The border goes over the background of the same box.
        for (std::size_t side = 0; side < std::size(data->border_widths); ++side) {
            part.overlaps = part.overlaps || (std::span(data->border_widths)[side] > 0.0F &&
                                              std::span(data->border_colors)[side][3] != 0);
        }
    }
    // The glyphs of one text are one part: the boxes of two letters next to
    // each other overlap, but their shapes do not.
    const bool is_glyph =
        material == RKUI_MATERIAL_GLYPH || material == RKUI_MATERIAL_GLYPH_COVERAGE;
    if (is_glyph && text_part_open_) {
        group_parts_[group_parts_.size() - 1].include(part);
        return;
    }
    text_part_open_ = is_glyph;
    // add_quad() reserved the room.
    group_parts_.push_back_within_capacity(part);
}

bool Context::parts_overlap(const OpenGroup& group) const noexcept {
    // More parts than this are not compared: they get a group, which is
    // always correct.
    constexpr std::size_t max_compared_parts = 16;
    const std::span<const GroupPart> parts = group_parts_.span().subspan(group.first_part);
    if (parts.size() > max_compared_parts) {
        return true;
    }
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const GroupPart& part = parts[index];
        if (part.overlaps ||
            std::ranges::any_of(parts.subspan(index + 1), [&part](const GroupPart& other) noexcept {
                return part.left < other.right && other.left < part.right &&
                       part.top < other.bottom && other.top < part.bottom;
            })) {
            return true;
        }
    }
    return false;
}

Context::PictureArea Context::picture_area(const OpenGroup& group) const noexcept {
    const std::span<const GroupPart> parts = group_parts_.span().subspan(group.first_part);
    if (parts.empty()) {
        return {};
    }
    GroupPart all = parts[0];
    for (const GroupPart& part : parts) {
        all.include(part);
    }
    // Whole device px, in the viewport.
    const float ratio = device_pixel_ratio();
    const float left = floor_pixels(std::max(all.left, 0.0F) * ratio);
    const float top = floor_pixels(std::max(all.top, 0.0F) * ratio);
    const float right = -floor_pixels(-std::min(all.right, viewport_.width) * ratio);
    const float bottom = -floor_pixels(-std::min(all.bottom, viewport_.height) * ratio);
    return PictureArea{
        .left = left,
        .top = top,
        .width = std::max(right - left, 0.0F),
        .height = std::max(bottom - top, 0.0F),
    };
}

std::expected<void, Error> Context::add_group(const OpenGroup& group,
                                              const PictureArea& area) noexcept {
    const float ratio = device_pixel_ratio();
    const rkui_rect bounds{
        .x = area.left / ratio,
        .y = area.top / ratio,
        .width = area.width / ratio,
        .height = area.height / ratio,
    };
    rkui_material_data data{};
    data.shape.rect = bounds;
    data.geometry[0] = bounds.x;
    data.geometry[1] = bounds.y;
    data.geometry[2] = bounds.width;
    data.geometry[3] = bounds.height;
    // The command goes before its content, but its quad goes after the quads
    // of the content, so that no quad moves.
    const rkui_draw_command command{
        .material = RKUI_MATERIAL_GROUP,
        .use_scissor = 0,
        .texture = draw_groups_.size() + 1,
        .scissor = rkui_rect{.x = 0.0F, .y = 0.0F, .width = 0.0F, .height = 0.0F},
        .index_offset = static_cast<std::uint32_t>(host_.index_size == 2 ? indices16_.size()
                                                                         : indices32_.size()),
        .index_count = static_cast<std::uint32_t>(indices_per_quad),
        .vertex_offset = static_cast<std::uint32_t>(vertices_.size()),
    };
    const rkui_command_clip no_clip{};
    const auto content = static_cast<std::uint32_t>(commands_.size() - group.first_command);
    const std::array<std::expected<void, Error>, 6> added = {
        commands_.replace(group.first_command, group.first_command, std::span(&command, 1)),
        material_data_.replace(group.first_command, group.first_command, std::span(&data, 1)),
        clips_.replace(group.first_command, group.first_command, std::span(&no_clip, 1)),
        draw_groups_.reserve_one_more(),
        vertices_.reserve_more(vertices_per_quad),
        host_.index_size == 2 ? indices16_.reserve_more(indices_per_quad)
                              : indices32_.reserve_more(indices_per_quad),
    };
    for (const std::expected<void, Error>& result : added) {
        if (!result) {
            return result;
        }
    }
    const std::uint8_t alpha = faded_alpha(opaque, group.opacity);
    const float right = bounds.x + bounds.width;
    const float bottom = bounds.y + bounds.height;
    const auto add_corner = [this, alpha](float x_position, float y_position) noexcept {
        rkui_vertex corner{};
        corner.x = x_position;
        corner.y = y_position;
        corner.u = x_position;
        corner.v = y_position;
        std::ranges::fill(corner.color, opaque);
        corner.color[3] = alpha;
        vertices_.push_back_within_capacity(corner);
    };
    add_corner(bounds.x, bounds.y);
    add_corner(right, bounds.y);
    add_corner(right, bottom);
    add_corner(bounds.x, bottom);
    push_triangles(0);
    // The groups in this one moved with their commands.
    for (rkui_draw_group& inner : draw_groups_.span().subspan(group.first_group)) {
        ++inner.command;
    }
    draw_groups_.push_back_within_capacity(rkui_draw_group{
        .bounds = bounds,
        .command = group.first_command,
        .command_count = content,
    });
    // For the groups around it, the picture is one part.
    group_parts_.truncate(group.first_part + std::size_t{1});
    group_parts_[group.first_part] = GroupPart{
        .left = bounds.x,
        .top = bounds.y,
        .right = right,
        .bottom = bottom,
        .overlaps = false,
    };
    // The next quad does not go into the last command of the content.
    command_barrier_ = commands_.size();
    return {};
}

void Context::fade_parts(const OpenGroup& group) noexcept {
    for (std::size_t index = group.first_command; index < commands_.size(); ++index) {
        const rkui_draw_command& command = commands_[index];
        // Each quad adds 4 vertices and 6 indices, so the place of the
        // indices gives the place of the vertices.
        const std::size_t first = command.index_offset / indices_per_quad * vertices_per_quad;
        const std::size_t count = command.index_count / indices_per_quad * vertices_per_quad;
        for (rkui_vertex& vertex : vertices_.span().subspan(first, count)) {
            vertex.color[3] = faded_alpha(vertex.color[3], group.opacity);
        }
        for (auto& color : material_data_[index].border_colors) {
            color[3] = faded_alpha(color[3], group.opacity);
        }
        if (command.material == RKUI_MATERIAL_GROUP) {
            // Only the picture fades, not the content that makes it.
            index += draw_groups_[command.texture - 1].command_count;
        }
    }
}

void Context::keep_faded_run(const OpenGroup& group) noexcept {
    // patch_run() can fade the part of a run again only when the run is all
    // of the group, and no other group is around it.
    if (run_paint_sequence_ == group.first_sequence || last_run_paint_ >= run_paints_.size()) {
        return;
    }
    RunPaint& paint = run_paints_[last_run_paint_];
    if (open_groups_ != 0) {
        // The groups around this one do not know its opacity.
        paint.whole_commands = false;
        return;
    }
    if (run_paint_sequence_ != group.first_sequence + 1) {
        return;
    }
    if (paint.vertex_begin == group.first_vertex && paint.vertex_end == vertices_.size()) {
        paint.valid = paint.whole_commands;
        paint.group_opacity = group.opacity;
    }
}

void Context::warn_group_limit() noexcept {
    if (group_limit_reported_) {
        return;
    }
    group_limit_reported_ = true;
    report({}, Diagnostic{
                   .severity = Severity::warning,
                   .position = SourcePosition{.line = 0, .column = 0},
                   .message = "the opacity groups need more memory than group_memory_limit: "
                              "some elements fade part by part",
               });
}

} // namespace rakit::ui
