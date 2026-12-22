#include "draw_list_text.hpp"

#include "golden.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>

namespace rakit::test {
namespace {

std::string material_name(rkui_material material) {
    if (material == RKUI_MATERIAL_SOLID) {
        return "solid";
    }
    if (material == RKUI_MATERIAL_GLYPH) {
        return "glyph";
    }
    if (material == RKUI_MATERIAL_GLYPH_COVERAGE) {
        return "glyph_coverage";
    }
    if (material == RKUI_MATERIAL_TEXTURED) {
        return "textured";
    }
    if (material == RKUI_MATERIAL_ROUNDED_BOX) {
        return "rounded_box";
    }
    if (material == RKUI_MATERIAL_SHADOW) {
        return "shadow";
    }
    if (material == RKUI_MATERIAL_GRADIENT) {
        return "gradient";
    }
    if (material == RKUI_MATERIAL_NINE_SLICE) {
        return "nine_slice";
    }
    if (material == RKUI_MATERIAL_GROUP) {
        return "group";
    }
    return "material(" + std::to_string(material) + ")";
}

// %g gives the shortest form, so that 100.0 shows as 100.
std::string number(float value) {
    std::array<char, 32> text{};
    std::snprintf(text.data(), text.size(), "%g", static_cast<double>(value));
    return text.data();
}

std::string numbers(std::span<const float> values) {
    std::string out;
    for (const float value : values) {
        out += (out.empty() ? "" : " ") + number(value);
    }
    return out;
}

std::string color_text(std::span<const std::uint8_t, 4> color) {
    using std::to_string;
    return to_string(color[0]) + " " + to_string(color[1]) + " " + to_string(color[2]) + " " +
           to_string(color[3]);
}

std::string rounded_rect_text(const char* name, const rkui_rounded_rect& rect) {
    return std::string("     ") + name + " " + number(rect.rect.x) + " " + number(rect.rect.y) +
           " " + number(rect.rect.width) + " " + number(rect.rect.height) + " radii " +
           numbers(rect.radii) + "\n";
}

bool is_zero(const rkui_rounded_rect& rect) {
    return rect.rect.x == 0.0F && rect.rect.y == 0.0F && rect.rect.width == 0.0F &&
           rect.rect.height == 0.0F &&
           std::ranges::all_of(rect.radii, [](float value) { return value == 0.0F; });
}

// True when all fields of the material data are zero.
bool is_zero(const rkui_material_data& data) {
    const auto zero = [](float value) { return value == 0.0F; };
    const auto zero_color = [](const auto& color) {
        return std::ranges::all_of(color, [](std::uint8_t value) { return value == 0; });
    };
    return is_zero(data.shape) && is_zero(data.clip) &&
           std::ranges::all_of(data.border_widths, zero) &&
           std::ranges::all_of(data.border_colors, zero_color) && data.blur == 0.0F &&
           data.flags == 0 && std::ranges::all_of(data.geometry, zero) &&
           std::ranges::all_of(data.slice, zero) && std::ranges::all_of(data.slice_widths, zero) &&
           data.first_stop == 0 && data.stop_count == 0;
}

// The fields of the material data that the material of the command uses.
// For a material that uses none, the data must be zero.
std::string material_data_text(const rkui_draw_list& draw_list, const rkui_draw_command& command,
                               const rkui_material_data& data) {
    using std::to_string;
    std::string out;
    switch (command.material) {
    case RKUI_MATERIAL_ROUNDED_BOX:
        out += rounded_rect_text("shape", data.shape);
        out += "     border " + numbers(data.border_widths) + " colors ";
        for (const auto& color : data.border_colors) {
            out += (out.back() == ' ' ? "" : ", ") + color_text(color);
        }
        out += '\n';
        return out;
    case RKUI_MATERIAL_SHADOW:
        out += rounded_rect_text("shape", data.shape);
        out += rounded_rect_text("clip", data.clip);
        out += "     blur " + number(data.blur) + " flags " + to_string(data.flags) + "\n";
        return out;
    case RKUI_MATERIAL_GRADIENT: {
        out += rounded_rect_text("shape", data.shape);
        out += "     flags " + to_string(data.flags) + " geometry " + numbers(data.geometry) +
               " stops";
        const std::span<const rkui_gradient_stop> stops(draw_list.gradient_stops,
                                                        draw_list.gradient_stop_count);
        for (std::uint32_t i = 0; i < data.stop_count; ++i) {
            const std::uint32_t index = data.first_stop + i;
            if (index >= stops.size()) {
                out += " (out of range)";
                break;
            }
            out += (i == 0 ? " " : ", ") + number(stops[index].offset) + " " +
                   color_text(stops[index].color);
        }
        out += '\n';
        return out;
    }
    case RKUI_MATERIAL_TEXTURED:
    case RKUI_MATERIAL_GROUP:
        out += rounded_rect_text("shape", data.shape);
        out += "     flags " + to_string(data.flags) + " geometry " + numbers(data.geometry) + "\n";
        return out;
    case RKUI_MATERIAL_NINE_SLICE:
        out += rounded_rect_text("shape", data.shape);
        out += "     slice " + numbers(data.slice) + " widths " + numbers(data.slice_widths) + "\n";
        return out;
    default:
        if (!is_zero(data)) {
            out += "     material data is not zero\n";
        }
        return out;
    }
}

std::uint32_t index_at(const rkui_draw_list& draw_list, std::uint32_t position) {
    if (draw_list.index_size == 2) {
        return static_cast<const std::uint16_t*>(draw_list.indices)[position];
    }
    return static_cast<const std::uint32_t*>(draw_list.indices)[position];
}

} // namespace

std::string draw_list_text(const rkui_draw_list& draw_list) {
    using std::to_string;
    std::string out = "changed " + to_string(draw_list.changed) + "\n";
    out += "vertices " + to_string(draw_list.vertex_count) + "\n";
    for (std::uint32_t i = 0; i < draw_list.vertex_count; ++i) {
        const rkui_vertex& vertex = draw_list.vertices[i];
        out += "  " + to_string(i) + ": xy " + number(vertex.x) + " " + number(vertex.y) + " uv " +
               number(vertex.u) + " " + number(vertex.v) + " rgba " + to_string(vertex.color[0]) +
               " " + to_string(vertex.color[1]) + " " + to_string(vertex.color[2]) + " " +
               to_string(vertex.color[3]) + "\n";
    }
    out += "indices " + to_string(draw_list.index_count) + " (" +
           to_string(draw_list.index_size * 8) + "-bit)\n";
    for (std::uint32_t i = 0; i < draw_list.index_count; i += 3) {
        out += "  " + to_string(index_at(draw_list, i)) + " " +
               to_string(index_at(draw_list, i + 1)) + " " + to_string(index_at(draw_list, i + 2)) +
               "\n";
    }
    out += "commands " + to_string(draw_list.command_count) + "\n";
    for (std::uint32_t i = 0; i < draw_list.command_count; ++i) {
        const rkui_draw_command& command = draw_list.commands[i];
        out += "  " + to_string(i) + ": " + material_name(command.material) + " texture " +
               to_string(command.texture) + " indices " + to_string(command.index_offset) + "+" +
               to_string(command.index_count) + " vertex_offset " +
               to_string(command.vertex_offset);
        if (command.use_scissor != 0) {
            out += " scissor " + number(command.scissor.x) + " " + number(command.scissor.y) + " " +
                   number(command.scissor.width) + " " + number(command.scissor.height);
        } else {
            out += " no scissor";
        }
        out += '\n';
        if (draw_list.material_data == nullptr) {
            out += "     no material data\n";
        } else {
            out += material_data_text(draw_list, command, draw_list.material_data[i]);
        }
    }
    // Only a draw list with groups has this part.
    for (std::uint32_t i = 0; i < draw_list.group_count; ++i) {
        const rkui_draw_group& group = draw_list.groups[i];
        out += (i == 0 ? "groups " + to_string(draw_list.group_count) + "\n" : "") + "  " +
               to_string(i) + ": command " + to_string(group.command) + " content " +
               to_string(group.command_count) + " bounds " + number(group.bounds.x) + " " +
               number(group.bounds.y) + " " + number(group.bounds.width) + " " +
               number(group.bounds.height) + "\n";
    }
    return out;
}

bool matches_golden(std::string_view name, const std::string& actual) {
    return matches_golden(RAKIT_UI_GOLDEN_DIR, name, actual);
}

} // namespace rakit::test
