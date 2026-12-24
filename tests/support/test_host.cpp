#include "test_host.hpp"

#include "rakit_ui.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rakit::test {
namespace {

// Each block starts with a header, so that a deallocation can be checked
// with no other memory.
struct BlockHeader {
    std::uint64_t magic;
    void* base;
    std::size_t size;
    std::size_t alignment;
    rkui_memory_tag tag;
};

constexpr std::uint64_t live_magic = 0x52414b49544c4956U;  // "RAKITLIV"
constexpr std::uint64_t freed_magic = 0x52414b4954465245U; // "RAKITFRE"

bool is_power_of_two(std::size_t value) noexcept {
    return value != 0 && (value & (value - 1)) == 0;
}

// The header in front of a block. A block with exact alignment can start up
// to alignof(BlockHeader) - 1 bytes after the end of its header.
BlockHeader* header_of(const void* memory) noexcept {
    const std::uintptr_t start = reinterpret_cast<std::uintptr_t>(memory) - sizeof(BlockHeader);
    return reinterpret_cast<BlockHeader*>(start & ~(std::uintptr_t{alignof(BlockHeader)} - 1));
}

} // namespace

CountingAllocator::~CountingAllocator() {
    if (live_allocations_ != 0) {
        std::fprintf(stderr, "CountingAllocator: %zu allocations (%zu bytes) not released\n",
                     live_allocations_, live_bytes_);
    }
}

rkui_allocator CountingAllocator::interface() noexcept {
    return rkui_allocator{
        .user_data = this,
        .allocate = &CountingAllocator::allocate,
        .deallocate = &CountingAllocator::deallocate,
    };
}

std::size_t CountingAllocator::live_allocations(rkui_memory_tag tag) const noexcept {
    return tag < live_allocations_by_tag_.size() ? live_allocations_by_tag_[tag] : 0;
}

std::size_t CountingAllocator::live_bytes(rkui_memory_tag tag) const noexcept {
    return tag < live_bytes_by_tag_.size() ? live_bytes_by_tag_[tag] : 0;
}

std::size_t CountingAllocator::peak_bytes(rkui_memory_tag tag) const noexcept {
    return tag < peak_bytes_by_tag_.size() ? peak_bytes_by_tag_[tag] : 0;
}

void CountingAllocator::fail_after(std::size_t count) noexcept {
    fail_enabled_ = true;
    allocations_before_failure_ = count;
}

void* CountingAllocator::allocate(void* user_data, std::size_t size, std::size_t alignment,
                                  rkui_memory_tag tag) noexcept {
    auto* self = static_cast<CountingAllocator*>(user_data);
    if (!is_power_of_two(alignment) || tag >= self->live_allocations_by_tag_.size()) {
        ++self->errors_;
        return nullptr;
    }
    if (self->fail_enabled_) {
        if (self->allocations_before_failure_ == 0) {
            return nullptr;
        }
        --self->allocations_before_failure_;
    }
    // With exact alignment, a block for a small alignment is at an address
    // that has only that alignment, as a host allocator can give it.
    const std::size_t offset =
        self->exact_alignment_ && alignment < alignof(BlockHeader) ? alignment : 0;
    alignment = std::max(alignment, alignof(BlockHeader));
    // Room for the header in front of the block, plus room to align.
    const std::size_t total = size + sizeof(BlockHeader) + alignment + offset;
    void* base = std::malloc(total);
    if (base == nullptr) {
        return nullptr;
    }
    const auto first = reinterpret_cast<std::uintptr_t>(base) + sizeof(BlockHeader);
    const std::uintptr_t aligned = (first + (alignment - 1)) & ~(std::uintptr_t{alignment} - 1);
    void* memory = reinterpret_cast<void*>(aligned + offset);
    *header_of(memory) = BlockHeader{
        .magic = live_magic,
        .base = base,
        .size = size,
        .alignment = alignment,
        .tag = tag,
    };

    // Fill the block with a pattern, so that a read of memory that the
    // library did not write gives a visible value and not zero.
    std::memset(memory, uninitialized_byte, size);
    ++self->live_allocations_;
    ++self->live_allocations_by_tag_[tag];
    self->live_bytes_ += size;
    self->live_bytes_by_tag_[tag] += size;
    self->peak_bytes_by_tag_[tag] =
        std::max(self->peak_bytes_by_tag_[tag], self->live_bytes_by_tag_[tag]);
    ++self->total_allocations_;
    return memory;
}

void CountingAllocator::deallocate(void* user_data, void* memory, std::size_t size,
                                   std::size_t alignment, rkui_memory_tag tag) noexcept {
    auto* self = static_cast<CountingAllocator*>(user_data);
    if (memory == nullptr) {
        ++self->errors_;
        return;
    }
    BlockHeader* header = header_of(memory);
    alignment = std::max(alignment, alignof(BlockHeader));
    if (header->magic != live_magic || header->size != size || header->alignment != alignment ||
        header->tag != tag) {
        ++self->errors_;
        return;
    }
    header->magic = freed_magic;
    --self->live_allocations_;
    --self->live_allocations_by_tag_[tag];
    self->live_bytes_ -= size;
    self->live_bytes_by_tag_[tag] -= size;
    std::free(header->base);
}

void MemoryFiles::add(std::string path, std::string text) {
    files_[std::move(path)] = std::move(text);
}

void MemoryFiles::remove(std::string_view path) {
    if (const auto found = files_.find(path); found != files_.end()) {
        files_.erase(found);
    }
}

rkui_file_interface MemoryFiles::interface() noexcept {
    return rkui_file_interface{
        .user_data = this,
        .load = &MemoryFiles::load,
        .release = &MemoryFiles::release,
    };
}

std::size_t MemoryFiles::loads(std::string_view path) const {
    const auto found = loads_.find(path);
    return found == loads_.end() ? 0 : found->second;
}

rkui_result MemoryFiles::load(void* user_data, const char* path, std::size_t path_length,
                              const void** out_data, std::size_t* out_size) noexcept {
    auto* self = static_cast<MemoryFiles*>(user_data);
    const auto file = self->files_.find(std::string_view(path, path_length));
    if (file == self->files_.end()) {
        return RKUI_ERROR_FILE_READ;
    }
    *out_data = file->second.data();
    *out_size = file->second.size();
    ++self->live_files_;
    ++self->loads_[file->first];
    return RKUI_OK;
}

void MemoryFiles::release(void* user_data, const void* data, std::size_t size) noexcept {
    auto* self = static_cast<MemoryFiles*>(user_data);
    for (const auto& [path, text] : self->files_) {
        if (text.data() == data && text.size() == size && self->live_files_ > 0) {
            --self->live_files_;
            return;
        }
    }
    ++self->errors_;
}

rkui_diagnostic_callback DiagnosticsRecorder::interface() noexcept {
    return rkui_diagnostic_callback{.user_data = this, .report = &DiagnosticsRecorder::report};
}

std::string DiagnosticsRecorder::text() const {
    std::string text;
    for (const std::string& line : lines_) {
        text += line;
        text += '\n';
    }
    return text;
}

void DiagnosticsRecorder::report(void* user_data, const rkui_diagnostic* diagnostic) noexcept {
    auto* self = static_cast<DiagnosticsRecorder*>(user_data);
    std::string line = diagnostic->severity == RKUI_SEVERITY_ERROR ? "error " : "warning ";
    line.append(diagnostic->file, diagnostic->file_length);
    line += ':' + std::to_string(diagnostic->line) + ':' + std::to_string(diagnostic->column) + ' ';
    line.append(diagnostic->message, diagnostic->message_length);
    self->lines_.push_back(std::move(line));
}

rkui_texture_interface FakeTextures::interface() noexcept {
    return rkui_texture_interface{
        .user_data = this,
        .create = &FakeTextures::create,
        .update = &FakeTextures::update,
        .destroy = &FakeTextures::destroy,
    };
}

std::size_t FakeTextures::bytes_per_pixel(rkui_texture_format format) noexcept {
    constexpr std::size_t rgba = 4;
    return format == RKUI_TEXTURE_FORMAT_RGBA8 ? rgba : 1;
}

rkui_result FakeTextures::create(void* user_data, std::uint32_t width, std::uint32_t height,
                                 rkui_texture_format format, std::uint64_t* out_texture) noexcept {
    auto* self = static_cast<FakeTextures*>(user_data);
    if (self->fail_create_) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    if ((format != RKUI_TEXTURE_FORMAT_R8 && format != RKUI_TEXTURE_FORMAT_RGBA8) || width == 0 ||
        height == 0) {
        ++self->errors_;
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    const std::uint64_t handle = self->next_handle_++;
    self->textures_[handle] = Texture{
        .width = width,
        .height = height,
        .format = format,
        .pixels =
            std::vector<unsigned char>(std::size_t{width} * height * bytes_per_pixel(format), 0),
    };
    ++self->created_;
    *out_texture = handle;
    return RKUI_OK;
}

void FakeTextures::update(void* user_data, std::uint64_t texture, std::uint32_t left,
                          std::uint32_t top, std::uint32_t width, std::uint32_t height,
                          const void* data, std::size_t row_pitch) noexcept {
    auto* self = static_cast<FakeTextures*>(user_data);
    ++self->updates_;
    const auto found = self->textures_.find(texture);
    if (found == self->textures_.end() || data == nullptr) {
        ++self->errors_;
        return;
    }
    Texture& target = found->second;
    const std::size_t pixel = bytes_per_pixel(target.format);
    if (row_pitch < width * pixel || std::uint64_t{left} + width > target.width ||
        std::uint64_t{top} + height > target.height) {
        ++self->errors_;
        return;
    }
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (std::uint32_t row = 0; row < height; ++row) {
        std::memcpy(&target.pixels[((std::size_t{top + row} * target.width) + left) * pixel],
                    bytes + (row * row_pitch), width * pixel);
    }
}

void FakeTextures::destroy(void* user_data, std::uint64_t texture) noexcept {
    auto* self = static_cast<FakeTextures*>(user_data);
    if (self->textures_.erase(texture) == 0) {
        ++self->errors_;
        return;
    }
    ++self->destroyed_;
}

rkui_context_desc TestHost::context_desc() noexcept {
    rkui_context_desc desc;
    std::memset(&desc, 0, sizeof(desc));
    desc.struct_size = sizeof(rkui_context_desc);
    desc.version = RKUI_VERSION;
    desc.allocator = allocator.interface();
    desc.files = files.interface();
    desc.diagnostics = diagnostics.interface();
    desc.textures = renderer_textures != nullptr ? *renderer_textures : textures.interface();
    desc.localization = localization;
    desc.sounds = sounds;
    desc.group_memory_limit = group_memory_limit;
    desc.index_size = index_size;
    return desc;
}

} // namespace rakit::test
