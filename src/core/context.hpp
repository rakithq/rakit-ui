#pragma once

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/document.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>

namespace rakit::ui {

// The host callbacks of a context, other than the allocator. A field with
// null functions means that the host does not give it.
struct HostInterfaces {
    rkui_file_interface files;
    rkui_diagnostic_callback diagnostics;
    // The size of each index of the draw list: 2 or 4.
    std::uint32_t index_size = 2;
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
    Context(const HostAllocator& allocator, const HostInterfaces& host) noexcept
        : allocator_(allocator), host_(host), documents_(allocator, RKUI_MEMORY_TAG_CONTEXT),
          draw_order_(allocator, RKUI_MEMORY_TAG_CONTEXT),
          vertices_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          indices16_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          indices32_(allocator, RKUI_MEMORY_TAG_DRAW_LIST),
          commands_(allocator, RKUI_MEMORY_TAG_DRAW_LIST) {}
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

    // Moves the frame forward. When a document changed, computes the boxes
    // and makes a new draw list. Gives Error::out_of_memory when the host
    // has no memory; the next update tries again.
    std::expected<void, Error> update(float delta_time) noexcept;

    // Gives the draw list of the last update. `changed` is true when it is
    // different from the draw list of the last call.
    void render(rkui_draw_list& out) noexcept;

    // Sends a diagnostic about `file` to the host callback.
    void report(std::string_view file, const Diagnostic& diagnostic) const noexcept;

  private:
    // A place for one document. The generation changes each time the place
    // gets free, so that an old handle does not find a new document.
    struct DocumentSlot {
        Document* document;
        std::uint32_t generation;
    };

    // The bytes of a file from the host file interface, which the context
    // must give back with release().
    struct FileData {
        const void* data;
        std::size_t size;
    };

    [[nodiscard]] std::expected<FileData, Error> read_file(std::string_view path) const noexcept;
    DocumentSlot* find_slot(std::uint64_t handle) noexcept;
    void clear_draw_list() noexcept;
    std::expected<void, Error> build_draw_list() noexcept;
    std::expected<void, Error> add_rectangle(const Box& box, Color color) noexcept;

    HostAllocator allocator_;
    HostInterfaces host_;
    Array<DocumentSlot> documents_;
    // The slot indices of the loaded documents in load order. A document
    // loaded later draws over the documents before it.
    Array<std::uint32_t> draw_order_;
    // A document was loaded or unloaded after the last update.
    bool dirty_ = false;
    // The draw list changed after the last render.
    bool draw_list_changed_ = false;
    Array<rkui_vertex> vertices_;
    Array<std::uint16_t> indices16_;
    Array<std::uint32_t> indices32_;
    Array<rkui_draw_command> commands_;
};

} // namespace rakit::ui
