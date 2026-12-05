#include "core/context.hpp"

#include "core/diagnostics.hpp"
#include "core/document.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/html_parser.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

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

// Sends the diagnostics of a parser to the context, with the path of the
// file.
struct FileDiagnostics {
    const Context* context;
    std::string_view path;

    static void report(void* user_data, const Diagnostic& diagnostic) noexcept {
        const auto* self = static_cast<const FileDiagnostics*>(user_data);
        self->context->report(self->path, diagnostic);
    }
};

} // namespace

std::expected<Context*, Error> Context::create(const HostAllocator& allocator,
                                               const HostInterfaces& host) noexcept {
    return allocator.create<Context>(RKUI_MEMORY_TAG_CONTEXT, allocator, host);
}

void Context::destroy(Context* context) noexcept {
    context->allocator_.destroy(context, RKUI_MEMORY_TAG_CONTEXT);
}

Context::~Context() {
    for (const DocumentSlot& slot : documents_.span()) {
        if (slot.document != nullptr) {
            allocator_.destroy(slot.document, RKUI_MEMORY_TAG_DOCUMENT);
        }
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

std::expected<Context::FileData, Error> Context::read_file(std::string_view path) const noexcept {
    // Line and column 0: the diagnostic is about the full file.
    constexpr SourcePosition full_file{.line = 0, .column = 0};
    if (host_.files.load == nullptr) {
        report(path, Diagnostic{
                         .severity = Severity::error,
                         .position = full_file,
                         .message = "the context has no file interface",
                     });
        return std::unexpected(Error::file_read);
    }
    const void* data = nullptr;
    std::size_t size = 0;
    if (host_.files.load(host_.files.user_data, path.data(), path.size(), &data, &size) !=
            RKUI_OK ||
        (data == nullptr && size != 0)) {
        report(path, Diagnostic{
                         .severity = Severity::error,
                         .position = full_file,
                         .message = "the file interface could not give the file",
                     });
        return std::unexpected(Error::file_read);
    }
    return FileData{.data = data, .size = size};
}

std::expected<std::uint64_t, Error> Context::load_document(std::string_view path) noexcept {
    const std::expected<FileData, Error> file = read_file(path);
    if (!file) {
        return std::unexpected(file.error());
    }
    FileDiagnostics file_diagnostics{.context = this, .path = path};
    std::expected<Dom, Error> dom =
        parse_html(std::string_view(static_cast<const char*>(file->data), file->size), allocator_,
                   DiagnosticSink(&FileDiagnostics::report, &file_diagnostics));
    // The tree has its own copy of all text, so the file can go back now.
    host_.files.release(host_.files.user_data, file->data, file->size);
    if (!dom) {
        return std::unexpected(dom.error());
    }

    const std::expected<Document*, Error> document = Document::create(
        std::move(*dom), allocator_, DiagnosticSink(&FileDiagnostics::report, &file_diagnostics));
    if (!document) {
        return std::unexpected(document.error());
    }
    // Get the memory for the draw order first, so that no step after the
    // slot can fail.
    if (const std::expected<void, Error> reserved = draw_order_.reserve_one_more(); !reserved) {
        allocator_.destroy(*document, RKUI_MEMORY_TAG_DOCUMENT);
        return std::unexpected(reserved.error());
    }
    // Look for a free place only when there is one: each loaded document is
    // in the draw order.
    std::size_t index = draw_order_.size() < documents_.size() ? 0 : documents_.size();
    while (index < documents_.size() && documents_[index].document != nullptr) {
        ++index;
    }
    if (index == max_documents) {
        allocator_.destroy(*document, RKUI_MEMORY_TAG_DOCUMENT);
        return std::unexpected(Error::out_of_memory);
    }
    if (index == documents_.size()) {
        const std::expected<void, Error> added =
            documents_.push_back(DocumentSlot{.document = nullptr, .generation = 1});
        if (!added) {
            allocator_.destroy(*document, RKUI_MEMORY_TAG_DOCUMENT);
            return std::unexpected(added.error());
        }
    }
    DocumentSlot& slot = documents_[index];
    slot.document = *document;
    draw_order_.push_back_within_capacity(static_cast<std::uint32_t>(index));
    dirty_ = true;
    return make_handle(index, context_tag(this), slot.generation);
}

std::expected<void, Error> Context::unload_document(std::uint64_t handle) noexcept {
    DocumentSlot* slot = find_slot(handle);
    if (slot == nullptr) {
        return std::unexpected(Error::invalid_handle);
    }
    allocator_.destroy(slot->document, RKUI_MEMORY_TAG_DOCUMENT);
    slot->document = nullptr;
    ++slot->generation;
    const auto index = static_cast<std::uint32_t>(slot - documents_.data());
    draw_order_.erase_first(index);
    dirty_ = true;
    return {};
}

std::expected<void, Error> Context::update(float delta_time) noexcept {
    // Transitions use the frame time in a later version.
    (void)delta_time;
    if (!dirty_) {
        return {};
    }
    for (const std::uint32_t index : draw_order_.span()) {
        documents_[index].document->layout();
    }
    const bool had_draw_list = !commands_.empty();
    if (const std::expected<void, Error> built = build_draw_list(); !built) {
        // Give an empty draw list, never a part of one. The next update
        // tries again, because the context is still dirty.
        vertices_.clear();
        indices16_.clear();
        indices32_.clear();
        commands_.clear();
        draw_list_changed_ = draw_list_changed_ || had_draw_list;
        return built;
    }
    dirty_ = false;
    draw_list_changed_ = true;
    return {};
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
}

std::expected<void, Error> Context::build_draw_list() noexcept {
    vertices_.clear();
    indices16_.clear();
    indices32_.clear();
    commands_.clear();
    for (const std::uint32_t index : draw_order_.span()) {
        const Document& document = *documents_[index].document;
        const std::span<const Box> boxes = document.boxes();
        const std::span<const Style> styles = document.styles();
        for (std::size_t node = 0; node < boxes.size(); ++node) {
            const Box& box = boxes[node];
            const Color color = styles[node].background_color;
            if (!box.displayed || box.width <= 0.0F || box.height <= 0.0F || color.alpha == 0) {
                continue;
            }
            if (const std::expected<void, Error> added = add_rectangle(box, color); !added) {
                return added;
            }
        }
    }
    return {};
}

std::expected<void, Error> Context::add_rectangle(const Box& box, Color color) noexcept {
    constexpr std::uint32_t vertices_per_rectangle = 4;
    // With 16-bit indices, a command can use at most 65536 vertices. A new
    // command starts at a vertex offset when the current one is full.
    constexpr std::size_t max_vertices_16_bit = 65536;
    const auto vertex_count = static_cast<std::uint32_t>(vertices_.size());
    if (commands_.empty() ||
        (host_.index_size == 2 &&
         vertex_count + vertices_per_rectangle - commands_[commands_.size() - 1].vertex_offset >
             max_vertices_16_bit)) {
        const auto index_count = static_cast<std::uint32_t>(
            host_.index_size == 2 ? indices16_.size() : indices32_.size());
        const std::expected<void, Error> added = commands_.push_back(rkui_draw_command{
            .material = RKUI_MATERIAL_SOLID,
            .use_scissor = 0,
            .texture = 0,
            .scissor = rkui_rect{.x = 0.0F, .y = 0.0F, .width = 0.0F, .height = 0.0F},
            .index_offset = index_count,
            .index_count = 0,
            .vertex_offset = vertex_count,
        });
        if (!added) {
            return added;
        }
    }
    rkui_draw_command& command = commands_[commands_.size() - 1];
    const float right = box.x + box.width;
    const float bottom = box.y + box.height;
    // Solid rectangles do not read the texture coordinates, so they are 0.
    const auto make_vertex = [&color](float x_position, float y_position) noexcept {
        rkui_vertex vertex{};
        vertex.x = x_position;
        vertex.y = y_position;
        vertex.color[0] = color.red;
        vertex.color[1] = color.green;
        vertex.color[2] = color.blue;
        vertex.color[3] = color.alpha;
        return vertex;
    };
    const std::array<rkui_vertex, vertices_per_rectangle> corners = {
        make_vertex(box.x, box.y),
        make_vertex(right, box.y),
        make_vertex(right, bottom),
        make_vertex(box.x, bottom),
    };
    for (const rkui_vertex& corner : corners) {
        if (const std::expected<void, Error> added = vertices_.push_back(corner); !added) {
            return added;
        }
    }
    // Two triangles: top left, top right, bottom right, and top left, bottom
    // right, bottom left.
    const std::uint32_t first = vertex_count - command.vertex_offset;
    const std::array<std::uint32_t, 6> triangles = {
        first, first + 1, first + 2, first, first + 2, first + 3,
    };
    for (const std::uint32_t index : triangles) {
        const std::expected<void, Error> added =
            host_.index_size == 2 ? indices16_.push_back(static_cast<std::uint16_t>(index))
                                  : indices32_.push_back(index);
        if (!added) {
            return added;
        }
    }
    command.index_count += static_cast<std::uint32_t>(triangles.size());
    return {};
}

Context::DocumentSlot* Context::find_slot(std::uint64_t handle) noexcept {
    const std::uint64_t index_plus_one = handle & handle_index_mask;
    if (((handle >> handle_tag_shift) & handle_tag_mask) != context_tag(this) ||
        index_plus_one == 0 || index_plus_one > documents_.size()) {
        return nullptr;
    }
    DocumentSlot& slot = documents_[index_plus_one - 1];
    if (slot.document == nullptr ||
        slot.generation != static_cast<std::uint32_t>(handle >> handle_generation_shift)) {
        return nullptr;
    }
    return &slot;
}

} // namespace rakit::ui
