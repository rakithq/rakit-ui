#pragma once

#include "core/array.hpp"
#include "core/binding.hpp"
#include "core/cascade.hpp"
#include "core/color.hpp"
#include "core/css_parser.hpp"
#include "core/diagnostics.hpp"
#include "core/document.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/expression.hpp"
#include "core/font_face.hpp"
#include "core/host_allocator.hpp"
#include "core/inline_content.hpp"
#include "core/layout.hpp"
#include "core/listeners.hpp"
#include "core/localization.hpp"
#include "core/math.hpp"
#include "core/models.hpp"
#include "core/paint_order.hpp"
#include "core/spatial_navigation.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {

class Font;
class GlyphAtlas;
class TextEngine;

// The host callbacks of a context, other than the allocator. A field with
// null functions means that the host does not give it.
struct HostInterfaces {
    rkui_file_interface files;
    rkui_diagnostic_callback diagnostics;
    // The size of each index of the draw list: 2 or 4.
    std::uint32_t index_size = 2;
    rkui_texture_interface textures;
    rkui_localization localization;
    rkui_sound_callback sounds;
    // The most bytes for the pictures of the opacity groups. 0: no groups.
    std::size_t group_memory_limit = 0;
};

// All state of the library for one host. There is no global state.
class Context {
  public:
    // Makes a context in memory from `allocator`. Gives Error::out_of_memory
    // when the host has no memory.
    static std::expected<Context*, Error> create(const HostAllocator& allocator,
                                                 const HostInterfaces& host = {}) noexcept;
    // Destroys a context and its documents, and releases its memory.
    static void destroy(Context* context) noexcept;

    // Use create() and destroy(), so that the memory comes from the host.
    // create() also parses the user agent sheet.
    Context(const HostAllocator& allocator, const HostInterfaces& host) noexcept
        : allocator_(allocator), host_(host), documents_(allocator, RKUI_MEMORY_TAG_CONTEXT),
          draw_order_(allocator, RKUI_MEMORY_TAG_CONTEXT),
          functions_(allocator, RKUI_MEMORY_TAG_CONTEXT), models_(allocator), listeners_(allocator),
          call_texts_(allocator, RKUI_MEMORY_TAG_BINDING),
          pending_events_(allocator, RKUI_MEMORY_TAG_CONTEXT),
          font_files_(allocator, RKUI_MEMORY_TAG_TEXT), images_(allocator, RKUI_MEMORY_TAG_IMAGE),
          image_work_(allocator, RKUI_MEMORY_TAG_IMAGE),
          image_pixels_(allocator, RKUI_MEMORY_TAG_IMAGE),
          line_cuts_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          vertices_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          indices16_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          indices32_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          commands_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          edit_text_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          layers_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          hit_points_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          node_transforms_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          node_opacities_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          node_holders_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          holder_selves_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          node_clips_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          transforms_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          clip_states_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          material_data_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          clips_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          gradient_stops_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          draw_groups_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          group_parts_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          inline_groups_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          run_paints_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          run_paint_starts_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          patch_vertices_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          patch_indices16_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          patch_indices32_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          patch_commands_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          patch_material_data_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          patch_clips_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          patch_gradient_stops_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          patch_marks_(allocator, RKUI_MEMORY_TAG_DRAW_LIST) {}
    ~Context();
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
    Context(Context&&) = delete;
    Context& operator=(Context&&) = delete;

    [[nodiscard]] const HostAllocator& allocator() const noexcept { return allocator_; }

    // Loads the HTML document at `path` through the file interface. Gives
    // the handle of the document (never zero), or Error::file_read,
    // Error::parse or Error::out_of_memory. Reports each warning and error
    // to the diagnostic callback.
    std::expected<std::uint64_t, Error> load_document(std::string_view path) noexcept;

    // Unloads a document. Gives Error::invalid_handle for a handle that is
    // not a loaded document of this context.
    std::expected<void, Error> unload_document(std::uint64_t handle) noexcept;
    // Loads again each document that uses the file at `path`: its HTML file
    // or a linked style sheet. A document that cannot load keeps its old
    // tree and styles. Gives the error of the first such document.
    std::expected<void, Error> file_changed(std::string_view path) noexcept;

    // Gives the handle of the first element (in document order) of a
    // document with the id `element_id`, or zero when no element has it. Gives
    // Error::invalid_handle for a handle that is not a loaded document.
    std::expected<std::uint64_t, Error> find_element_by_id(std::uint64_t document,
                                                           std::string_view element_id) noexcept;

    // Gives the handle of the first element (in document order) of a
    // document that the selector list `selector` matches, or zero when no
    // element matches. Gives Error::invalid_handle for a handle that is not
    // a loaded document, and Error::invalid_argument for a selector list
    // that is not valid or not supported.
    std::expected<std::uint64_t, Error> query_selector(std::uint64_t document,
                                                       std::string_view selector) noexcept;
    // Writes the handles of all elements of a document that the selector
    // list `selector` matches into `out`, in document order, and gives
    // their number. When the number is larger than the size of `out`,
    // writes nothing. Gives the errors of query_selector().
    std::expected<std::size_t, Error> query_selector_all(std::uint64_t document,
                                                         std::string_view selector,
                                                         std::span<std::uint64_t> out) noexcept;

    // Adds the class `name` to an element at the next update. Gives
    // Error::invalid_handle for a handle that is not an element of a loaded
    // document, and Error::invalid_argument for an element in a data-for
    // copy or a name that is empty or has white space.
    std::expected<void, Error> add_class(std::uint64_t element, std::string_view name) noexcept;
    // Removes the class `name` from an element at the next update, with the
    // errors of add_class().
    std::expected<void, Error> remove_class(std::uint64_t element, std::string_view name) noexcept;
    // Sets an attribute of an element at the next update, with the errors of
    // add_class(). Gives Error::invalid_argument for a name that is not
    // valid or that a binding uses, and a value that is not UTF-8.
    std::expected<void, Error> set_attribute(std::uint64_t element, std::string_view name,
                                             std::string_view value) noexcept;
    // Removes an attribute of an element at the next update, with the errors
    // of set_attribute().
    std::expected<void, Error> remove_attribute(std::uint64_t element,
                                                std::string_view name) noexcept;
    // Replaces the children of an element with one text at the next update,
    // with the errors of add_class(). Gives Error::invalid_argument for a
    // text that is not UTF-8.
    std::expected<void, Error> set_text(std::uint64_t element, std::string_view text) noexcept;

    // Adds a listener of `type` to an element and gives its handle, with the
    // errors of add_class() for the handle. Gives Error::invalid_argument
    // for an unknown type or a null function.
    std::expected<std::uint64_t, Error> add_listener(std::uint64_t element, rkui_event_type type,
                                                     rkui_listener_function function,
                                                     void* user_data) noexcept;
    // Removes a listener. Gives Error::invalid_handle for a handle that is
    // not a listener of this context.
    std::expected<void, Error> remove_listener(std::uint64_t listener) noexcept;

    // Writes the computed value of the property `name` of an element into
    // `buffer`, and gives its length. When the length is larger than
    // `capacity`, writes nothing. Gives Error::invalid_handle for a handle
    // that is not an element of a loaded document, and
    // Error::invalid_argument for a property that the library does not
    // support.
    std::expected<std::size_t, Error> computed_style(std::uint64_t element, std::string_view name,
                                                     char* buffer, std::size_t capacity) noexcept;

    // Gives the box of an element from the last update. Gives
    // Error::invalid_handle for a handle that is not an element of a loaded
    // document.
    std::expected<LayoutBox, Error> element_layout(std::uint64_t element) noexcept;
    // Scrolls the content of an element at the next update.
    std::expected<void, Error> set_scroll(std::uint64_t element, float x_offset,
                                          float y_offset) noexcept;

    // Sets the viewport of all documents. The next update computes their
    // styles and boxes again, when the viewport is not the same as before.
    void set_viewport(const Viewport& viewport) noexcept;

    // Moves the frame forward. When a document changed, computes the boxes
    // and makes a new draw list. Gives Error::out_of_memory when the host
    // has no memory; the next update tries again.
    std::expected<void, Error> update(float delta_time) noexcept;

    // Moves the pointer to a place in viewport coordinates. Gives true when
    // the UI used the event.
    bool pointer_move(float x_position, float y_position) noexcept;

    // Takes :hover from all elements, because the pointer left the
    // viewport. Gives true when the pointer was over an element that the UI
    // used.
    bool pointer_leave() noexcept;
    // Scrolls the scroll container under the pointer, or around the focused
    // element when the pointer is not in the viewport. Gives true when one
    // scrolled.
    bool wheel(float x_delta, float y_delta) noexcept;

    // Presses or releases the pointer button `button` (0 to 2). Gives true
    // when the UI used the event. A press and a release of button 0 click.
    bool pointer_button(std::uint32_t button, bool pressed) noexcept;

    // Moves the focus in the direction `direction` (RKUI_NAV_UP to
    // RKUI_NAV_PREVIOUS). Gives true when the focus moved.
    bool navigate(std::uint32_t direction) noexcept;

    // Presses or releases the accept key. A release clicks the focused
    // element. Gives true when an element had the focus at the press.
    bool accept(bool pressed) noexcept;

    // Calls the data-on-back function of the focused element or of its
    // nearest parent with one. Gives true when an element had one.
    bool back() noexcept;

    // Edits the text of the focused text input with a key (RKUI_KEY_...).
    // Gives true when a text input has the focus.
    bool key(std::uint32_t key) noexcept;
    // Puts typed text (valid UTF-8) at the caret of the focused text input.
    // Gives true when a text input has the focus.
    bool text_input(std::string_view text) noexcept;

    // The handle of the focused element, or zero.
    [[nodiscard]] std::uint64_t focused_element() const noexcept;

    // Gives the focus to the element `element`, or takes it away for zero.
    // Gives Error::invalid_handle for a handle that is not an element of a
    // loaded document, and Error::invalid_argument for an element that
    // cannot get the focus.
    std::expected<void, Error> set_focus(std::uint64_t element) noexcept;

    // Registers a host function by its name, or removes it when `function`
    // is null. Gives Error::out_of_memory when the host has no memory.
    std::expected<void, Error> register_function(std::string_view name, rkui_function function,
                                                 void* user_data) noexcept;

    // True while the library reads the bindings: then the host functions
    // that the library calls cannot change the context.
    [[nodiscard]] bool busy() const noexcept { return busy_; }

    // Sets the language of the lookup function. The next update gives each
    // element with data-l10n its text again. Gives Error::invalid_argument
    // for a language that is empty or longer than max_language_size.
    std::expected<void, Error> set_language(std::string_view language) noexcept;

    // The data models (see rkui_model_create).
    std::expected<std::uint64_t, Error> create_model(std::string_view name) noexcept;
    std::expected<void, Error> destroy_model(std::uint64_t model) noexcept;
    std::expected<void, Error> bind_value(std::uint64_t model, std::string_view name,
                                          const rkui_binding* binding) noexcept;
    std::expected<void, Error> mark_dirty(std::uint64_t model, std::string_view name) noexcept;

    // Writes the value of an attribute of an element into `buffer`, as
    // computed_style() writes a value. Gives no value when the element does
    // not have the attribute.
    std::expected<std::expected<std::size_t, NotFound>, Error>
    element_attribute(std::uint64_t element, std::string_view name, char* buffer,
                      std::size_t capacity) noexcept;
    // Writes all text of an element into `buffer`, as computed_style().
    std::expected<std::size_t, Error> element_text(std::uint64_t element, char* buffer,
                                                   std::size_t capacity) noexcept;

    // Gives the draw list of the last update. `changed` is true when it is
    // different from the draw list of the last call.
    void render(rkui_draw_list& out) noexcept;
    // Turns the parts of the debug overlay on and off (RKUI_DEBUG_OVERLAY_
    // bits). The next update makes a new draw list when they change.
    void set_debug_overlay(std::uint32_t flags) noexcept;

    // Sends a diagnostic about `file` to the host callback.
    void report(std::string_view file, const Diagnostic& diagnostic) const noexcept;

  private:
    // A place for one document. The generation changes each time the place
    // gets free, so that an old handle does not find a new document.
    struct DocumentSlot {
        Document* document = nullptr;
        // The generation of the document handles.
        std::uint32_t generation = 1;
        // The generation of the element handles: it changes also when the
        // document gets a new tree from its changed HTML file.
        std::uint32_t element_generation = 1;
        // True when the slot is never used again: its element handles would
        // repeat.
        bool retired = false;
        // True when the element generation came round to the check values
        // of the first ones while a document was in the slot.
        bool element_wrapped = false;
        // True when the last reload of the HTML file of the document failed.
        // The error can be in a file that the old document does not use, so
        // each change of a file loads the HTML file again.
        bool reload_failed = false;
    };

    // The bytes of a file from the host file interface, which the context
    // must give back with release().
    struct FileData {
        const void* data;
        std::size_t size;
    };

    // Why the context could not read a file.
    enum class FileFailure : std::uint8_t {
        no_interface,
        not_given,
    };

    [[nodiscard]] std::expected<FileData, FileFailure>
    read_file(std::string_view path) const noexcept;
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

    // The style sheets of a document during its load.
    struct LoadedSheets {
        StyleSheetList list;
        // The paths of the sheets. The capacity never changes after the
        // first reserve, so the views of the paths stay valid.
        Array<char> paths;
        Array<FileDiagnostics> diagnostics;
        Array<StyleSheetInput> inputs;
    };

    // The style sheets and fonts of a document, for its load or a reload.
    struct DocumentStyles {
        LoadedSheets sheets;
        // The user agent sheet, then the sheets of `sheets`.
        Array<StyleSheetInput> inputs;
        Array<FontFace> faces;
    };
    // Loads the style sheets that the links of `dom` name and their fonts.
    // Reports each error and warning. Gives Error::file_read, Error::parse
    // or Error::out_of_memory after the first problem.
    std::expected<DocumentStyles, Error>
    load_styles(const Dom& dom, std::string_view html_path,
                const DiagnosticSink& html_diagnostics) noexcept;
    // The paths of the sheets of `sheets`, which point into sheets.paths.
    [[nodiscard]] std::expected<Array<std::string_view>, Error>
    sheet_path_views(const LoadedSheets& sheets) const noexcept;
    // Reads and parses the HTML file at `path`, and reports each problem.
    // Gives Error::file_read when the file interface cannot give the file.
    std::expected<Dom, Error> read_html(std::string_view path,
                                        const DiagnosticSink& html_diagnostics) noexcept;
    // Makes the document of the parsed tree `dom` of the HTML file at
    // `path`, with its style sheets and fonts, for the document slot `slot`.
    // `reload` is true when the document replaces the one in the slot.
    std::expected<Document*, Error> make_document(Dom dom, std::string_view path,
                                                  const DiagnosticSink& html_diagnostics,
                                                  std::uint32_t slot, bool reload) noexcept;
    // Loads the HTML file of the document in the slot `index` again and
    // puts the new document in the slot. On failure, the old document stays.
    std::expected<void, Error> reload_document(std::uint32_t index) noexcept;
    // Loads the style sheets of a loaded document again and gives the
    // document the new styles. On failure, the document keeps its old
    // styles.
    std::expected<void, Error> reload_style_sheets(Document& document) noexcept;

    // Loads one style sheet at `path` and adds it to `sheets`. Reports an
    // error at `link_position` in the document when the file interface
    // cannot give the file. `media` is the media attribute of the link when
    // it has a query, else null. The paths and the sinks of `sheets` must
    // have room for one more.
    std::expected<void, Error> load_style_sheet(std::string_view path, SourcePosition link_position,
                                                const Attribute* media,
                                                const DiagnosticSink& html_diagnostics,
                                                LoadedSheets& sheets) noexcept;
    // A font file that documents of the context use. The context keeps one
    // copy of each file for all documents.
    struct FontFile {
        // The path of the file, from the allocator.
        char* path;
        std::size_t path_size;
        Font* font;
        std::uint32_t users;
    };

    // An image file that documents of the context use, with its texture. The
    // context keeps one texture for each path.
    struct ImageFile {
        // The path of the file, from the allocator.
        char* path;
        std::size_t path_size;
        // 0 when the file gives no image.
        std::uint64_t texture;
        std::uint32_t width;
        std::uint32_t height;
        // True when no document used the image, so its texture went. The
        // next use loads the file again.
        bool released;
    };
    // Loads the file of `image` and makes its texture. Gives a problem to
    // report, or an empty text.
    std::expected<std::string_view, Error> load_image_file(ImageFile& image) noexcept;
    // Destroys the textures of the images that no document uses other than
    // `gone`, which goes.
    void release_images(const Document* gone) noexcept;
    // Gives the image at `url`, from the file `file` at `position`: its
    // index in images_ plus 1, or 0 when it is not loaded. A relative url is
    // relative to the folder of `file`. Loads the image and makes its texture
    // on first use, and then reports a warning at `position` for a file that
    // gives no image.
    std::expected<std::uint32_t, Error> find_image(std::string_view url, std::string_view file,
                                                   SourcePosition position) noexcept;
    // Finds the images of each node of a document, and the natural size of
    // each img element, before its layout.
    std::expected<void, Error> load_images(Document& document) noexcept;

    // Why the context could not give a font.
    enum class FontFailure : std::uint8_t {
        not_given,
        not_a_font,
        out_of_memory,
    };

    // Gives the font at `path`, from the file interface or from the fonts
    // of other documents, and counts one more user of it.
    std::expected<Font*, FontFailure> acquire_font(std::string_view path) noexcept;
    // Counts one user less of a font from acquire_font(). The last user
    // destroys the font.
    void release_font(Font* font) noexcept;
    void release_fonts(std::span<const FontFace> faces) noexcept;
    // Releases the fonts of a document and destroys it.
    void destroy_document(Document* document) noexcept;
    // How the load of the font of one face failed.
    enum class FaceFailure : std::uint8_t {
        no_file,
        not_a_font,
        out_of_memory,
    };
    // The error of a document load for a face with no font.
    static Error load_error(FaceFailure failure) noexcept {
        return failure == FaceFailure::no_file ? Error::file_read : Error::parse;
    }
    // Loads the font of one @font-face rule of `input` from its first source
    // that loads. `folder` is the folder of the style sheet, and `path` is a
    // buffer for the paths of the sources. Reports a warning for each source
    // that does not load.
    std::expected<Font*, FaceFailure> load_face(const FontFaceRule& rule,
                                                const StyleSheetInput& input,
                                                std::string_view folder,
                                                Array<char>& path) noexcept;
    // Loads the font of each @font-face rule of `sheets`. Reports each
    // problem to the sink of its sheet. When no source of a face loads,
    // gives Error::file_read, Error::parse or Error::out_of_memory, and no
    // faces.
    std::expected<Array<FontFace>, Error> load_fonts(const LoadedSheets& sheets) noexcept;

    // Paints the background of the canvas element, whose background color
    // fills the viewport already. A function of its own, so that its copy of
    // the style is not on the stack of each level of paint_box() (a debug
    // build keeps it there).
    std::expected<void, Error> paint_canvas_background(const LayoutBox& box, const Style& style,
                                                       const Document::NodeImages& images) noexcept;
    // Loads the style sheets that the stylesheet links of `dom` name, in
    // document order. `html_path` is the path of the document. Reports
    // each error and warning. After a style sheet that cannot load, it tries
    // the others, and gives the error of the first one: Error::file_read,
    // Error::parse or Error::out_of_memory.
    std::expected<void, Error> load_style_sheets(const Dom& dom, std::string_view html_path,
                                                 const DiagnosticSink& html_diagnostics,
                                                 LoadedSheets& sheets) noexcept;
    DocumentSlot* find_slot(std::uint64_t handle) noexcept;
    // An element of a loaded document of this context.
    struct ElementRef {
        const Document* document;
        std::uint32_t slot;
        NodeIndex node;
    };
    [[nodiscard]] std::expected<ElementRef, Error>
    find_element(std::uint64_t handle) const noexcept;
    // find_element() for a change or a listener: gives Error::invalid_argument
    // for an element in a data-for copy, and Error::invalid_handle for an
    // element that a text edit removed.
    [[nodiscard]] std::expected<ElementRef, Error>
    find_source_element(std::uint64_t handle) const noexcept;
    void clear_draw_list() noexcept;
    std::expected<void, Error> build_draw_list() noexcept;
    // After a change of only the lines of some containers (see
    // Document::paint_full()): paints only their runs again, in the place of
    // their parts of the last draw list. Gives false when it cannot, and the
    // draw list must be built again.
    std::expected<bool, Error> patch_draw_list() noexcept;
    // True when the parts of the runs of the last full build fit the
    // documents, and no document changed more than lines.
    [[nodiscard]] bool can_patch_draw_list() const noexcept;
    // patch_draw_list() for the document at place `order` of draw_order_.
    std::expected<bool, Error> patch_document(std::size_t order) noexcept;
    // The draw list of an update: patch_draw_list() when it can, or else
    // build_draw_list().
    std::expected<void, Error> paint_frame() noexcept;
    // patch_draw_list() for one run, with its part of the last draw list.
    std::expected<bool, Error> patch_run(const Document& document, std::uint32_t run,
                                         std::size_t record) noexcept;
    struct RunPaint;
    // Paints a run alone into the patch work space, with the paint state of
    // its part of the last build.
    std::expected<void, Error> paint_patch(const Document& document, std::uint32_t run,
                                           const RunPaint& old) noexcept;
    // True when a full build would put the quads of the patch work space and
    // the quads next to the part `old` in one command.
    [[nodiscard]] bool patch_shares_command(const RunPaint& old) const noexcept;
    // Puts the patch work space in the place of the part `old`, and moves
    // the commands and the parts after it.
    std::expected<void, Error> put_patch(const RunPaint& old) noexcept;
    // Paints a run as paint_run() does, and keeps its part of the draw list
    // and the paint state for patch_run().
    std::expected<void, Error> paint_run_kept(const Document& document, std::uint32_t run) noexcept;
    // Swaps the draw list with the patch work space.
    void swap_patch_arrays() noexcept;
    // The vertices of a quad of the draw list.
    static constexpr std::size_t vertices_per_quad = 4;
    static constexpr std::size_t indices_per_quad = 6;
    // The most vertices that a command with 16-bit indices can use.
    static constexpr std::size_t max_vertices_16_bit = 65536;
    // Adds the indices of the two triangles of a quad whose first vertex is
    // `first`: top left, top right, bottom right, and top left, bottom right,
    // bottom left.
    std::expected<void, Error> add_triangles(std::uint32_t first) noexcept;

    // Opacity groups (src/core/opacity_groups.cpp).
    // An element with opacity below 1 between open_group() and
    // close_group(): the opacity for the finished content, and the sizes of
    // the arrays of the draw list before the content.
    struct OpenGroup {
        float opacity = 1.0F;
        std::uint32_t first_command = 0;
        std::uint32_t first_vertex = 0;
        std::uint32_t first_part = 0;
        std::uint32_t first_group = 0;
        std::uint32_t first_sequence = 0;
        // command_barrier_ before the content.
        std::size_t outer_barrier = 0;
    };
    // The open group of an inline element. `depth`: the number of inline
    // elements that were open in the run, with this one.
    struct InlineGroup {
        std::size_t depth = 0;
        OpenGroup group;
    };
    // The rectangle in px of a part of the content of an open group: a quad,
    // the glyphs of a text, or the picture of a group in it. `overlaps`: the
    // part draws over itself, as a border over its background does.
    struct GroupPart {
        float left;
        float top;
        float right;
        float bottom;
        bool overlaps;

        // Makes the rectangle large enough for `other` too.
        void include(const GroupPart& other) noexcept;
    };
    // The rectangle of the picture of a group, in whole device px.
    struct PictureArea {
        float left = 0.0F;
        float top = 0.0F;
        float width = 0.0F;
        float height = 0.0F;
    };
    // True when an element with this opacity opens a group: the host has
    // groups, and the opacity is between 0 and 1.
    [[nodiscard]] bool fades_as_group(float opacity) const noexcept;
    // Starts the content of an element with `opacity`. Until close_group(),
    // the content paints with opacity 1.
    [[nodiscard]] OpenGroup open_group(float opacity) noexcept;
    // Ends the content: makes a group when parts of it overlap and its
    // picture fits in the memory limit, else fades each part.
    std::expected<void, Error> close_group(const OpenGroup& group) noexcept;
    // Starts and ends an inline element with `opacity`, which is the number
    // `depth` of the open ones in its run: a group, or an opacity for each part.
    std::expected<void, Error> open_inline(std::size_t depth, float opacity) noexcept;
    std::expected<void, Error> close_inline(std::size_t depth) noexcept;
    // Keeps the place of a quad of the content of an open group.
    std::expected<void, Error>
    add_group_part(std::span<const rkui_vertex, vertices_per_quad> corners, rkui_material material,
                   const rkui_material_data* data) noexcept;
    [[nodiscard]] bool parts_overlap(const OpenGroup& group) const noexcept;
    [[nodiscard]] PictureArea picture_area(const OpenGroup& group) const noexcept;
    std::expected<void, Error> add_group(const OpenGroup& group, const PictureArea& area) noexcept;
    void fade_parts(const OpenGroup& group) noexcept;
    // Puts the first command of a faded element in the command before it
    // when the two can be one, as they are without groups. Gives true when it
    // did.
    bool join_first_command(const OpenGroup& group) noexcept;
    // Lets patch_run() paint a run again that is all of a faded element.
    void keep_faded_run(const OpenGroup& group) noexcept;
    // Gives a warning, one time for a context.
    void warn_group_limit() noexcept;
    // A rectangle of the draw list in px, and its texture coordinates.
    struct Quad {
        float left;
        float top;
        float right;
        float bottom;
        float u0;
        float v0;
        float u1;
        float v1;
    };
    // A quad with 1 px more on each side, in its positions and its local u
    // and v.
    static Quad widened(Quad quad) noexcept;
    // The pixel ratio of the viewport, limited to the ratios that glyphs
    // and box edges use.
    [[nodiscard]] float device_pixel_ratio() const noexcept;
    // True when the transform of the box that build_draw_list() paints
    // moves it by whole device px only, so edges on whole device px stay
    // there.
    [[nodiscard]] bool moves_whole_pixels() const noexcept;
    // `box` with its edges moved to the nearest whole device px, in the
    // space of the box before its transform, as Chrome snaps boxes.
    [[nodiscard]] LayoutBox snapped(const LayoutBox& box) const noexcept;
    // True when each side of `quad` is on whole device px (before the
    // transform).
    [[nodiscard]] bool on_device_pixels(const Quad& quad) const noexcept;
    // `box` moved so that its top left corner is on whole device px, with
    // its size kept, as Chrome places the look of a form control.
    [[nodiscard]] LayoutBox snapped_place(const LayoutBox& box) const noexcept;
    // Moves the positions of the corners of a quad by the transform of the
    // box that build_draw_list() paints.
    void transform_corners(rkui_material material,
                           std::span<rkui_vertex, vertices_per_quad> corners) const noexcept;
    // `color` with its alpha multiplied by the opacity of the box that
    // build_draw_list() paints.
    [[nodiscard]] Color faded(Color color) const noexcept;
    // `alpha` multiplied by `opacity`. It is here because each quad needs it:
    // a call of a function in another file makes a long list slower.
    [[nodiscard]] static std::uint8_t faded_alpha(std::uint8_t alpha, float opacity) noexcept {
        constexpr float half = 0.5F;
        return static_cast<std::uint8_t>((static_cast<float>(alpha) * opacity) + half);
    }
    // Adds a quad to the last command when it has the same material and
    // texture, else to a new command. A quad with material data always gets
    // a new command, because each command has one material data.
    std::expected<void, Error> add_quad(rkui_material material, std::uint64_t texture,
                                        const Quad& quad, Color color,
                                        const rkui_material_data* data = nullptr) noexcept;
    std::expected<void, Error> add_rectangle(const LayoutBox& box, Color color) noexcept;
    // Adds a solid rectangle.
    std::expected<void, Error> add_solid(float left, float top, float right, float bottom,
                                         Color color) noexcept;
    // Paints the look of a checkbox over its background, as in Chrome.
    std::expected<void, Error> paint_checkbox(const Document& document, NodeIndex node) noexcept;
    // Paints Chrome's check mark of a checkbox in the square `square`.
    std::expected<void, Error> paint_check_mark(const rkui_rect& square, Color color) noexcept;
    // Paints Chrome's focus ring around the control `node` when it has the
    // focus and its focus is visible: a dark ring of 2 px with the outer
    // radius `radius`, `outset` px out of the box, and a white ring of 1 px
    // out of it.
    std::expected<void, Error> paint_focus_ring(const Document& document, NodeIndex node,
                                                float outset, float radius) noexcept;
    // Adds a rounded box command with one radius and one border color, for
    // the looks of the controls.
    std::expected<void, Error> add_look_box(const rkui_rect& rect, float radius, Color fill,
                                            float border, Color border_color) noexcept;
    // The same, with a border width for each side: top, right, bottom,
    // left.
    std::expected<void, Error> add_look_box(const rkui_rect& rect, float radius, Color fill,
                                            std::array<float, side_count> borders,
                                            Color border_color) noexcept;
    // Paints the caret of the focused text input `node`.
    std::expected<void, Error> paint_caret(const Document& document, NodeIndex node) noexcept;
    // Paints the look of a range over its background, as in Chrome.
    std::expected<void, Error> paint_range(const Document& document, NodeIndex node) noexcept;
    // Paints the outer or the inset box shadows of a box.
    std::expected<void, Error> paint_box_shadows(const LayoutBox& box, const Style& style,
                                                 std::span<const float> radii, bool inset) noexcept;
    // Paints one box-shadow of a box with the used radii `radii`.
    std::expected<void, Error> paint_box_shadow(const LayoutBox& box, const Style& style,
                                                std::span<const float> radii,
                                                const BoxShadow& shadow) noexcept;
    // Paints an inset box-shadow, with the blur in `data`.
    std::expected<void, Error> paint_inset_shadow(const LayoutBox& box, const Style& style,
                                                  std::span<const float> radii,
                                                  const BoxShadow& shadow, Color color,
                                                  rkui_material_data& data) noexcept;
    // Adds a rounded box command for a box, with its border when `border` is
    // true.
    std::expected<void, Error> add_rounded_box(const LayoutBox& box, const Style& style,
                                               std::span<const float> radii, Color color,
                                               bool border) noexcept;
    // Paints the background color of a box with no border.
    std::expected<void, Error> paint_background_color(const LayoutBox& box, const Style& style,
                                                      std::span<const float> radii,
                                                      bool has_radius) noexcept;
    // Adds a gradient command for the background image of a box.
    std::expected<void, Error> add_gradient(const LayoutBox& box, const Style& style,
                                            std::span<const float> radii) noexcept;
    // Paints the shadows, the background and the border of a box.
    // `images` are the images of the node of the box.
    std::expected<void, Error> paint_background(const LayoutBox& box, const Style& style,
                                                Document::NodeImages images) noexcept;
    // Adds a nine-slice command for the -rk-nine-slice image of a box.
    std::expected<void, Error> add_nine_slice(const LayoutBox& box, const Style& style,
                                              const ImageFile& image) noexcept;
    // Adds a textured command for the image of an img element: the image
    // fills the content box, with no repeat.
    std::expected<void, Error> add_content_image(const LayoutBox& box, const Style& style,
                                                 const ImageFile& image) noexcept;
    // Adds a textured command for the background image `image` of a box.
    std::expected<void, Error> add_background_image(const LayoutBox& box, const Style& style,
                                                    std::span<const float> radii,
                                                    const ImageFile& image) noexcept;
    // Adds the padding box of `box` to the clip of the commands, on the axes
    // that clip.
    void clip_to(const LayoutBox& box, const Style& style, bool clip_x, bool clip_y) noexcept;
    // Sets the shape clip to the padding box of `box`, when it has round
    // corners or the transform turns it.
    void set_shape_clip(const LayoutBox& box, const Style& style) noexcept;
    // Starts a draw command with the clip of the paint now.
    std::expected<void, Error> start_command(rkui_material material, std::uint64_t texture,
                                             const rkui_material_data* data) noexcept;
    // True when the next quad can go in `command` for its clip.
    [[nodiscard]] bool same_clip(const rkui_draw_command& command) const noexcept;
    // Paints the boxes of a document in paint order (see PaintWalk).
    std::expected<void, Error> paint_document(const Document& document) noexcept;
    // Paints the decorations of one box: its background, its image and the
    // look of a form control, or the run of a text node that is a flex item.
    std::expected<void, Error> paint_own(const Document& document, NodeIndex node) noexcept;
    // Paints what comes after the content of a box: the caret of a focused
    // text input.
    std::expected<void, Error> paint_end(const Document& document, NodeIndex node) noexcept;
    // Paints the lines of a run: backgrounds of inline elements and text.
    // The atomic boxes on the lines paint as their own steps.
    std::expected<void, Error> paint_run(const Document& document, std::uint32_t run) noexcept;
    // Sets the transform, the opacity and the clip of the paint for a layer
    // from its parents: the layer paints out of tree order.
    void set_layer_state(const Document& document, NodeIndex node) noexcept;
    // Finds for each node of `document` the state that set_layer_state()
    // gives a layer, so that a layer needs no walk over its parents.
    std::expected<void, Error> prepare_layer_states(const Document& document) noexcept;
    // prepare_layer_states() for one node, after its parents.
    void add_layer_state(const Document& document, NodeIndex node) noexcept;
    // Makes the work space of the paint walk large enough for `document`.
    std::expected<void, Error> grow_layers(const Document& document) noexcept;
    friend class PaintVisitor;
    // Paints the glyphs of a text item with an offset and a color, for the
    // text or for one of its shadows.
    // `blur` is the CSS blur of a text shadow, or 0.
    std::expected<void, Error> paint_glyphs(const Document& document, const InlineRun& run,
                                            const InlineItem& item, float offset_x, float offset_y,
                                            Color color, float blur = 0.0F) noexcept;
    std::expected<void, Error> paint_glyph(const Document& document, const InlineGlyph& glyph,
                                           float x_position, float baseline, Color color,
                                           float blur) noexcept;
    // Paints the text of a text item, with its shadows under it.
    std::expected<void, Error> paint_text(const Document& document, const InlineRun& run,
                                          const InlineItem& item) noexcept;
    // Paints the ellipsis of each line of line_cuts_ that has a cut.
    std::expected<void, Error> paint_ellipses(const Document& document,
                                              const InlineRun& run) noexcept;
    // Finds the lines of a run with text-overflow: ellipsis that overflow
    // their container, into line_cuts_.
    std::expected<void, Error> find_line_cuts(const Document& document,
                                              const InlineRun& run) noexcept;
    // Adds a line cut for each line of a run, with the cut `cut` for a line
    // with a glyph after `limit`.
    std::expected<void, Error> find_overflow(const Document& document, const InlineRun& run,
                                             float cut, float limit) noexcept;
    // Sets the start of the ellipsis of each line with a cut.
    void place_ellipses(const Document& document, const InlineRun& run) noexcept;
    // True when the glyph at `index` is visible: not cut by an ellipsis.
    [[nodiscard]] bool glyph_visible(const Document& document, std::uint32_t index,
                                     float x_position, float baseline) const noexcept;

    HostAllocator allocator_;
    HostInterfaces host_;
    // The built-in style sheet, before the sheets of each document.
    StyleSheet* user_agent_sheet_ = nullptr;
    // The viewport is 0 x 0 until the host sets it.
    Viewport viewport_{.width = 0.0F, .height = 0.0F, .pixel_ratio = 1.0F};
    // The viewport changed after the last update: the documents need new
    // styles.
    bool viewport_changed_ = false;
    Array<DocumentSlot> documents_;
    // The slot indices of the loaded documents in load order. A document
    // loaded later draws over the documents before it.
    Array<std::uint32_t> draw_order_;
    // A document was loaded or unloaded, or the viewport changed, after the
    // last update.
    bool dirty_ = false;
    // The draw list changed after the last render.
    bool draw_list_changed_ = false;
    // An element of the document in a slot, for the pointer and the focus.
    struct PointerTarget {
        std::uint32_t slot = no_slot;
        NodeIndex node = no_node;
    };
    static constexpr std::uint32_t no_slot = 0xFFFFFFFFU;
    // Gives a state with `set` (Document::set_hover or set_active) to the
    // element of `target`, when its document is still loaded.
    void set_target_state(const PointerTarget& target, bool (Document::*set)(NodeIndex),
                          NodeIndex node) noexcept;

    // The element that a press at `press` and its release at `release` click:
    // the nearest element that holds both, or an empty target.
    [[nodiscard]] PointerTarget clicked_element(const PointerTarget& press,
                                                const PointerTarget& release) const noexcept;
    // Gives the click of the player on the element of `target`, and also
    // clicks the control of a label.
    void click(const PointerTarget& target) noexcept;
    // Clicks the element of `target`: toggles a checkbox, then gives click,
    // and input and change after a toggle. Gives the element after the
    // events, with no node when it is gone or disabled. Plays the click
    // sound when `click_sound` is false, and sets it when a sound played.
    PointerTarget activate(const PointerTarget& target, bool& click_sound) noexcept;
    // Plays the sound of `event` (an rkui_sound_event value) of the nearest
    // element from `node` of the document in `slot` up to the root, with
    // the sound callback of the host. The walk stops before `stop`, a parent
    // of `node` or no_node. Gives true when an element had a sound.
    bool play_sound(rkui_sound_event event, std::uint32_t slot, NodeIndex node,
                    NodeIndex stop = no_node) noexcept;
    // Plays the hover sound of the elements that got :hover with the last
    // pointer move: from the new hover target up to the elements that also
    // held `before`, the hover target before the move.
    void play_hover_sound(const PointerTarget& before) noexcept;
    // pointer_move, with the hover sound only when `hover_sound` is true.
    bool move_pointer(float x_position, float y_position, bool hover_sound) noexcept;
    // The control that a click on `node` also clicks: the labeled control
    // of `node` when `node` is not in that control, else no_node.
    [[nodiscard]] static NodeIndex label_click_control(const Document& document,
                                                       NodeIndex node) noexcept;
    // The form control of the nearest label at or above `node`: the element
    // of its for attribute, or its first form control. no_node when there is
    // none.
    [[nodiscard]] static NodeIndex labeled_control(const Document& document,
                                                   NodeIndex node) noexcept;
    // Toggles the checkbox `node` of the document in `slot`, or writes the
    // other check to the host value of its data-value. Gives false when the
    // library cannot write it.
    bool toggle_checkbox(std::uint32_t slot, NodeIndex node) noexcept;
    // Calls the listeners of an event on `node` of the document in `slot`,
    // then the function of the nearest element with the handler attribute.
    void send_event(rkui_event_type type, HandlerEvent event, std::uint32_t slot,
                    NodeIndex node) noexcept;
    // send_event() for an element that more events follow: gives the
    // element in the tree after the calls, with no node when it is gone.
    PointerTarget track_event(rkui_event_type type, HandlerEvent event,
                              const PointerTarget& target) noexcept;
    // Starts to move the value of a range with the pointer, when `press` is
    // on an enabled range.
    void start_slide(const PointerTarget& press) noexcept;
    // Sets the value of the range that the pointer moves to the place of
    // the pointer along the drawn track, also under a transform, as in
    // Chrome.
    void slide() noexcept;
    // Sets the value of the range `node` of the document in `slot`, or writes
    // it to the host value of its data-value, and gives input. Gives the
    // range after the input listeners, with no node when the value did not
    // change or the range is gone.
    PointerTarget change_range(std::uint32_t slot, NodeIndex node, double value) noexcept;
    // Gives the text input `node` of the document in `slot` the text in
    // edit_text_ with its caret at `caret`.
    void change_input(std::uint32_t slot, NodeIndex node, std::uint32_t caret) noexcept;
    // The most bytes of text that the text input `node` of the document in
    // `slot` can have: the room of the host value of its data-value.
    [[nodiscard]] std::size_t control_text_room(std::uint32_t slot, NodeIndex node) const noexcept;
    // Ends the move of a range with the pointer: gives change when the value
    // is not the value before the press.
    void end_slide() noexcept;
    // Moves the value of the focused range one step up or down. Gives false
    // when the focus is not on a range.
    bool step_focused_range(bool upward) noexcept;
    // Writes a new value of the control `node` of the document in `slot` to
    // the host value of its data-value. Gives false, with one warning for
    // each control, when the library cannot write it.
    // `stored` gets the value that the host memory holds after the write.
    bool write_control(std::uint32_t slot, NodeIndex node, const rkui_value& value,
                       rkui_value* stored = nullptr) noexcept;
    // Calls the function of the handler attribute `call` of `node` in the
    // document in `slot`.
    // Reports an error when no function has its name, or when an argument
    // cannot find a name.
    void call_function(std::uint32_t slot, NodeIndex node,
                       const BindingPlan::HandlerCall& call) noexcept;

    // Calls `change` with the document, the source node and the document
    // slot of an element, and makes the next update bind its document
    // again. Gives the errors of find_source_element() for the handle.
    template <class Change>
    std::expected<void, Error> edit_element(std::uint64_t element, Change change) noexcept;

    // Calls `visit` with the handle of each element of a document that the
    // selector list `selector` matches, in document order, until `visit`
    // gives false.
    template <class Visit>
    std::expected<void, Error> visit_matches(std::uint64_t document, std::string_view selector,
                                             Visit visit) noexcept;

    // The details of a transition end or animation end event.
    struct EndDetails {
        std::string_view property;
        std::string_view animation;
        float elapsed = 0.0F;
    };
    // Calls the listeners of `type` of the source node `node` of the
    // document in `slot` and of its parents, for an event of the element
    // `target`. Gives true when it called a listener. Stops when a listener
    // unloads the document.
    bool dispatch(rkui_event_type type, std::uint32_t slot, NodeIndex node, std::uint64_t target,
                  const EndDetails& details) noexcept;
    // Runs the function of the handler attribute for `event` of the element
    // with the handle `target` or of its nearest parent that has one, when the
    // document of the slot still has the element generation `generation`.
    void run_handler(std::uint32_t slot, std::uint32_t generation, std::uint64_t target,
                     HandlerEvent event) noexcept;
    // Calls the listeners and the functions for each animation that came to
    // its end. When the host has no memory, it calls none and gives
    // Error::out_of_memory: the next update tries again.
    std::expected<void, Error> dispatch_animation_ends() noexcept;
    // Keeps a focus or blur event of the focused element for
    // dispatch_pending(). When the host has no memory, the event is lost.
    void add_pending(rkui_event_type type, std::uint32_t slot) noexcept;
    // Keeps an event for each transition that came to its end, for
    // dispatch_pending(). When the host has no memory, it keeps none and
    // gives Error::out_of_memory: the next update tries again.
    std::expected<void, Error> add_transition_ends() noexcept;
    // Calls the listeners of the waiting events, in order.
    void dispatch_pending() noexcept;
    // The parts of the public functions before dispatch_pending().
    std::expected<void, Error> update_frame() noexcept;
    bool press_or_release(std::uint32_t button, bool pressed) noexcept;
    bool move_focus_in(std::uint32_t direction) noexcept;
    // The data-for lists around a node, from the nearest one out: their item
    // counts, the place of the item with the node in each one, and their
    // number. A list deeper than the arrays counts as changed.
    static constexpr std::size_t max_list_depth = 8;
    struct ListSizes {
        std::array<std::uint32_t, max_list_depth> sizes{};
        std::array<std::uint32_t, max_list_depth> items{};
        std::uint32_t count = 0;
        bool overflow = false;
        bool operator==(const ListSizes&) const noexcept = default;
    };
    [[nodiscard]] static ListSizes list_sizes(const BoundTree& tree, NodeIndex node) noexcept;
    // `now`, the node of an element after a bind of `document`, or no_node when
    // the element is gone. A copy also counts as gone when the lists around it
    // are not as in `sizes` any more: its place can show another item.
    [[nodiscard]] static NodeIndex keep_item(const Document& document, NodeIndex now,
                                             const ListSizes& sizes) noexcept;
    // Moves the elements of the events and of the held presses to their nodes
    // after a bind of the document in `slot` with the result `change`.
    void remap_events(std::uint32_t slot, const Document& document,
                      Document::BindChange change) noexcept;
    // A press of the primary pointer button or of the accept key that is
    // held now.
    struct HeldPress {
        // The pressed element, or an empty target when it is gone (see
        // keep_item()). Then the end of the press gives no release and no
        // click.
        PointerTarget target;
        // The lists around the element at the press.
        ListSizes list_sizes{};
        // The press was not in a disabled form control, so it gives a press
        // event.
        bool enabled = false;
        // The press event went out, so the end of the press gives a release
        // event.
        bool sent = false;
        // Nothing stopped the click of the press.
        bool clicks = false;
    };
    // Gives a new press of the element of `target`, and plays its sound.
    HeldPress begin_press(const PointerTarget& target) noexcept;
    // Gives the press event of a press, once.
    void send_press(HeldPress& press) noexcept;
    // Gives the release event of a press that ended with the pointer on
    // `release`, and then its click.
    void end_press(const HeldPress& press, const PointerTarget& release) noexcept;
    // True when `node` is in a disabled form control, or is one: a press and
    // a click there do nothing.
    [[nodiscard]] static bool in_disabled_control(const Document& document,
                                                  NodeIndex node) noexcept;
    // An event whose listeners run now, for example a click. Each bind that
    // changes the nodes moves its target to the new node of the same
    // element, as for the pointer targets, so that the handler search after
    // the listeners starts at the right node. A copy keeps its place only
    // while the lists around it keep their item counts: a copy has no key,
    // so after a list change its place can show another item.
    struct EventFrame {
        PointerTarget target;
        // The element generation of the document slot at the event.
        std::uint32_t generation = 0;
        // The source node of the target, or of its nearest parent that is
        // not in a data-for copy, or no_node.
        NodeIndex outside_source = no_node;
        // For a target in a data-for copy: the item counts of the lists
        // around it, from the nearest one out (see list_sizes()), and true
        // when a copy on the way from the target to the nearest parent
        // outside the copies has a handler of the event.
        ListSizes list_sizes{};
        bool copy_handler = false;
        EventFrame* outer = nullptr;
    };
    EventFrame* events_ = nullptr;
    // A frame that follows `target`, which has a node, during host calls.
    [[nodiscard]] EventFrame follow(const PointerTarget& target) const noexcept;
    // The element of a frame after the host calls, with no node when it is
    // gone.
    [[nodiscard]] PointerTarget followed(const EventFrame& frame,
                                         std::uint32_t slot) const noexcept;
    // Calls the listeners of `type` for an event on the node `node` of the
    // document in `slot`, and gives the node where the handler search
    // starts after them: the same element in the tree of now, or, when it
    // is gone, its nearest parent that is still there. Gives no_node when
    // the document is gone, or when the target was in a data-for copy that
    // is gone and a copy on its way had the handler: then the one handler
    // of the event cannot run.
    NodeIndex dispatch_event(rkui_event_type type, std::uint32_t slot, NodeIndex node,
                             HandlerEvent event, bool* out_heard = nullptr) noexcept;
    // The handle of the element of a source node, which is not in a data-for
    // copy, of the document in `slot`.
    [[nodiscard]] std::uint64_t source_element_handle(std::uint32_t slot,
                                                      NodeIndex node) const noexcept;

    // The handle of a node of the bound tree of the document in `slot`.
    [[nodiscard]] std::uint64_t element_handle(std::uint32_t slot, NodeIndex node) const noexcept;

    // The bindings of the document in `slot`, for its expansion.
    struct BindingCall {
        Context* context = nullptr;
        std::uint32_t slot = 0;
        // True for the new tree of a reload, which goes into the slot after
        // the bindings: its element handles are for the next element
        // generation.
        bool next_tree = false;
    };
    [[nodiscard]] BindingHost binding_host(BindingCall& call) noexcept;
    static std::expected<rkui_value, NotFound>
    call_for_binding(void* user_data, std::string_view name, std::span<const rkui_value> arguments,
                     NodeIndex element) noexcept;
    static void end_binding_values(void* user_data) noexcept;
    // Gives the text of a data-l10n key from the lookup function of the
    // host, as a copy until end_binding_values().
    static std::expected<BindingHost::LocalizedText, NotFound>
    localize_for_binding(void* user_data, std::string_view key) noexcept;
    // Keeps a copy of a text result of a host function until
    // end_binding_values(), with U+FFFD for each bad byte.
    std::expected<std::string_view, Error> keep_call_text(std::string_view text) noexcept;
    // Reads the model values, as the host functions see them.
    std::expected<void, Error> read_models() noexcept;
    // Runs the bindings of each document that needs it. Gives true when a
    // document changed.
    std::expected<bool, Error> bind_documents() noexcept;
    // Moves the pointer targets of the document in `slot` to the nodes of its
    // new bound tree.
    void remap_targets(std::uint32_t slot, const Document& document) noexcept;
    // Computes the styles and boxes of the documents that need it.
    std::expected<void, Error> style_and_layout() noexcept;

    // A host function that the UI can call by its name.
    struct HostFunction {
        // The name, from the allocator.
        char* name;
        std::size_t name_size;
        rkui_function function;
        void* user_data;
        // A text result of the function in a binding was not valid UTF-8,
        // and a warning told the host.
        mutable bool reported_bad_text;
    };
    Array<HostFunction> functions_;
    // The registered function with the name, or null.
    [[nodiscard]] const HostFunction* find_function(std::string_view name) const noexcept;
    ModelStore models_;
    ListenerStore listeners_;
    bool busy_ = false;
    // Sets a busy flag until the end of a scope, and then gives it back the
    // value before the scope, so that a busy call can call another one.
    class BusyScope {
      public:
        explicit BusyScope(bool& busy) noexcept : busy_(busy), before_(busy) { busy_ = true; }
        ~BusyScope() { busy_ = before_; }
        BusyScope(const BusyScope&) = delete;
        BusyScope& operator=(const BusyScope&) = delete;
        BusyScope(BusyScope&&) = delete;
        BusyScope& operator=(BusyScope&&) = delete;

      private:
        bool& busy_;
        bool before_;
    };
    // Copies of the text results of host functions in binding expressions,
    // each in its own block so that the views of earlier results stay valid.
    Array<OwnedText> call_texts_;
    std::size_t call_texts_used_ = 0;
    // The lookup function for data-l10n text and its language.
    Localization localization_{host_.localization};
    // The last place of the pointer, while it is in the viewport.
    float pointer_x_ = 0.0F;
    float pointer_y_ = 0.0F;
    bool pointer_inside_ = false;

    // A host function call that runs now. A document that the function
    // unloads stays in memory until the call returns, because the call
    // points into it.
    struct CallFrame {
        Document* document;
        bool unloaded;
        CallFrame* outer;
    };
    CallFrame* calls_ = nullptr;

    // True when the pointer is over an element that the UI uses, or a press
    // that started on such an element is held.
    [[nodiscard]] bool pointer_or_press_used() const noexcept {
        return pointer_used_ || (buttons_held_ != 0 && press_used_);
    }

    // True when the element `node` of the document in `slot` can get the
    // focus now: it is focusable and has a box in the last update.
    [[nodiscard]] bool can_focus(std::uint32_t slot, NodeIndex node) const noexcept;
    // True when navigation can move the focus to the element: it can get
    // the focus and its tabindex is not negative.
    [[nodiscard]] bool can_navigate_to(std::uint32_t slot, NodeIndex node) const noexcept;
    // The viewport as a rectangle for spatial navigation.
    [[nodiscard]] NavRect viewport_rect() const noexcept {
        return {.left = 0.0F, .top = 0.0F, .right = viewport_.width, .bottom = viewport_.height};
    }
    // True when the focus is on an element of a loaded document.
    [[nodiscard]] bool has_focus() const noexcept { return focus_target_.slot != no_slot; }
    // Scrolls the scroll containers around the element of `target` so that
    // it shows (the focus moves of keys, gamepads and code).
    void scroll_into_view(const PointerTarget& target) noexcept;
    // Makes the next update scroll the focused element into view, after the
    // layout of its focus style.
    void show_focus_at_update() noexcept;
    // Moves the focus to `target`, or takes it away for an empty target.
    // Gives true when it changed.
    bool move_focus(const PointerTarget& target) noexcept;
    // Moves the focus with spatial navigation. Gives true when it moved.
    bool navigate_spatially(NavDirection direction) noexcept;
    // Gives the element that spatial navigation picks in the document in
    // `slot` from `origin`, without the focused element, or no_node.
    [[nodiscard]] NodeIndex pick_in_document(std::uint32_t slot, NavRect origin,
                                             NavDirection direction) const noexcept;
    // Moves the focus to the next or the previous element in focus order.
    // Gives true when it moved.
    bool navigate_in_order(bool forward) noexcept;
    // Gives the next (or the previous) element in focus order after `node`
    // in the document in `slot`, or the first (or the last) one for
    // no_node, or no_node when the document has none.
    [[nodiscard]] NodeIndex next_in_order(std::uint32_t slot, NodeIndex node,
                                          bool forward) const noexcept;
    // Gives the nearest element after (or before) `node` in document order
    // that navigation can move the focus to, or no_node.
    [[nodiscard]] NodeIndex next_in_document(std::uint32_t slot, NodeIndex node,
                                             bool forward) const noexcept;
    // Takes the focus away when its element cannot have it any more. Gives
    // true when it did: then the document needs a restyle.
    bool drop_lost_focus() noexcept;
    // Calls the data-on-back function of the element `node` of the document
    // in `slot`, or of its nearest parent with one. Gives true when it did.
    bool back_from(std::uint32_t slot, NodeIndex node) noexcept;
    // Gives the focus to the nearest element at or above the element of a
    // press, or takes it away when no element there can get it.
    void focus_on_press(const PointerTarget& press) noexcept;
    // Notes input from a key or the gamepad, for the focus ring.
    void note_key_input() noexcept;

    // The element with the focus.
    PointerTarget focus_target_;
    // The choices for the focus after a reload of the HTML file of the
    // document in `slot`, which the next update checks with the new boxes.
    struct ReloadFocus {
        std::uint32_t slot = no_slot;
        // The element with the id of the focused element.
        NodeIndex by_id = no_node;
        // The element at the place of the focused element in the tree, with
        // its tag name.
        NodeIndex by_place = no_node;
    };
    ReloadFocus reload_focus_;
    // Gives the focus to `target` with no events and no focus ring change.
    void set_focus_quietly(const PointerTarget& target) noexcept;
    // After the layout of a reloaded document: when its focused element
    // cannot have the focus, gives the focus to the next choice, and gives
    // the document its styles and boxes again. The element that got the
    // focus at the reload can have no box.
    std::expected<void, Error> settle_reload_focus() noexcept;
    // The last input was a pointer press. A focus move after a pointer
    // press shows no focus ring on a checkbox or a range. A focus move after
    // a key, the gamepad or no input shows it, as :focus-visible in Chrome.
    bool pointer_input_ = false;
    // The focused element shows its focus ring.
    bool focus_visible_ = false;
    // The handle and the source node of the focused element, for its blur
    // event after the bindings removed it.
    std::uint64_t focus_handle_ = 0;
    NodeIndex focus_source_ = no_node;
    // A focus or blur event that waits for the end of the call that caused
    // it, so that the listeners see the state after the call.
    struct PendingEvent {
        rkui_event_type type = RKUI_EVENT_CLICK;
        std::uint32_t slot = 0;
        // The element generation of the document slot at the event.
        std::uint32_t generation = 0;
        NodeIndex source = no_node;
        std::uint64_t target = 0;
        // The details of a transition end event.
        Property property = Property::font_size;
        float elapsed = 0.0F;
    };
    Array<PendingEvent> pending_events_;
    // The next event of pending_events_ that dispatch_pending() gives.
    std::size_t pending_head_ = 0;
    // The element with the :active of the accept key: it had the focus at
    // the press, the key is held, and nothing stopped its click.
    PointerTarget accept_target_;
    // The press of the accept key that is held now.
    HeldPress accept_press_;
    bool accept_held_ = false;
    // An element had the focus at the last press of the accept key.
    bool accept_used_ = false;
    // Takes the target and its :active away from a held accept key, so
    // that its release does not click. The release event still comes.
    void cancel_accept() noexcept;

    // The pointer is over an element that the UI uses.
    bool pointer_used_ = false;
    // The element with :hover that the pointer is over.
    PointerTarget hover_target_;
    // True when a scroll changed after the last update: the update finds the
    // hover again.
    bool scrolled_ = false;
    // True when a document got a new tree after the last update: the update
    // finds the hover again.
    bool reloaded_ = false;
    // Takes the listeners and the pointer targets, except the focus, from the
    // document in the slot `index`, whose tree goes.
    void forget_tree(std::uint32_t index) noexcept;
    // True when a focus move from keys, a gamepad or code waits for the next
    // update to scroll the focused element into view.
    bool show_focus_ = false;
    // The element that the first press of the buttons that are held now
    // started on, and if the UI used that press.
    PointerTarget press_target_;
    bool press_used_ = false;
    // The press of the primary button that is held now.
    HeldPress pointer_press_;
    // The range whose value the pointer moves while the primary button is
    // held.
    PointerTarget slide_target_;
    // The value of the range of slide_target_ before the press.
    double slide_start_ = 0.0;
    // One bit for each pointer button that is held now.
    std::uint32_t buttons_held_ = 0;
    // The text engine, made with the first font.
    TextEngine* text_engine_ = nullptr;
    Array<FontFile> font_files_;
    Array<ImageFile> images_;
    // The memory of the image decoder and of the decoded pixels.
    Array<std::max_align_t> image_work_;
    Array<unsigned char> image_pixels_;
    // The glyph atlas, made with the first glyph when the host has a
    // texture interface.
    GlyphAtlas* atlas_ = nullptr;
    // True when build_draw_list() cleared a full atlas.
    bool atlas_cleared_ = false;
    // A line of a run with text-overflow: ellipsis, during the draw of the
    // run: the glyphs that end after `cut` are hidden, and the ellipsis
    // starts at `ellipsis_x`. A line that fits has no cut.
    struct LineCut {
        float baseline;
        float cut;
        float ellipsis_x;
    };
    Array<LineCut> line_cuts_;
    Array<rkui_vertex> vertices_;
    Array<std::uint16_t> indices16_;
    Array<std::uint32_t> indices32_;
    Array<rkui_draw_command> commands_;
    // The new text of a text input during an edit.
    Array<char> edit_text_;
    // The clip rectangle of the quads that the paint adds now.
    bool clipped_ = false;
    rkui_rect clip_{};
    // The clip of the quads that a scissor cannot give, or RKUI_CLIP_NONE.
    rkui_command_clip shape_clip_{};
    // How much clip_ is wider than its clip on each side, for the soft edge
    // of the shape clip (clip_to()).
    float clip_margin_ = 0.0F;
    // The product of the opacity of the box that build_draw_list() paints
    // and of its parents.
    float opacity_ = 1.0F;
    // The element whose background color fills the viewport for the
    // document that build_draw_list() paints, or no_node.
    NodeIndex canvas_node_ = no_node;
    // The transform of the box that build_draw_list() paints: its own CSS
    // transform after the transforms of its parents.
    Affine transform_{};
    // The work space of the paint walk and the hit tests: one item for each
    // node of the largest document.
    Array<PaintLayer> layers_;
    Array<HitPoint> hit_points_;
    // The clip of the content of a box, for prepare_layer_states().
    struct ClipState {
        bool clipped = false;
        rkui_rect clip{};
        rkui_command_clip shape{};
        float margin = 0.0F;
    };
    // For each node of the document that paint draws: the index in
    // transforms_ of the transform of its parents and itself, the product of
    // its opacity and the opacity of its parents, the box that holds it in
    // the flow (its containing block), the box that holds absolute boxes in
    // it (itself or a parent), and the index in clip_states_ of the clip of
    // its content.
    Array<std::uint32_t> node_transforms_;
    Array<float> node_opacities_;
    Array<NodeIndex> node_holders_;
    Array<NodeIndex> holder_selves_;
    Array<std::uint32_t> node_clips_;
    Array<Affine> transforms_;
    Array<ClipState> clip_states_;
    // One for each command.
    Array<rkui_material_data> material_data_;
    // One for each command.
    Array<rkui_command_clip> clips_;
    Array<rkui_gradient_stop> gradient_stops_;
    // The opacity groups of the draw list, each after the groups in it.
    Array<rkui_draw_group> draw_groups_;
    // The parts of the content of the open groups.
    Array<GroupPart> group_parts_;
    // The open groups of the inline elements of the run that paints now.
    Array<InlineGroup> inline_groups_;
    // The number of groups between open_group() and close_group().
    std::uint32_t open_groups_ = 0;
    // The bytes of the pictures of draw_groups_.
    std::uint64_t group_bytes_ = 0;
    // True while the last of group_parts_ is a text that can get glyphs.
    bool text_part_open_ = false;
    bool group_limit_reported_ = false;
    // A group did not fit in the memory limit in this paint of a run.
    bool group_over_limit_ = false;
    // A quad that comes when commands_ has this size starts a new command.
    std::size_t command_barrier_ = 0;

    // The part of the draw list that a run painted in the last full build,
    // with the paint state before it. A part has whole commands: `valid` is
    // false when the run shared a command with a box before or after it, or
    // when it did not paint.
    struct RunPaint {
        NodeIndex container = no_node;
        bool valid = false;
        // The order of the paint of the runs of all documents.
        std::uint32_t sequence = 0;
        std::uint32_t command_begin = 0;
        std::uint32_t command_end = 0;
        std::uint32_t vertex_begin = 0;
        std::uint32_t vertex_end = 0;
        std::uint32_t index_begin = 0;
        std::uint32_t index_end = 0;
        Affine transform{};
        float opacity = 1.0F;
        bool clipped = false;
        rkui_rect clip{};
        rkui_command_clip shape_clip{};
        NodeIndex canvas_node = no_node;
        // The run has whole commands, but `valid` is false because it is in
        // an open group. close_group() makes it valid when it can.
        bool whole_commands = false;
        // The opacity of the element that has only this run in it and fades
        // without a picture, or 1.
        float group_opacity = 1.0F;
    };
    // The runs of the documents in draw order: the runs of the document at
    // place `order` of draw_order_ start at run_paint_starts_[order].
    Array<RunPaint> run_paints_;
    Array<std::uint32_t> run_paint_starts_;
    // The document whose runs build_draw_list() paints now, and its first
    // item in run_paints_.
    std::uint32_t run_paint_first_ = 0;
    std::uint32_t run_paint_sequence_ = 0;
    // The place in run_paints_ of the run that painted last.
    std::size_t last_run_paint_ = 0;
    // True when run_paints_ holds the parts of the current draw list.
    bool runs_kept_ = false;
    // True when a change from outside the documents (input, scroll, the
    // viewport, a new document, an animation) needs a full build of the
    // draw list.
    bool full_paint_ = true;
    // The work space of patch_run(): the draw list of one run.
    Array<rkui_vertex> patch_vertices_;
    Array<std::uint16_t> patch_indices16_;
    Array<std::uint32_t> patch_indices32_;
    Array<rkui_draw_command> patch_commands_;
    Array<rkui_material_data> patch_material_data_;
    Array<rkui_command_clip> patch_clips_;
    Array<rkui_gradient_stop> patch_gradient_stops_;
    Array<std::uint8_t> patch_marks_;

    // The debug overlay (src/core/debug_overlay.cpp): adds its commands
    // after the commands of all documents.
    std::expected<void, Error> paint_debug_overlay() noexcept;
    friend class DebugOverlay;
    std::uint32_t debug_overlay_ = 0;
};

} // namespace rakit::ui
