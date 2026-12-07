#include "core/models.hpp"

#include "core/array.hpp"
#include "core/decimal.hpp"
#include "core/diagnostics.hpp"
#include "core/error.hpp"
#include "core/expression.hpp"
#include "core/host_allocator.hpp"
#include "core/source_cursor.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

// A model handle has the generation of its slot in bits 32 to 63, the tag
// in bits 16 to 31 and the slot index plus one in bits 0 to 15.
constexpr unsigned generation_shift = 32;
constexpr unsigned tag_shift = 16;
constexpr std::uint64_t index_mask = 0xFFFFU;
constexpr std::uint64_t tag_mask = 0xFFFFU;

// The UTF-8 form of U+FFFD, for each byte of a text that is not valid UTF-8.
constexpr std::string_view replacement_character = "\xEF\xBF\xBD";

std::expected<OwnedText, Error> copy_text(const HostAllocator& allocator,
                                          std::string_view text) noexcept {
    if (text.empty()) {
        return OwnedText{.data = nullptr, .size = 0, .capacity = 0};
    }
    const std::expected<char*, Error> data =
        allocator.allocate_array<char>(text.size(), RKUI_MEMORY_TAG_BINDING);
    if (!data) {
        return std::unexpected(data.error());
    }
    text.copy(*data, text.size());
    return OwnedText{.data = *data, .size = text.size(), .capacity = text.size()};
}

void release_text(const HostAllocator& allocator, OwnedText& text) noexcept {
    if (text.data != nullptr) {
        allocator.deallocate_array(text.data, text.capacity, RKUI_MEMORY_TAG_BINDING);
    }
    text = OwnedText{.data = nullptr, .size = 0, .capacity = 0};
}

// The host text of a string binding: the bytes before the zero.
std::string_view host_text(const void* data) noexcept {
    return {static_cast<const char*>(data)};
}

// Calls `add` with the parts of `text`, with U+FFFD for each byte that does
// not start a valid UTF-8 form. Gives false when `add` does.
template <class Add> bool for_each_valid_part(std::string_view text, Add add) noexcept {
    while (!text.empty()) {
        const std::size_t bad = first_invalid_utf8(text);
        if (bad == std::string_view::npos) {
            return add(text);
        }
        if (!add(text.substr(0, bad)) || !add(replacement_character)) {
            return false;
        }
        text.remove_prefix(bad + 1);
    }
    return true;
}

// True when a value did not change. Numbers compare by their bits, so that
// NaN does not change at each read.
bool unchanged(const rkui_value& left, const rkui_value& right) noexcept {
    if (left.type == RKUI_VALUE_NUMBER && right.type == RKUI_VALUE_NUMBER) {
        return std::bit_cast<std::uint64_t>(left.number) ==
               std::bit_cast<std::uint64_t>(right.number);
    }
    return same_value(left, right);
}

// The size of a text after the change of each bad byte to U+FFFD.
std::size_t valid_size(std::string_view text) noexcept {
    std::size_t size = 0;
    for_each_valid_part(text, [&size](std::string_view part) noexcept {
        size += part.size();
        return true;
    });
    return size;
}

// True when `valid` is `text` after the change of each bad byte to U+FFFD.
bool same_valid_text(std::string_view text, std::string_view valid) noexcept {
    std::size_t offset = 0;
    const bool same = for_each_valid_part(text, [&](std::string_view part) noexcept {
        if (valid.substr(offset, part.size()) != part) {
            return false;
        }
        offset += part.size();
        return true;
    });
    return same && offset == valid.size();
}

} // namespace

std::size_t valid_utf8_size(std::string_view text) noexcept {
    return valid_size(text);
}

void copy_valid_utf8(std::string_view text, char* out) noexcept {
    std::size_t offset = 0;
    for_each_valid_part(text, [&](std::string_view part) noexcept {
        part.copy(out + offset, part.size());
        offset += part.size();
        return true;
    });
}

rkui_value read_host_value(const rkui_binding& binding) noexcept {
    switch (binding.type) {
    case RKUI_BINDING_INT32: {
        std::int32_t value = 0;
        std::memcpy(&value, binding.data, sizeof(value));
        return number_value(value);
    }
    case RKUI_BINDING_FLOAT: {
        float value = 0.0F;
        std::memcpy(&value, binding.data, sizeof(value));
        return number_value(shortest_float_value(value));
    }
    case RKUI_BINDING_DOUBLE: {
        double value = 0.0;
        std::memcpy(&value, binding.data, sizeof(value));
        return number_value(value);
    }
    case RKUI_BINDING_BOOLEAN:
        return boolean_value(*static_cast<const unsigned char*>(binding.data) != 0);
    default:
        return string_value(host_text(binding.data));
    }
}

// The values of a list during a read: the values of the last read, and the
// values that the host binds now.
class ListState {
  public:
    ListState(const HostAllocator& allocator, const rkui_list& list) noexcept
        : list_(list), current_(allocator), next_(allocator) {}

    [[nodiscard]] const ListValues& values() const noexcept { return current_; }
    void set_list(const rkui_list& list) noexcept { list_ = list; }

    // Calls the functions of the host and gives true when the values
    // changed.
    std::expected<bool, Error> read(const WarningSink& warn, std::string_view name) noexcept {
        next_.clear();
        failed_ = false;
        bad_text_ = false;
        const std::uint32_t host_count = list_.count(list_.user_data);
        const std::uint32_t count = std::min(host_count, ModelStore::max_items);
        next_.host_count_ = host_count;
        if (!next_.item_starts_.reserve(std::size_t{count} + 1)) {
            return std::unexpected(Error::out_of_memory);
        }
        for (std::uint32_t index = 0; index < count; ++index) {
            next_.item_starts_.push_back_within_capacity(
                static_cast<std::uint32_t>(next_.fields_.size()));
            active_ = true;
            list_.bind_item(list_.user_data, index, &item_);
            active_ = false;
        }
        next_.item_starts_.push_back_within_capacity(
            static_cast<std::uint32_t>(next_.fields_.size()));
        next_.count_ = count;
        if (failed_) {
            return std::unexpected(Error::out_of_memory);
        }
        next_.fix_text();
        if (bad_text_ && !reported_) {
            warn.warn(warn.user_data,
                      MessageBuilder()
                          .append("a text of an item of the list '")
                          .append(name)
                          .append("' is not valid UTF-8: each bad byte shows as U+FFFD")
                          .view());
        }
        reported_ = bad_text_;
        if (next_.same_as(current_)) {
            return false;
        }
        std::swap(current_, next_);
        return true;
    }

    // Adds a value to the item that the host binds now.
    std::expected<void, Error> add(std::string_view name, const rkui_binding& binding) noexcept {
        if (!active_) {
            return std::unexpected(Error::invalid_argument);
        }
        const auto name_offset = static_cast<std::uint32_t>(next_.text_.size());
        if (!next_.text_.append(std::span<const char>(name.data(), name.size()))) {
            failed_ = true;
            return std::unexpected(Error::out_of_memory);
        }
        rkui_value value = read_host_value(binding);
        const auto text_offset = static_cast<std::uint32_t>(next_.text_.size());
        if (value.type == RKUI_VALUE_STRING) {
            const std::string_view text = string_of(value);
            bad_text_ = bad_text_ || first_invalid_utf8(text) != std::string_view::npos;
            const bool added = for_each_valid_part(text, [this](std::string_view part) noexcept {
                return next_.text_.append(std::span<const char>(part.data(), part.size()))
                    .has_value();
            });
            if (!added) {
                failed_ = true;
                return std::unexpected(Error::out_of_memory);
            }
            value.string = nullptr;
            value.string_length = next_.text_.size() - text_offset;
        }
        if (!next_.fields_.push_back(ListValues::Field{
                .name_offset = name_offset,
                .name_size = static_cast<std::uint32_t>(name.size()),
                .text_offset = text_offset,
                .value = value,
            })) {
            failed_ = true;
            return std::unexpected(Error::out_of_memory);
        }
        return {};
    }

  private:
    rkui_list list_;
    ListValues current_;
    ListValues next_;
    // The item for bind_item. A pointer that the host keeps after the call
    // stays safe while the list exists: then add() fails.
    rkui_item item_{.list = this};
    // True during a call to bind_item: only then can the host add values.
    bool active_ = false;
    // An add failed for want of memory during this read.
    bool failed_ = false;
    // A text of this read, or of the last read, was not valid UTF-8.
    bool bad_text_ = false;
    bool reported_ = false;
};

std::expected<void, Error> add_item_value(const rkui_item& item, std::string_view name,
                                          const rkui_binding& binding) noexcept {
    return item.list->add(name, binding);
}

ListValues::ListValues(const HostAllocator& allocator) noexcept
    : fields_(allocator, RKUI_MEMORY_TAG_BINDING), text_(allocator, RKUI_MEMORY_TAG_BINDING),
      item_starts_(allocator, RKUI_MEMORY_TAG_BINDING) {}

const rkui_value* ListValues::find(std::uint32_t index, std::string_view name) const noexcept {
    if (index >= count_) {
        return nullptr;
    }
    // The last value with the name wins, as a second bind replaces the
    // first.
    for (std::uint32_t field = item_starts_[index + 1]; field-- > item_starts_[index];) {
        const Field& found = fields_[field];
        if (std::string_view(text_.data() + found.name_offset, found.name_size) == name) {
            return &found.value;
        }
    }
    return nullptr;
}

void ListValues::fix_text() noexcept {
    for (Field& field : fields_.span()) {
        if (field.value.type == RKUI_VALUE_STRING) {
            field.value.string = text_.data() + field.text_offset;
        }
    }
}

void ListValues::clear() noexcept {
    fields_.clear();
    text_.clear();
    item_starts_.clear();
    count_ = 0;
    host_count_ = 0;
}

bool ListValues::same_as(const ListValues& other) const noexcept {
    // The host count matters only for the limit warning, which the next
    // expansion gives when the shown items change.
    if (count_ != other.count_ || fields_.size() != other.fields_.size() ||
        item_starts_.size() != other.item_starts_.size()) {
        return false;
    }
    for (std::size_t index = 0; index < item_starts_.size(); ++index) {
        if (item_starts_[index] != other.item_starts_[index]) {
            return false;
        }
    }
    for (std::size_t index = 0; index < fields_.size(); ++index) {
        const Field& mine = fields_[index];
        const Field& theirs = other.fields_[index];
        if (std::string_view(text_.data() + mine.name_offset, mine.name_size) !=
                std::string_view(other.text_.data() + theirs.name_offset, theirs.name_size) ||
            !unchanged(mine.value, theirs.value)) {
            return false;
        }
    }
    return true;
}

Model::Model(const HostAllocator& allocator, OwnedText name) noexcept
    : allocator_(allocator), name_(name), bindings_(allocator, RKUI_MEMORY_TAG_BINDING) {}

Model::~Model() {
    for (Binding& binding : bindings_.span()) {
        release(binding);
    }
    release_text(allocator_, name_);
}

void Model::release(Binding& binding) noexcept {
    release_text(allocator_, binding.name);
    release_text(allocator_, binding.text);
    if (binding.list != nullptr) {
        allocator_.destroy(binding.list, RKUI_MEMORY_TAG_BINDING);
        binding.list = nullptr;
    }
}

Binding* Model::find(std::string_view name) noexcept {
    for (Binding& binding : bindings_.span()) {
        if (binding.name.view() == name) {
            return &binding;
        }
    }
    return nullptr;
}

const Binding* Model::find(std::string_view name) const noexcept {
    for (const Binding& binding : bindings_.span()) {
        if (binding.name.view() == name) {
            return &binding;
        }
    }
    return nullptr;
}

const rkui_value* Model::find_value(std::string_view name) const noexcept {
    const Binding* binding = find(name);
    return binding == nullptr || binding->list != nullptr ? nullptr : &binding->value;
}

const ListValues* Model::find_list(std::string_view name) const noexcept {
    const Binding* binding = find(name);
    return binding == nullptr || binding->list == nullptr ? nullptr : &binding->list->values();
}

ModelStore::~ModelStore() {
    for (const Slot& slot : slots_.span()) {
        if (slot.model != nullptr) {
            allocator_.destroy(slot.model, RKUI_MEMORY_TAG_BINDING);
        }
    }
}

Model* ModelStore::model_of(std::uint64_t handle, std::uint16_t tag) noexcept {
    const std::uint64_t index_plus_one = handle & index_mask;
    if (((handle >> tag_shift) & tag_mask) != tag || index_plus_one == 0 ||
        index_plus_one > slots_.size()) {
        return nullptr;
    }
    const Slot& slot = slots_[index_plus_one - 1];
    if (slot.model == nullptr ||
        slot.generation != static_cast<std::uint32_t>(handle >> generation_shift)) {
        return nullptr;
    }
    return slot.model;
}

const Model* ModelStore::find(std::string_view name) const noexcept {
    for (const Slot& slot : slots_.span()) {
        if (slot.model != nullptr && slot.model->name() == name) {
            return slot.model;
        }
    }
    return nullptr;
}

std::expected<std::uint64_t, Error> ModelStore::create(std::string_view name,
                                                       std::uint16_t tag) noexcept {
    if (find(name) != nullptr) {
        return std::unexpected(Error::invalid_argument);
    }
    std::size_t index = 0;
    while (index < slots_.size() && slots_[index].model != nullptr) {
        ++index;
    }
    if (index == slots_.size()) {
        // The handle has 16 bits for the slot index plus one.
        if (index == index_mask) {
            return std::unexpected(Error::out_of_memory);
        }
        if (!slots_.push_back(Slot{.model = nullptr, .generation = 1})) {
            return std::unexpected(Error::out_of_memory);
        }
    }
    std::expected<OwnedText, Error> copy = copy_text(allocator_, name);
    if (!copy) {
        return std::unexpected(copy.error());
    }
    const std::expected<Model*, Error> model =
        allocator_.create<Model>(RKUI_MEMORY_TAG_BINDING, allocator_, *copy);
    if (!model) {
        release_text(allocator_, *copy);
        return std::unexpected(model.error());
    }
    slots_[index].model = *model;
    ++version_;
    return (std::uint64_t{slots_[index].generation} << generation_shift) |
           (std::uint64_t{tag} << tag_shift) | (index + 1);
}

std::expected<void, Error> ModelStore::destroy(std::uint64_t handle, std::uint16_t tag) noexcept {
    Model* model = model_of(handle, tag);
    if (model == nullptr) {
        return std::unexpected(Error::invalid_handle);
    }
    Slot& slot = slots_[(handle & index_mask) - 1];
    allocator_.destroy(model, RKUI_MEMORY_TAG_BINDING);
    slot.model = nullptr;
    // Generation 0 is never used, so a handle with 0 bits never matches.
    slot.generation =
        slot.generation == std::numeric_limits<std::uint32_t>::max() ? 1 : slot.generation + 1;
    ++version_;
    return {};
}

std::expected<void, Error> ModelStore::bind(std::uint64_t handle, std::uint16_t tag,
                                            std::string_view name,
                                            const rkui_binding* binding) noexcept {
    Model* model = model_of(handle, tag);
    if (model == nullptr) {
        return std::unexpected(Error::invalid_handle);
    }
    const std::expected<bool, Error> changed = model->bind(name, binding);
    if (!changed) {
        return std::unexpected(changed.error());
    }
    if (*changed) {
        ++version_;
    }
    return {};
}

std::expected<bool, Error> Model::bind(std::string_view name,
                                       const rkui_binding* binding) noexcept {
    Binding* existing = find(name);
    if (binding == nullptr) {
        if (existing == nullptr) {
            return false;
        }
        release(*existing);
        *existing = bindings_[bindings_.size() - 1];
        bindings_.truncate(bindings_.size() - 1);
        return true;
    }
    const bool is_list = binding->type == RKUI_BINDING_LIST;
    if (existing != nullptr && (existing->list != nullptr) == is_list) {
        existing->host = *binding;
        existing->dirty = true;
        if (is_list) {
            existing->list->set_list(binding->list);
        }
        return true;
    }
    if (!bindings_.reserve_one_more()) {
        return std::unexpected(Error::out_of_memory);
    }
    std::expected<OwnedText, Error> copy = copy_text(allocator_, name);
    if (!copy) {
        return std::unexpected(copy.error());
    }
    ListState* list = nullptr;
    if (is_list) {
        const std::expected<ListState*, Error> made =
            allocator_.create<ListState>(RKUI_MEMORY_TAG_BINDING, allocator_, binding->list);
        if (!made) {
            release_text(allocator_, *copy);
            return std::unexpected(made.error());
        }
        list = *made;
    }
    const Binding added{
        .name = *copy,
        .host = *binding,
        .value = boolean_value(false),
        .text = OwnedText{.data = nullptr, .size = 0, .capacity = 0},
        .float_bits = 0,
        .dirty = true,
        .reported_bad_text = false,
        .list = list,
    };
    if (existing != nullptr) {
        // A list replaces a value, or a value a list.
        release(*existing);
        *existing = added;
    } else {
        bindings_.push_back_within_capacity(added);
    }
    return true;
}

std::expected<void, Error> ModelStore::mark_dirty(std::uint64_t handle, std::uint16_t tag,
                                                  std::string_view name) noexcept {
    Model* model = model_of(handle, tag);
    if (model == nullptr) {
        return std::unexpected(Error::invalid_handle);
    }
    if (name.empty()) {
        for (Binding& binding : model->bindings_.span()) {
            binding.dirty = true;
        }
        return {};
    }
    Binding* binding = model->find(name);
    if (binding == nullptr) {
        return std::unexpected(Error::invalid_argument);
    }
    binding->dirty = true;
    return {};
}

std::size_t ModelStore::text_room(std::string_view model, std::string_view name) const noexcept {
    const Model* found = find(model);
    const Binding* binding = found == nullptr ? nullptr : found->find(name);
    if (binding == nullptr || binding->host.type != RKUI_BINDING_STRING ||
        (binding->host.flags & RKUI_BINDING_WRITABLE) == 0) {
        return std::numeric_limits<std::size_t>::max();
    }
    return binding->host.capacity - 1;
}

namespace {

// A warning sink for a text that the library wrote: it is valid UTF-8.
void ignore_warning(void* /*user_data*/, std::string_view /*message*/) noexcept {}

} // namespace

WriteResult ModelStore::write(std::string_view model, std::string_view name,
                              const rkui_value& value, rkui_value* stored) noexcept {
    Model* found = nullptr;
    for (const Slot& slot : slots_.span()) {
        if (slot.model != nullptr && slot.model->name() == model) {
            found = slot.model;
        }
    }
    Binding* binding = found == nullptr ? nullptr : found->find(name);
    if (binding == nullptr || binding->list != nullptr) {
        return WriteResult::not_found;
    }
    if ((binding->host.flags & RKUI_BINDING_WRITABLE) == 0) {
        return WriteResult::not_writable;
    }
    if ((binding->host.type == RKUI_BINDING_STRING) != (value.type == RKUI_VALUE_STRING)) {
        return WriteResult::wrong_type;
    }
    // The C API takes a pointer to const, but the host gave
    // RKUI_BINDING_WRITABLE.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): see above.
    void* data = const_cast<void*>(binding->host.data);
    double number = value.number;
    if (value.type == RKUI_VALUE_BOOLEAN) {
        number = value.boolean != 0 ? 1.0 : 0.0;
    }
    // NaN is not a value of a control.
    if (number != number) {
        return WriteResult::wrong_type;
    }
    switch (binding->host.type) {
    case RKUI_BINDING_BOOLEAN:
        *static_cast<unsigned char*>(data) = is_truthy(value) ? 1 : 0;
        break;
    case RKUI_BINDING_INT32: {
        // The nearest integer, with halves away from 0, in the int32 range.
        constexpr double low = -2147483648.0;
        constexpr double high = 2147483647.0;
        const double clamped = std::clamp(number, low, high);
        const std::int32_t whole = static_cast<std::int32_t>(
            clamped < 0.0 ? std::max(clamped - 0.5, low) : std::min(clamped + 0.5, high));
        std::memcpy(data, &whole, sizeof(whole));
        break;
    }
    case RKUI_BINDING_FLOAT: {
        constexpr auto largest = static_cast<double>(std::numeric_limits<float>::max());
        const auto single = static_cast<float>(std::clamp(number, -largest, largest));
        std::memcpy(data, &single, sizeof(single));
        break;
    }
    case RKUI_BINDING_DOUBLE:
        std::memcpy(data, &number, sizeof(number));
        break;
    case RKUI_BINDING_STRING: {
        // The caller keeps the text in text_room().
        const std::string_view text = string_of(value);
        text.copy(static_cast<char*>(data), text.size());
        static_cast<char*>(data)[text.size()] = '\0';
        break;
    }
    default:
        return WriteResult::not_found;
    }
    // Bindings and events read the new value before the next update. The
    // dirty flag makes the next read count a change, so that the documents
    // bind again.
    rkui_value written = read_host_value(binding->host);
    if (written.type != RKUI_VALUE_STRING ||
        copy_host_text(*found, *binding, written,
                       WarningSink{.user_data = nullptr, .warn = &ignore_warning})
            .value_or(false)) {
        binding->value = written;
    }
    if (stored != nullptr) {
        *stored = binding->value;
    }
    binding->dirty = true;
    return WriteResult::written;
}

std::expected<void, Error> ModelStore::read(const WarningSink& warn) noexcept {
    for (const Slot& slot : slots_.span()) {
        if (slot.model == nullptr) {
            continue;
        }
        for (Binding& binding : slot.model->bindings_.span()) {
            if (!binding.dirty && (binding.host.flags & RKUI_BINDING_MANUAL) != 0) {
                continue;
            }
            if (const std::expected<void, Error> done = read(*slot.model, binding, warn); !done) {
                return done;
            }
        }
    }
    return {};
}

std::expected<bool, Error> ModelStore::copy_host_text(const Model& model, Binding& binding,
                                                      rkui_value& value,
                                                      const WarningSink& warn) noexcept {
    const std::string_view text = string_of(value);
    const bool bad = first_invalid_utf8(text) != std::string_view::npos;
    if (bad && !binding.dirty && same_valid_text(text, binding.text.view())) {
        return false;
    }
    if (!bad && binding.value.type == RKUI_VALUE_STRING && !binding.dirty &&
        text == binding.text.view()) {
        return false;
    }
    const std::size_t size = valid_size(text);
    if (size > binding.text.capacity) {
        const std::expected<char*, Error> data =
            allocator_.allocate_array<char>(size, RKUI_MEMORY_TAG_BINDING);
        if (!data) {
            return std::unexpected(data.error());
        }
        release_text(allocator_, binding.text);
        binding.text = OwnedText{.data = *data, .size = 0, .capacity = size};
    }
    std::size_t offset = 0;
    for_each_valid_part(text, [&](std::string_view part) noexcept {
        part.copy(binding.text.data + offset, part.size());
        offset += part.size();
        return true;
    });
    binding.text.size = offset;
    value = string_value(binding.text.view());
    if (bad && !binding.reported_bad_text) {
        warn.warn(warn.user_data, MessageBuilder()
                                      .append("the text of '")
                                      .append(binding.name.view())
                                      .append("' in the model '")
                                      .append(model.name())
                                      .append("' is not valid UTF-8: each bad byte shows as "
                                              "U+FFFD")
                                      .view());
    }
    binding.reported_bad_text = bad;
    return true;
}

std::expected<void, Error> ModelStore::read(const Model& model, Binding& binding,
                                            const WarningSink& warn) noexcept {
    if (binding.list != nullptr) {
        const std::expected<bool, Error> changed = binding.list->read(warn, binding.name.view());
        if (!changed) {
            return std::unexpected(changed.error());
        }
        binding.dirty = false;
        if (*changed) {
            ++version_;
        }
        return {};
    }
    if (binding.host.type == RKUI_BINDING_FLOAT && !binding.dirty) {
        // The shortest text of a float costs more than a compare of its bits.
        std::uint32_t bits = 0;
        std::memcpy(&bits, binding.host.data, sizeof(bits));
        if (bits == binding.float_bits) {
            return {};
        }
    }
    rkui_value value = read_host_value(binding.host);
    if (binding.host.type == RKUI_BINDING_FLOAT) {
        std::memcpy(&binding.float_bits, binding.host.data, sizeof(binding.float_bits));
    }
    if (value.type == RKUI_VALUE_STRING) {
        const std::expected<bool, Error> copied = copy_host_text(model, binding, value, warn);
        if (!copied) {
            return std::unexpected(copied.error());
        }
        if (!*copied) {
            return {};
        }
    }
    // A text that got past copy_host_text() changed. Its old value pointed
    // into the same memory, so a compare would see no change.
    const bool changed =
        binding.dirty || value.type == RKUI_VALUE_STRING || !unchanged(value, binding.value);
    binding.value = value;
    binding.dirty = false;
    if (changed) {
        ++version_;
    }
    return {};
}

} // namespace rakit::ui
