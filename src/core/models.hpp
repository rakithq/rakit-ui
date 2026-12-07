#pragma once

#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>

namespace rakit::ui {

class ListState;

// Gets a warning about a model value, which has no place in a file.
struct WarningSink {
    void* user_data;
    void (*warn)(void* user_data, std::string_view message) noexcept;
};

// A text that a binding owns, in memory from the host allocator. It keeps
// its memory when it gets a shorter text.
struct OwnedText {
    char* data;
    std::size_t size;
    std::size_t capacity;

    [[nodiscard]] std::string_view view() const noexcept { return {data, size}; }
};

// The values of a list binding, as the library read them last.
class ListValues {
  public:
    explicit ListValues(const HostAllocator& allocator) noexcept;

    [[nodiscard]] std::uint32_t count() const noexcept { return count_; }
    // The number of items that the host gave, also the items after the
    // limit.
    [[nodiscard]] std::uint32_t host_count() const noexcept { return host_count_; }
    // The value with the name `name` of the item at `index`, or null. An
    // empty name is the item itself.
    [[nodiscard]] const rkui_value* find(std::uint32_t index, std::string_view name) const noexcept;

  private:
    friend class ListState;

    // A value of an item. The name and a text value are at offsets in
    // `text_`, so that the text can grow while the host binds.
    struct Field {
        std::uint32_t name_offset;
        std::uint32_t name_size;
        std::uint32_t text_offset;
        rkui_value value;
    };

    // Points the text values into `text_`, after it stops growing.
    void fix_text() noexcept;
    void clear() noexcept;
    [[nodiscard]] bool same_as(const ListValues& other) const noexcept;

    Array<Field> fields_;
    Array<char> text_;
    // The first field of each item, and the end of the last item.
    Array<std::uint32_t> item_starts_;
    std::uint32_t count_ = 0;
    std::uint32_t host_count_ = 0;
};

// One named value of a model: the host binding and the value that the
// library read last.
struct Binding {
    OwnedText name;
    rkui_binding host;
    // The last value. A text value points into `text`.
    rkui_value value;
    OwnedText text;
    // The bits of the last float, so that an unchanged float needs no new
    // shortest text.
    std::uint32_t float_bits;
    // The library reads the value at the next update.
    bool dirty;
    // The last text was not valid UTF-8, and a warning told the host.
    bool reported_bad_text;
    // The list values, for a list binding.
    ListState* list;
};

// A data model: named values of the host.
class Model {
  public:
    Model(const HostAllocator& allocator, OwnedText name) noexcept;
    ~Model();
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;
    Model(Model&&) = delete;
    Model& operator=(Model&&) = delete;

    [[nodiscard]] std::string_view name() const noexcept { return name_.view(); }
    // The last value of a binding that is not a list, or null.
    [[nodiscard]] const rkui_value* find_value(std::string_view name) const noexcept;
    // The last values of a list binding, or null.
    [[nodiscard]] const ListValues* find_list(std::string_view name) const noexcept;

  private:
    friend class ModelStore;

    // Binds, replaces or (with null) removes a value. Gives true when the
    // model changed.
    std::expected<bool, Error> bind(std::string_view name, const rkui_binding* binding) noexcept;
    [[nodiscard]] Binding* find(std::string_view name) noexcept;
    [[nodiscard]] const Binding* find(std::string_view name) const noexcept;
    void release(Binding& binding) noexcept;

    HostAllocator allocator_;
    OwnedText name_;
    Array<Binding> bindings_;
};

// How a write of a form control to a host value ended.
enum class WriteResult : std::uint8_t {
    written,
    // The model or the value is not bound.
    not_found,
    // The binding does not have RKUI_BINDING_WRITABLE.
    not_writable,
    // A text for a binding that is not a string, or a number or a boolean
    // for a string binding.
    wrong_type,
};

// The data models of a context.
class ModelStore {
  public:
    // The most items of a list. A list with more shows only these.
    static constexpr std::uint32_t max_items = 10'000;

    explicit ModelStore(const HostAllocator& allocator) noexcept
        : allocator_(allocator), slots_(allocator, RKUI_MEMORY_TAG_BINDING) {}
    ~ModelStore();
    ModelStore(const ModelStore&) = delete;
    ModelStore& operator=(const ModelStore&) = delete;
    ModelStore(ModelStore&&) = delete;
    ModelStore& operator=(ModelStore&&) = delete;

    // Makes a model. `tag` goes into the handle, so that a handle of
    // another context or of a document does not find the model.
    // Gives Error::invalid_argument when a model has the name.
    std::expected<std::uint64_t, Error> create(std::string_view name, std::uint16_t tag) noexcept;
    std::expected<void, Error> destroy(std::uint64_t handle, std::uint16_t tag) noexcept;
    // Binds, replaces or (with null) removes a value. `binding` is a full
    // binding that the C API checked.
    std::expected<void, Error> bind(std::uint64_t handle, std::uint16_t tag, std::string_view name,
                                    const rkui_binding* binding) noexcept;
    // Marks one binding, or all bindings for an empty name, for the next
    // read.
    std::expected<void, Error> mark_dirty(std::uint64_t handle, std::uint16_t tag,
                                          std::string_view name) noexcept;

    // Reads the values of all bindings that need it. The library calls it
    // at each update, before the documents read the values. `warn` gets a
    // message for a text that is not valid UTF-8.
    std::expected<void, Error> read(const WarningSink& warn) noexcept;

    // Writes `value` to the host value with the name `name` in the model
    // `model`, so that the next update reads it. `stored` gets the value
    // that the host memory holds then, for example the int32 nearest to a
    // number.
    WriteResult write(std::string_view model, std::string_view name, const rkui_value& value,
                      rkui_value* stored = nullptr) noexcept;
    // The most bytes of text that write() can give the host value: the
    // capacity minus the zero for a text with RKUI_BINDING_WRITABLE, else no
    // limit.
    [[nodiscard]] std::size_t text_room(std::string_view model,
                                        std::string_view name) const noexcept;

    // Changes each time a model, a binding or a value changes.
    [[nodiscard]] std::uint64_t version() const noexcept { return version_; }

    // The model with the name `name`, or null.
    [[nodiscard]] const Model* find(std::string_view name) const noexcept;

  private:
    struct Slot {
        Model* model;
        std::uint32_t generation;
    };

    [[nodiscard]] Model* model_of(std::uint64_t handle, std::uint16_t tag) noexcept;
    // The model with the name `name`, or null.
    [[nodiscard]] Model* model_named(std::string_view name) const noexcept;
    std::expected<void, Error> read(const Model& model, Binding& binding,
                                    const WarningSink& warn) noexcept;

    // Copies the host text of a string binding into the binding, with U+FFFD
    // for bad bytes, and points `value` at the copy. Gives false when the
    // text did not change.
    std::expected<bool, Error> copy_host_text(const Model& model, Binding& binding,
                                              rkui_value& value, const WarningSink& warn) noexcept;

    HostAllocator allocator_;
    Array<Slot> slots_;
    std::uint64_t version_ = 0;
};

// The size of `text` after the change of each byte that does not start a
// valid UTF-8 form to U+FFFD.
std::size_t valid_utf8_size(std::string_view text) noexcept;
// Copies `text` to `out`, which has room for valid_utf8_size(text) bytes,
// with U+FFFD for each bad byte.
void copy_valid_utf8(std::string_view text, char* out) noexcept;

// Reads the host value of a binding that is not a list. A float becomes the
// double of its shortest decimal text. A text points into the host memory.
rkui_value read_host_value(const rkui_binding& binding) noexcept;

} // namespace rakit::ui

// The items of a list during its bind_item function: the C API type.
struct rkui_item {
    rakit::ui::ListState* list;
};

namespace rakit::ui {

// Adds a value to the item that the host binds now (rkui_item_bind). Gives
// Error::invalid_argument after the bind_item call of the item returned.
std::expected<void, Error> add_item_value(const rkui_item& item, std::string_view name,
                                          const rkui_binding& binding) noexcept;

} // namespace rakit::ui
