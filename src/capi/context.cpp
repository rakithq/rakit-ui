#include "rakit_ui.h"

#include "core/context.hpp"
#include "core/error.hpp"
#include "core/expression.hpp"
#include "core/host_allocator.hpp"
#include "core/layout.hpp"
#include "core/memory_meter.hpp"
#include "core/models.hpp"
#include "core/source_cursor.hpp"
#include "core/style.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <utility>

namespace {

using rakit::ui::Context;
using rakit::ui::Error;
using rakit::ui::HostAllocator;
using rakit::ui::HostInterfaces;
using rakit::ui::LayoutBox;
using rakit::ui::MemoryMeter;

// rkui_context is an opaque name for the core Context.
rkui_context* to_handle(Context* context) noexcept {
    return reinterpret_cast<rkui_context*>(context);
}

Context* from_handle(rkui_context* context) noexcept {
    return reinterpret_cast<Context*>(context);
}

// The result code of the C API for an error of the core. The switch has no
// default, so that the compiler warns when an Error value has no case.
rkui_result to_result(Error error) noexcept {
    switch (error) {
    case Error::invalid_argument:
        return RKUI_ERROR_INVALID_ARGUMENT;
    case Error::invalid_struct_size:
        return RKUI_ERROR_INVALID_STRUCT_SIZE;
    case Error::version_mismatch:
        return RKUI_ERROR_VERSION_MISMATCH;
    case Error::out_of_memory:
        return RKUI_ERROR_OUT_OF_MEMORY;
    case Error::parse:
        return RKUI_ERROR_PARSE;
    case Error::invalid_handle:
        return RKUI_ERROR_INVALID_HANDLE;
    case Error::file_read:
        return RKUI_ERROR_FILE_READ;
    case Error::busy:
        return RKUI_ERROR_BUSY;
    }
    std::unreachable();
}

// A host built with header version `host_version` can use this library when
// the major versions are equal and, before 1.0, the minor versions are equal
// too (docs/c-api-rules.md, rule 8).
bool is_compatible_version(std::uint32_t host_version) noexcept {
    static_assert(RKUI_VERSION_MAJOR == 0, "add the rule for version 1.0 and later");
    return RKUI_VERSION_GET_MAJOR(host_version) == RKUI_VERSION_MAJOR &&
           RKUI_VERSION_GET_MINOR(host_version) == RKUI_VERSION_MINOR;
}

// The size of rkui_context_desc in the first version, which had only the
// allocator. The library accepts each size from this one to
// sizeof(rkui_context_desc).
constexpr std::size_t context_desc_first_size = offsetof(rkui_context_desc, files);

// The size of rkui_draw_list in the first version, which had no material
// data.
constexpr std::size_t draw_list_first_size = offsetof(rkui_draw_list, material_data);

// The sizes of rkui_element_layout and rkui_viewport in their first version.
constexpr std::size_t element_layout_first_size = offsetof(rkui_element_layout, scroll_x);
constexpr std::size_t viewport_first_size = offsetof(rkui_viewport, bitmap_text_limit);

// The size of rkui_binding in its first version.
constexpr std::size_t binding_first_size = offsetof(rkui_binding, capacity);

// True when a host function that the library called during an update or a
// load calls a function that changes the context.
bool is_busy(rkui_context* context) noexcept {
    return context != nullptr && from_handle(context)->busy();
}

// Writes the used flag of an input call, when the host gave a place for it.
void set_used(uint32_t* out_used, bool used) noexcept {
    if (out_used != nullptr) {
        *out_used = used ? 1 : 0;
    }
}

// True for a number that is not NaN and not infinite.
bool is_finite(float value) noexcept {
    return value >= -std::numeric_limits<float>::max() &&
           value <= std::numeric_limits<float>::max();
}

rkui_edges to_edges(const rakit::ui::Edges& edges) noexcept {
    return rkui_edges{
        .top = edges.top,
        .right = edges.right,
        .bottom = edges.bottom,
        .left = edges.left,
    };
}

// Copies the fields of a host description that its struct_size covers into a
// description of the size that this library knows. Fields that the host does
// not know are zero.
template <class Desc>
std::expected<Desc, Error> read_desc(const Desc& from_host, std::size_t first_size) noexcept {
    if (from_host.struct_size < first_size || from_host.struct_size > sizeof(Desc)) {
        return std::unexpected(Error::invalid_struct_size);
    }
    Desc out{};
    std::memcpy(&out, &from_host, from_host.struct_size);
    return out;
}

// Checks a binding of the host and gives a full copy of it.
std::expected<rkui_binding, Error> read_binding(const rkui_binding& from_host,
                                                bool list_allowed) noexcept {
    std::expected<rkui_binding, Error> binding = read_desc(from_host, binding_first_size);
    if (!binding) {
        return binding;
    }
    const bool is_list = binding->type == RKUI_BINDING_LIST;
    if (binding->type > RKUI_BINDING_LIST || (is_list && !list_allowed) ||
        (binding->flags & ~std::uint32_t{RKUI_BINDING_MANUAL | RKUI_BINDING_WRITABLE}) != 0 ||
        (!is_list && binding->data == nullptr) ||
        (binding->type == RKUI_BINDING_STRING && (binding->flags & RKUI_BINDING_WRITABLE) != 0 &&
         binding->capacity == 0) ||
        (is_list && (binding->list.count == nullptr || binding->list.bind_item == nullptr))) {
        return std::unexpected(Error::invalid_argument);
    }
    return binding;
}

// Checks a host description and makes a context from it.
std::expected<Context*, Error> create_context(const rkui_context_desc* desc) noexcept {
    if (desc == nullptr) {
        return std::unexpected(Error::invalid_argument);
    }
    // struct_size and version come first in each version of the struct, so
    // read them before the size check: a newer host must get a version error.
    if (desc->struct_size < offsetof(rkui_context_desc, version) + sizeof(desc->version)) {
        return std::unexpected(Error::invalid_struct_size);
    }
    if (!is_compatible_version(desc->version)) {
        return std::unexpected(Error::version_mismatch);
    }
    const std::expected<rkui_context_desc, Error> settings =
        read_desc(*desc, context_desc_first_size);
    if (!settings) {
        return std::unexpected(settings.error());
    }
    if (settings->allocator.allocate == nullptr || settings->allocator.deallocate == nullptr) {
        return std::unexpected(Error::invalid_argument);
    }
    if (settings->index_size != 0 && settings->index_size != 2 && settings->index_size != 4) {
        return std::unexpected(Error::invalid_argument);
    }
    // A file interface needs both functions, or none.
    if ((settings->files.load == nullptr) != (settings->files.release == nullptr)) {
        return std::unexpected(Error::invalid_argument);
    }
    // A texture interface needs all three functions, or none.
    const rkui_texture_interface& textures = settings->textures;
    if ((textures.create == nullptr) != (textures.update == nullptr) ||
        (textures.create == nullptr) != (textures.destroy == nullptr)) {
        return std::unexpected(Error::invalid_argument);
    }
    // The context gets its memory through a meter, for the memory report.
    const std::expected<rkui_allocator, Error> metered = MemoryMeter::create(settings->allocator);
    if (!metered) {
        return std::unexpected(metered.error());
    }
    const std::expected<Context*, Error> context =
        Context::create(HostAllocator(*metered),
                        HostInterfaces{
                            .files = settings->files,
                            .diagnostics = settings->diagnostics,
                            .index_size = settings->index_size == 0 ? 2 : settings->index_size,
                            .textures = settings->textures,
                            .localization = settings->localization,
                            .sounds = settings->sounds,
                            .group_memory_limit = settings->group_memory_limit,
                        });
    if (!context) {
        MemoryMeter::destroy(*metered);
    }
    return context;
}

} // namespace

extern "C" rkui_result rkui_context_create(const rkui_context_desc* desc,
                                           rkui_context** out_context) {
    if (out_context == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_context = nullptr;
    const std::expected<Context*, Error> context = create_context(desc);
    if (!context) {
        return to_result(context.error());
    }
    *out_context = to_handle(*context);
    return RKUI_OK;
}

extern "C" rkui_result rkui_context_destroy(rkui_context* context) {
    if (context == nullptr) {
        return RKUI_OK;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    const rkui_allocator metered = from_handle(context)->allocator().callbacks();
    Context::destroy(from_handle(context));
    MemoryMeter::destroy(metered);
    return RKUI_OK;
}

extern "C" rkui_result rkui_set_language(rkui_context* context, const char* language,
                                         size_t language_length) {
    if (context == nullptr || (language == nullptr && language_length != 0)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    const std::expected<void, Error> set =
        from_handle(context)->set_language(std::string_view(language, language_length));
    return set ? RKUI_OK : to_result(set.error());
}

extern "C" rkui_result rkui_document_load(rkui_context* context, const char* path,
                                          size_t path_length, rkui_document* out_document) {
    if (out_document == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_document = 0;
    if (context == nullptr || path == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    const std::expected<std::uint64_t, Error> document =
        from_handle(context)->load_document(std::string_view(path, path_length));
    if (!document) {
        return to_result(document.error());
    }
    *out_document = *document;
    return RKUI_OK;
}

extern "C" rkui_result rkui_document_unload(rkui_context* context, rkui_document document) {
    if (context == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    if (document == 0) {
        return RKUI_OK;
    }
    const std::expected<void, Error> unloaded = from_handle(context)->unload_document(document);
    if (!unloaded) {
        return to_result(unloaded.error());
    }
    return RKUI_OK;
}

extern "C" rkui_result rkui_file_changed(rkui_context* context, const char* path,
                                         size_t path_length) {
    if (context == nullptr || (path == nullptr && path_length != 0)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    const std::expected<void, Error> reloaded =
        from_handle(context)->file_changed(std::string_view(path, path_length));
    return reloaded ? RKUI_OK : to_result(reloaded.error());
}

extern "C" rkui_result rkui_update(rkui_context* context, float delta_time) {
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    if (context == nullptr || !is_finite(delta_time) || delta_time < 0.0F) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const std::expected<void, Error> updated = from_handle(context)->update(delta_time);
    if (!updated) {
        return to_result(updated.error());
    }
    return RKUI_OK;
}

extern "C" rkui_result rkui_render(rkui_context* context, rkui_draw_list* out_draw_list) {
    if (out_draw_list == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (out_draw_list->struct_size < draw_list_first_size ||
        out_draw_list->struct_size > sizeof(rkui_draw_list)) {
        return RKUI_ERROR_INVALID_STRUCT_SIZE;
    }
    rkui_draw_list draw_list{};
    draw_list.struct_size = out_draw_list->struct_size;
    // On failure, the output gets zero values (docs/c-api-rules.md, rule 5.2).
    const rkui_result result = context == nullptr ? RKUI_ERROR_INVALID_ARGUMENT : RKUI_OK;
    if (context != nullptr) {
        from_handle(context)->render(draw_list);
    }
    // Write only the fields that the struct of the host has.
    std::memcpy(out_draw_list, &draw_list, out_draw_list->struct_size);
    return result;
}

extern "C" rkui_result rkui_document_find_element_by_id(rkui_context* context,
                                                        rkui_document document,
                                                        const char* element_id,
                                                        size_t element_id_length,
                                                        rkui_element* out_element) {
    if (out_element == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_element = 0;
    if (context == nullptr || (element_id == nullptr && element_id_length != 0)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const std::expected<std::uint64_t, Error> element = from_handle(context)->find_element_by_id(
        document, std::string_view(element_id == nullptr ? "" : element_id, element_id_length));
    if (!element) {
        return to_result(element.error());
    }
    *out_element = *element;
    return RKUI_OK;
}

extern "C" rkui_result rkui_document_query_selector(rkui_context* context, rkui_document document,
                                                    const char* selector, size_t selector_length,
                                                    rkui_element* out_element) {
    if (out_element == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_element = 0;
    if (context == nullptr || (selector == nullptr && selector_length != 0)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const std::expected<std::uint64_t, Error> element = from_handle(context)->query_selector(
        document, std::string_view(selector == nullptr ? "" : selector, selector_length));
    if (!element) {
        return to_result(element.error());
    }
    *out_element = *element;
    return RKUI_OK;
}

extern "C" rkui_result
rkui_document_query_selector_all(rkui_context* context, rkui_document document,
                                 const char* selector, size_t selector_length,
                                 rkui_element* out_elements, size_t capacity, size_t* out_count) {
    if (out_count == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_count = 0;
    if (context == nullptr || (selector == nullptr && selector_length != 0) ||
        (out_elements == nullptr && capacity != 0)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const std::expected<std::size_t, Error> count = from_handle(context)->query_selector_all(
        document, std::string_view(selector == nullptr ? "" : selector, selector_length),
        std::span<std::uint64_t>(out_elements, capacity));
    if (!count) {
        return to_result(count.error());
    }
    *out_count = *count;
    return RKUI_OK;
}

namespace {

// Calls a change function of the context with a text argument, with the
// argument checks of the change functions.
rkui_result change_element(
    rkui_context* context, rkui_element element, const char* text, size_t text_length,
    std::expected<void, Error> (Context::*change)(std::uint64_t, std::string_view)) noexcept {
    if (context == nullptr || (text == nullptr && text_length != 0)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    const std::expected<void, Error> changed = (from_handle(context)->*change)(
        element, std::string_view(text == nullptr ? "" : text, text_length));
    return changed ? RKUI_OK : to_result(changed.error());
}

} // namespace

extern "C" rkui_result rkui_element_add_class(rkui_context* context, rkui_element element,
                                              const char* name, size_t name_length) {
    return change_element(context, element, name, name_length, &Context::add_class);
}

extern "C" rkui_result rkui_element_remove_class(rkui_context* context, rkui_element element,
                                                 const char* name, size_t name_length) {
    return change_element(context, element, name, name_length, &Context::remove_class);
}

extern "C" rkui_result rkui_element_set_attribute(rkui_context* context, rkui_element element,
                                                  const char* name, size_t name_length,
                                                  const char* value, size_t value_length) {
    if (context == nullptr || (name == nullptr && name_length != 0) ||
        (value == nullptr && value_length != 0)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    const std::expected<void, Error> changed = from_handle(context)->set_attribute(
        element, std::string_view(name == nullptr ? "" : name, name_length),
        std::string_view(value == nullptr ? "" : value, value_length));
    return changed ? RKUI_OK : to_result(changed.error());
}

extern "C" rkui_result rkui_element_remove_attribute(rkui_context* context, rkui_element element,
                                                     const char* name, size_t name_length) {
    return change_element(context, element, name, name_length, &Context::remove_attribute);
}

extern "C" rkui_result rkui_element_set_text(rkui_context* context, rkui_element element,
                                             const char* text, size_t text_length) {
    return change_element(context, element, text, text_length, &Context::set_text);
}

extern "C" rkui_result rkui_element_add_listener(rkui_context* context, rkui_element element,
                                                 rkui_event_type type,
                                                 rkui_listener_function function, void* user_data,
                                                 rkui_listener* out_listener) {
    if (out_listener == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_listener = 0;
    if (context == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    const std::expected<std::uint64_t, Error> listener =
        from_handle(context)->add_listener(element, type, function, user_data);
    if (!listener) {
        return to_result(listener.error());
    }
    *out_listener = *listener;
    return RKUI_OK;
}

extern "C" rkui_result rkui_listener_remove(rkui_context* context, rkui_listener listener) {
    if (context == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (listener == 0) {
        return RKUI_OK;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    const std::expected<void, Error> removed = from_handle(context)->remove_listener(listener);
    return removed ? RKUI_OK : to_result(removed.error());
}

extern "C" rkui_result rkui_element_get_computed_style(rkui_context* context, rkui_element element,
                                                       const char* property, size_t property_length,
                                                       char* buffer, size_t buffer_size,
                                                       size_t* out_length) {
    if (out_length == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_length = 0;
    if (context == nullptr || property == nullptr || (buffer == nullptr && buffer_size != 0)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const std::expected<std::size_t, Error> length = from_handle(context)->computed_style(
        element, std::string_view(property, property_length), buffer, buffer_size);
    if (!length) {
        return to_result(length.error());
    }
    *out_length = *length;
    return RKUI_OK;
}

extern "C" rkui_result rkui_element_get_layout(rkui_context* context, rkui_element element,
                                               rkui_element_layout* out_layout) {
    if (out_layout == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (out_layout->struct_size < element_layout_first_size ||
        out_layout->struct_size > sizeof(rkui_element_layout)) {
        return RKUI_ERROR_INVALID_STRUCT_SIZE;
    }
    rkui_element_layout layout{};
    layout.struct_size = out_layout->struct_size;
    // On failure, the output gets zero values (docs/c-api-rules.md, rule 5.2).
    rkui_result result = RKUI_ERROR_INVALID_ARGUMENT;
    if (context != nullptr) {
        const std::expected<LayoutBox, Error> box = from_handle(context)->element_layout(element);
        result = box ? RKUI_OK : to_result(box.error());
        if (box && box->displayed) {
            layout.has_box = 1;
            layout.border_box =
                rkui_rect{.x = box->x, .y = box->y, .width = box->width, .height = box->height};
            layout.margin = to_edges(box->margin);
            layout.border = to_edges(box->border);
            layout.padding = to_edges(box->padding);
            layout.scroll_x = box->scroll.x;
            layout.scroll_y = box->scroll.y;
            layout.scroll_width = box->scroll.width;
            layout.scroll_height = box->scroll.height;
        }
    }
    // Write only the fields that the struct of the host has.
    std::memcpy(out_layout, &layout, out_layout->struct_size);
    return result;
}

extern "C" rkui_result rkui_element_set_scroll(rkui_context* context, rkui_element element,
                                               float x_offset, float y_offset) {
    if (context == nullptr || !is_finite(x_offset) || !is_finite(y_offset)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    const std::expected<void, Error> scrolled =
        from_handle(context)->set_scroll(element, x_offset, y_offset);
    return scrolled ? RKUI_OK : to_result(scrolled.error());
}

extern "C" rkui_result rkui_set_viewport(rkui_context* context, const rkui_viewport* viewport) {
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    if (context == nullptr || viewport == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const std::expected<rkui_viewport, Error> settings = read_desc(*viewport, viewport_first_size);
    if (!settings) {
        return to_result(settings.error());
    }
    // A NaN fails each comparison, and an infinite size fails the limit.
    const auto is_size = [](float value) noexcept {
        return value >= 0.0F && value <= rakit::ui::max_length;
    };
    if (!is_size(settings->width) || !is_size(settings->height) ||
        !is_finite(settings->pixel_ratio) || settings->pixel_ratio < 0.0F ||
        !is_finite(settings->bitmap_text_limit)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    from_handle(context)->set_viewport(rakit::ui::Viewport{
        .width = settings->width,
        .height = settings->height,
        .pixel_ratio = settings->pixel_ratio == 0.0F ? 1.0F : settings->pixel_ratio,
        .bitmap_text_limit = settings->bitmap_text_limit == 0.0F
                                 ? rakit::ui::default_bitmap_text_limit
                                 : settings->bitmap_text_limit,
    });
    return RKUI_OK;
}

extern "C" rkui_result rkui_pointer_move(rkui_context* context, float x_position, float y_position,
                                         uint32_t* out_used) {
    set_used(out_used, false);
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    if (context == nullptr || !is_finite(x_position) || !is_finite(y_position)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const bool used = from_handle(context)->pointer_move(x_position, y_position);
    set_used(out_used, used);
    return RKUI_OK;
}

extern "C" rkui_result rkui_pointer_leave(rkui_context* context, uint32_t* out_used) {
    set_used(out_used, false);
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    if (context == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const bool used = from_handle(context)->pointer_leave();
    set_used(out_used, used);
    return RKUI_OK;
}

extern "C" rkui_result rkui_pointer_wheel(rkui_context* context, float x_delta, float y_delta,
                                          uint32_t* out_used) {
    set_used(out_used, false);
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    if (context == nullptr || !is_finite(x_delta) || !is_finite(y_delta)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    set_used(out_used, from_handle(context)->wheel(x_delta, y_delta));
    return RKUI_OK;
}

extern "C" rkui_result rkui_pointer_button(rkui_context* context, rkui_pointer_button_id button,
                                           uint32_t pressed, uint32_t* out_used) {
    set_used(out_used, false);
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    if (context == nullptr || button > RKUI_POINTER_BUTTON_MIDDLE || pressed > 1) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const bool used = from_handle(context)->pointer_button(button, pressed == 1);
    set_used(out_used, used);
    return RKUI_OK;
}

extern "C" rkui_result rkui_navigate(rkui_context* context, rkui_nav_direction direction,
                                     uint32_t* out_used) {
    set_used(out_used, false);
    if (context == nullptr || direction > RKUI_NAV_PREVIOUS) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    set_used(out_used, from_handle(context)->navigate(direction));
    return RKUI_OK;
}

extern "C" rkui_result rkui_accept(rkui_context* context, uint32_t pressed, uint32_t* out_used) {
    set_used(out_used, false);
    if (context == nullptr || pressed > 1) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    set_used(out_used, from_handle(context)->accept(pressed == 1));
    return RKUI_OK;
}

extern "C" rkui_result rkui_back(rkui_context* context, uint32_t* out_used) {
    set_used(out_used, false);
    if (context == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    set_used(out_used, from_handle(context)->back());
    return RKUI_OK;
}

extern "C" rkui_result rkui_key(rkui_context* context, rkui_key_id key, uint32_t* out_used) {
    set_used(out_used, false);
    if (context == nullptr || key > RKUI_KEY_ENTER) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    set_used(out_used, from_handle(context)->key(key));
    return RKUI_OK;
}

extern "C" rkui_result rkui_text_input(rkui_context* context, const char* text, size_t text_length,
                                       uint32_t* out_used) {
    set_used(out_used, false);
    if (context == nullptr || (text == nullptr && text_length != 0)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const std::string_view typed =
        text_length == 0 ? std::string_view() : std::string_view(text, text_length);
    if (rakit::ui::first_invalid_utf8(typed) != std::string_view::npos) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    set_used(out_used, from_handle(context)->text_input(typed));
    return RKUI_OK;
}

extern "C" rkui_result rkui_get_focus(rkui_context* context, rkui_element* out_element) {
    if (out_element != nullptr) {
        *out_element = 0;
    }
    if (context == nullptr || out_element == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_element = from_handle(context)->focused_element();
    return RKUI_OK;
}

extern "C" rkui_result rkui_set_focus(rkui_context* context, rkui_element element) {
    if (context == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    const std::expected<void, Error> focused = from_handle(context)->set_focus(element);
    return focused ? RKUI_OK : to_result(focused.error());
}

extern "C" rkui_result rkui_register_function(rkui_context* context, const char* name,
                                              size_t name_length, rkui_function function,
                                              void* user_data) {
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    if (context == nullptr || name == nullptr || name_length == 0) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const std::expected<void, Error> registered = from_handle(context)->register_function(
        std::string_view(name, name_length), function, user_data);
    return registered ? RKUI_OK : to_result(registered.error());
}

extern "C" rkui_result rkui_model_create(rkui_context* context, const char* name,
                                         size_t name_length, rkui_model* out_model) {
    if (out_model == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_model = 0;
    if (context == nullptr || name == nullptr || name_length == 0) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    const std::expected<std::uint64_t, Error> model =
        from_handle(context)->create_model(std::string_view(name, name_length));
    if (!model) {
        return to_result(model.error());
    }
    *out_model = *model;
    return RKUI_OK;
}

extern "C" rkui_result rkui_model_destroy(rkui_context* context, rkui_model model) {
    if (context == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    if (model == 0) {
        return RKUI_OK;
    }
    const std::expected<void, Error> destroyed = from_handle(context)->destroy_model(model);
    return destroyed ? RKUI_OK : to_result(destroyed.error());
}

extern "C" rkui_result rkui_model_bind(rkui_context* context, rkui_model model, const char* name,
                                       size_t name_length, const rkui_binding* binding) {
    if (context == nullptr || name == nullptr || name_length == 0) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    std::expected<rkui_binding, Error> checked = rkui_binding{};
    if (binding != nullptr) {
        checked = read_binding(*binding, true);
        if (!checked) {
            return to_result(checked.error());
        }
    }
    const std::expected<void, Error> bound = from_handle(context)->bind_value(
        model, std::string_view(name, name_length), binding == nullptr ? nullptr : &*checked);
    return bound ? RKUI_OK : to_result(bound.error());
}

extern "C" rkui_result rkui_model_mark_dirty(rkui_context* context, rkui_model model,
                                             const char* name, size_t name_length) {
    if (context == nullptr || (name == nullptr && name_length != 0)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    if (is_busy(context)) {
        return RKUI_ERROR_BUSY;
    }
    const std::expected<void, Error> marked = from_handle(context)->mark_dirty(
        model, std::string_view(name == nullptr ? "" : name, name_length));
    return marked ? RKUI_OK : to_result(marked.error());
}

// NOLINTNEXTLINE(misc-const-correctness): the C API takes the item that a bind changes.
extern "C" rkui_result rkui_item_bind(rkui_item* item, const char* name, size_t name_length,
                                      const rkui_binding* binding) {
    if (item == nullptr || item->list == nullptr || (name == nullptr && name_length != 0) ||
        binding == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const std::expected<rkui_binding, Error> checked = read_binding(*binding, false);
    if (!checked) {
        return to_result(checked.error());
    }
    const std::expected<void, Error> added = rakit::ui::add_item_value(
        *item, std::string_view(name == nullptr ? "" : name, name_length), *checked);
    return added ? RKUI_OK : to_result(added.error());
}

extern "C" rkui_result rkui_element_get_attribute(rkui_context* context, rkui_element element,
                                                  const char* name, size_t name_length,
                                                  char* buffer, size_t buffer_size,
                                                  size_t* out_length, uint32_t* out_found) {
    if (out_found != nullptr) {
        *out_found = 0;
    }
    if (out_length == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_length = 0;
    if (context == nullptr || name == nullptr || (buffer == nullptr && buffer_size != 0)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const std::expected<std::expected<std::size_t, rakit::ui::NotFound>, Error> length =
        from_handle(context)->element_attribute(element, std::string_view(name, name_length),
                                                buffer, buffer_size);
    if (!length) {
        return to_result(length.error());
    }
    if (*length) {
        *out_length = **length;
        if (out_found != nullptr) {
            *out_found = 1;
        }
    }
    return RKUI_OK;
}

extern "C" rkui_result rkui_element_get_text(rkui_context* context, rkui_element element,
                                             char* buffer, size_t buffer_size, size_t* out_length) {
    if (out_length == nullptr) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    *out_length = 0;
    if (context == nullptr || (buffer == nullptr && buffer_size != 0)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const std::expected<std::size_t, Error> length =
        from_handle(context)->element_text(element, buffer, buffer_size);
    if (!length) {
        return to_result(length.error());
    }
    *out_length = *length;
    return RKUI_OK;
}
