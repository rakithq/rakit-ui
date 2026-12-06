#include "core/context.hpp"

#include "core/array.hpp"
#include "core/cascade.hpp"
#include "core/css_parser.hpp"
#include "core/diagnostics.hpp"
#include "core/document.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/html_parser.hpp"
#include "core/layout.hpp"
#include "core/source_cursor.hpp"
#include "core/style.hpp"
#include "core/text_writer.hpp"
#include "core/user_agent_sheet.hpp"
#include "rakit_ui.h"
#include "text/font.hpp"

#include <algorithm>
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

std::uint64_t make_element_handle(std::size_t slot, std::uint32_t generation, std::uint16_t tag,
                                  NodeIndex node) noexcept {
    return (std::uint64_t{element_check(generation, tag)} << element_check_shift) |
           (std::uint64_t{slot} << element_slot_shift) | (std::uint64_t{node} + 1);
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
    for (const DocumentSlot& slot : documents_.span()) {
        if (slot.document != nullptr) {
            release_fonts(slot.document->font_faces());
            allocator_.destroy(slot.document, RKUI_MEMORY_TAG_DOCUMENT);
        }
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
    std::expected<void, Error> first_failure;
    for (std::size_t number = 0; number < sheets.inputs.size(); ++number) {
        const StyleSheetInput& input = sheets.inputs[number];
        const std::string_view folder = folder_of(sheets.diagnostics[number].path);
        for (const FontFaceRule& rule : input.sheet->font_faces()) {
            const std::expected<Font*, FaceFailure> font = load_face(rule, input, folder, path);
            if (!font && font.error() == FaceFailure::out_of_memory) {
                release_fonts(faces.span());
                return std::unexpected(Error::out_of_memory);
            }
            // Try the other faces too, so that one load reports each one
            // that has no font.
            if (!font) {
                if (first_failure) {
                    first_failure = std::unexpected(
                        font.error() == FaceFailure::no_file ? Error::file_read : Error::parse);
                }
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
    if (!first_failure) {
        release_fonts(faces.span());
        return std::unexpected(first_failure.error());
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

std::expected<std::uint64_t, Error> Context::load_document(std::string_view path) noexcept {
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
    FileDiagnostics file_diagnostics{.context = this, .path = path};
    const DiagnosticSink html_diagnostics(&FileDiagnostics::report, &file_diagnostics);
    std::expected<Dom, Error> dom =
        parse_html(std::string_view(static_cast<const char*>(file->data), file->size), allocator_,
                   html_diagnostics);
    // The tree has its own copy of all text, so the file can go back now.
    host_.files.release(host_.files.user_data, file->data, file->size);
    if (!dom) {
        return std::unexpected(dom.error());
    }

    LoadedSheets sheets{
        .list = StyleSheetList(allocator_),
        .paths = Array<char>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
        .diagnostics = Array<FileDiagnostics>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
        .inputs = Array<StyleSheetInput>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
    };
    if (const std::expected<void, Error> loaded =
            load_style_sheets(*dom, path, html_diagnostics, sheets);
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
    const std::expected<Document*, Error> document =
        Document::create(std::move(*dom), std::move(sheets.list), inputs.span(), faces->span(),
                         viewport_, allocator_, html_diagnostics);
    if (!document) {
        release_fonts(faces->span());
        return std::unexpected(document.error());
    }
    (*document)->set_font_faces(std::move(*faces));
    // Get the memory for the draw order first, so that no step after the
    // slot can fail.
    if (const std::expected<void, Error> reserved = draw_order_.reserve_one_more(); !reserved) {
        release_fonts((*document)->font_faces());
        allocator_.destroy(*document, RKUI_MEMORY_TAG_DOCUMENT);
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
        release_fonts((*document)->font_faces());
        allocator_.destroy(*document, RKUI_MEMORY_TAG_DOCUMENT);
        return std::unexpected(Error::out_of_memory);
    }
    if (index == documents_.size()) {
        const std::expected<void, Error> added = documents_.push_back(
            DocumentSlot{.document = nullptr, .generation = 1, .retired = false});
        if (!added) {
            release_fonts((*document)->font_faces());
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
    release_fonts(slot->document->font_faces());
    allocator_.destroy(slot->document, RKUI_MEMORY_TAG_DOCUMENT);
    slot->document = nullptr;
    ++slot->generation;
    // The next generation would give the same element check values as the
    // first ones of this slot.
    slot->retired = (slot->generation & element_generation_mask) == 0;
    const auto index = static_cast<std::uint32_t>(slot - documents_.data());
    draw_order_.erase_first(index);
    dirty_ = true;
    return {};
}

std::expected<std::uint64_t, Error>
Context::find_element_by_id(std::uint64_t document, std::string_view element_id) noexcept {
    const DocumentSlot* slot = find_slot(document);
    if (slot == nullptr) {
        return std::unexpected(Error::invalid_handle);
    }
    // An empty id is not an id, so no element has it, as in a browser.
    if (element_id.empty()) {
        return 0;
    }
    const Dom& dom = slot->document->dom();
    const std::span<const Node> nodes = dom.nodes();
    for (NodeIndex index = 0; index < nodes.size(); ++index) {
        if (nodes[index].kind != NodeKind::element) {
            continue;
        }
        if (const Attribute* attribute = dom.find_attribute(nodes[index], "id");
            attribute != nullptr && attribute->value == element_id) {
            return make_element_handle(static_cast<std::size_t>(slot - documents_.data()),
                                       slot->generation, context_tag(this), index);
        }
    }
    return 0;
}

std::expected<Context::ElementRef, Error>
Context::find_element(std::uint64_t handle) const noexcept {
    const std::uint64_t slot_index = (handle >> element_slot_shift) & element_slot_mask;
    const std::uint64_t node_plus_one = handle & element_node_mask;
    if (node_plus_one == 0 || slot_index >= documents_.size()) {
        return std::unexpected(Error::invalid_handle);
    }
    const DocumentSlot& slot = documents_[slot_index];
    if (slot.document == nullptr ||
        (handle >> element_check_shift) != element_check(slot.generation, context_tag(this))) {
        return std::unexpected(Error::invalid_handle);
    }
    const auto node = static_cast<NodeIndex>(node_plus_one - 1);
    const Document& document = *slot.document;
    if (node >= document.dom().nodes().size() ||
        document.dom().nodes()[node].kind != NodeKind::element) {
        return std::unexpected(Error::invalid_handle);
    }
    return ElementRef{.document = &document, .node = node};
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
    const bool flex_item = found->document->is_flex_item(found->node);
    // Measure first, so that a buffer that is too small gets no part of the
    // value.
    TextWriter measure(nullptr, 0);
    if (const std::expected<void, Error> written =
            computed.write_property(found->node, name, measure, box, flex_item);
        !written) {
        return std::unexpected(written.error());
    }
    if (measure.length() <= capacity) {
        TextWriter writer(buffer, capacity);
        if (const std::expected<void, Error> written =
                computed.write_property(found->node, name, writer, box, flex_item);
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

void Context::set_viewport(const Viewport& viewport) noexcept {
    if (viewport.width == viewport_.width && viewport.height == viewport_.height &&
        viewport.pixel_ratio == viewport_.pixel_ratio) {
        return;
    }
    viewport_ = viewport;
    viewport_changed_ = true;
    dirty_ = true;
}

std::expected<void, Error> Context::update(float delta_time) noexcept {
    // Transitions use the frame time in a later version.
    (void)delta_time;
    if (!dirty_) {
        return {};
    }
    if (viewport_changed_) {
        // Lengths in vw and vh depend on the viewport. When the host has no
        // memory, the next update computes all styles again.
        for (const std::uint32_t index : draw_order_.span()) {
            if (const std::expected<void, Error> restyled =
                    documents_[index].document->restyle(viewport_);
                !restyled) {
                return restyled;
            }
        }
        viewport_changed_ = false;
    }
    for (const std::uint32_t index : draw_order_.span()) {
        Document& document = *documents_[index].document;
        if (document.needs_layout()) {
            document.layout(viewport_);
        }
    }
    const bool had_draw_list = !commands_.empty();
    if (const std::expected<void, Error> built = build_draw_list(); !built) {
        // Give an empty draw list, never a part of one. The next update
        // tries again, because the context is still dirty.
        clear_draw_list();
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

void Context::clear_draw_list() noexcept {
    vertices_.clear();
    indices16_.clear();
    indices32_.clear();
    commands_.clear();
}

std::expected<void, Error> Context::build_draw_list() noexcept {
    clear_draw_list();
    for (const std::uint32_t index : draw_order_.span()) {
        const Document& document = *documents_[index].document;
        const std::span<const LayoutBox> boxes = document.boxes();
        const std::span<const Style> styles = document.styles();
        for (std::size_t node = 0; node < boxes.size(); ++node) {
            const LayoutBox& box = boxes[node];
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

std::expected<void, Error> Context::add_rectangle(const LayoutBox& box, Color color) noexcept {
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
