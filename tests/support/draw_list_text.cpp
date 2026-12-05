#include "draw_list_text.hpp"

#include "rakit_ui.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <ios>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>

namespace rakit::test {
namespace {

std::string material_name(rkui_material material) {
    if (material == RKUI_MATERIAL_SOLID) {
        return "solid";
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
    std::ostringstream out;
    out << "changed " << draw_list.changed << '\n';
    out << "vertices " << draw_list.vertex_count << '\n';
    for (std::uint32_t i = 0; i < draw_list.vertex_count; ++i) {
        const rkui_vertex& vertex = draw_list.vertices[i];
        out << "  " << i << ": xy " << number(vertex.x) << ' ' << number(vertex.y) << " uv "
            << number(vertex.u) << ' ' << number(vertex.v) << " rgba "
            << static_cast<int>(vertex.color[0]) << ' ' << static_cast<int>(vertex.color[1]) << ' '
            << static_cast<int>(vertex.color[2]) << ' ' << static_cast<int>(vertex.color[3])
            << '\n';
    }
    out << "indices " << draw_list.index_count << " (" << draw_list.index_size * 8 << "-bit)\n";
    for (std::uint32_t i = 0; i < draw_list.index_count; i += 3) {
        out << "  " << index_at(draw_list, i) << ' ' << index_at(draw_list, i + 1) << ' '
            << index_at(draw_list, i + 2) << '\n';
    }
    out << "commands " << draw_list.command_count << '\n';
    for (std::uint32_t i = 0; i < draw_list.command_count; ++i) {
        const rkui_draw_command& command = draw_list.commands[i];
        out << "  " << i << ": " << material_name(command.material) << " texture "
            << command.texture << " indices " << command.index_offset << '+' << command.index_count
            << " vertex_offset " << command.vertex_offset;
        if (command.use_scissor != 0) {
            out << " scissor " << number(command.scissor.x) << ' ' << number(command.scissor.y)
                << ' ' << number(command.scissor.width) << ' ' << number(command.scissor.height);
        } else {
            out << " no scissor";
        }
        out << '\n';
    }
    return out.str();
}

bool matches_golden(std::string_view name, const std::string& actual) {
    const std::string path = std::string(RAKIT_UI_GOLDEN_DIR) + "/" + std::string(name) + ".txt";
    std::ifstream file(path, std::ios::binary);
    const std::string expected((std::istreambuf_iterator<char>(file)),
                               std::istreambuf_iterator<char>());
    if (file && expected == actual) {
        return true;
    }
    const std::string actual_path = std::string(name) + ".actual.txt";
    std::ofstream(actual_path, std::ios::binary) << actual;
    std::fprintf(
        stderr,
        "golden file %s does not match (actual output in %s)\n--- expected\n%s--- actual\n%s",
        path.c_str(), actual_path.c_str(), expected.c_str(), actual.c_str());
    return false;
}

} // namespace rakit::test
