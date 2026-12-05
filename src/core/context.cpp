#include "core/context.hpp"

#include "core/diagnostics.hpp"
#include "core/document.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/html_parser.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

// A handle is the generation of its slot in the high 32 bits and the slot
// index plus one in the low 32 bits, so that zero is never a handle.
constexpr unsigned handle_generation_shift = 32;
constexpr std::uint64_t handle_index_mask = 0xFFFFFFFFU;

std::uint64_t make_handle(std::size_t index, std::uint32_t generation) noexcept {
    return (std::uint64_t{generation} << handle_generation_shift) | (std::uint64_t{index} + 1);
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
        .severity =
            diagnostic.severity == Severity::error ? RKUI_SEVERITY_ERROR : RKUI_SEVERITY_WARNING,
        .file = file.data(),
        .file_length = file.size(),
        .line = diagnostic.position.line,
        .column = diagnostic.position.column,
        .message = diagnostic.message.data(),
        .message_length = diagnostic.message.size(),
    };
    host_.diagnostics.report(host_.diagnostics.user_data, &out);
}

std::expected<std::string_view, Error> Context::read_file(std::string_view path, const void*& data,
                                                          std::size_t& size) const noexcept {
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
    data = nullptr;
    size = 0;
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
    return std::string_view(static_cast<const char*>(data), size);
}

std::expected<std::uint64_t, Error> Context::load_document(std::string_view path) noexcept {
    const void* data = nullptr;
    std::size_t size = 0;
    const std::expected<std::string_view, Error> source = read_file(path, data, size);
    if (!source) {
        return std::unexpected(source.error());
    }
    FileDiagnostics file_diagnostics{.context = this, .path = path};
    std::expected<Dom, Error> dom = parse_html(
        *source, allocator_, DiagnosticSink(&FileDiagnostics::report, &file_diagnostics));
    // The tree has its own copy of all text, so the file can go back now.
    host_.files.release(host_.files.user_data, data, size);
    if (!dom) {
        return std::unexpected(dom.error());
    }

    const std::expected<Document*, Error> document =
        allocator_.create<Document>(RKUI_MEMORY_TAG_DOCUMENT, std::move(*dom));
    if (!document) {
        return std::unexpected(document.error());
    }
    for (std::size_t index = 0; index < documents_.size(); ++index) {
        DocumentSlot& slot = documents_[index];
        if (slot.document == nullptr) {
            slot.document = *document;
            return make_handle(index, slot.generation);
        }
    }
    const std::expected<void, Error> added =
        documents_.push_back(DocumentSlot{.document = *document, .generation = 1});
    if (!added) {
        allocator_.destroy(*document, RKUI_MEMORY_TAG_DOCUMENT);
        return std::unexpected(added.error());
    }
    return make_handle(documents_.size() - 1, 1);
}

std::expected<void, Error> Context::unload_document(std::uint64_t handle) noexcept {
    DocumentSlot* slot = find_slot(handle);
    if (slot == nullptr) {
        return std::unexpected(Error::invalid_handle);
    }
    allocator_.destroy(slot->document, RKUI_MEMORY_TAG_DOCUMENT);
    slot->document = nullptr;
    ++slot->generation;
    return {};
}

Context::DocumentSlot* Context::find_slot(std::uint64_t handle) noexcept {
    const std::uint64_t index_plus_one = handle & handle_index_mask;
    if (index_plus_one == 0 || index_plus_one > documents_.size()) {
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
