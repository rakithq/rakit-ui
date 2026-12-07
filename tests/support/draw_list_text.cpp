#include "draw_list_text.hpp"

#include "rakit_ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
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
    return "material(" + std::to_string(material) + ")";
}

// %g gives the shortest form, so that 100.0 shows as 100.
std::string number(float value) {
    std::array<char, 32> text{};
    std::snprintf(text.data(), text.size(), "%g", static_cast<double>(value));
    return text.data();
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
    }
    return out;
}

bool matches_golden(std::string_view name, const std::string& actual) {
    // C file functions, not streams: GCC 14 gives a false null dereference
    // warning in the stream buffer code at -O3.
    const std::string path = std::string(RAKIT_UI_GOLDEN_DIR) + "/" + std::string(name) + ".txt";
    std::string expected;
    bool found = false;
    if (std::FILE* file = std::fopen(path.c_str(), "rb"); file != nullptr) {
        found = true;
        std::array<char, 4096> block{};
        std::size_t count = 0;
        while ((count = std::fread(block.data(), 1, block.size(), file)) > 0) {
            expected.append(block.data(), count);
        }
        std::fclose(file);
    }
    if (found && expected == actual) {
        return true;
    }
    const std::string actual_path = std::string(name) + ".actual.txt";
    if (std::FILE* file = std::fopen(actual_path.c_str(), "wb"); file != nullptr) {
        std::fwrite(actual.data(), 1, actual.size(), file);
        std::fclose(file);
    }
    std::fprintf(stderr,
                 "golden file %s does not match (actual output in %s)\n--- expected\n%s--- "
                 "actual\n%s",
                 path.c_str(), actual_path.c_str(), expected.c_str(), actual.c_str());
    return false;
}

} // namespace rakit::test
