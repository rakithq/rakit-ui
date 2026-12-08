// The comparison benchmark for Rakit UI, through its C API and the SDL3 GPU
// backend.

#include "bench_commit.hpp"
#include "harness.hpp"
#include "screen_data.h"

#include <rakit_ui.h>
#include <rakit_ui_desktop.h>
#include <rakit_ui_sdl3_gpu.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void* allocate(void* /*user_data*/, std::size_t size, std::size_t alignment,
               rkui_memory_tag /*tag*/) {
    const std::size_t align = alignment < sizeof(void*) ? sizeof(void*) : alignment;
#if defined(_WIN32)
    return _aligned_malloc(size, align);
#else
    void* memory = nullptr;
    return posix_memalign(&memory, align, size) == 0 ? memory : nullptr;
#endif
}

void deallocate(void* /*user_data*/, void* memory, std::size_t /*size*/, std::size_t /*alignment*/,
                rkui_memory_tag /*tag*/) {
#if defined(_WIN32)
    _aligned_free(memory);
#else
    std::free(memory);
#endif
}

// The bound values of the settings screen, and the rows of the list.
struct Values {
    std::array<std::uint8_t, BENCH_SETTING_COUNT> flags{};
    std::array<float, BENCH_SETTING_COUNT> numbers{};
    std::array<std::array<char, 64>, BENCH_SETTING_COUNT> texts{};
    std::array<float, BENCH_SCORE_COUNT> ranks{};
    std::array<float, BENCH_SCORE_COUNT> levels{};
    std::array<float, BENCH_SCORE_COUNT> scores{};
    float score_count = BENCH_SCORE_COUNT;
};

std::uint32_t count_scores(void* /*user_data*/) {
    return BENCH_SCORE_COUNT;
}

rkui_binding make_binding(rkui_binding_type type, const void* data) {
    rkui_binding binding{};
    binding.struct_size = sizeof binding;
    binding.type = type;
    binding.data = data;
    return binding;
}

void bind_score(void* user_data, std::uint32_t index, rkui_item* item) {
    const auto* values = static_cast<const Values*>(user_data);
    const rkui_binding rank = make_binding(RKUI_BINDING_FLOAT, &values->ranks[index]);
    const rkui_binding name = make_binding(RKUI_BINDING_STRING, bench_scores[index].name);
    const rkui_binding level = make_binding(RKUI_BINDING_FLOAT, &values->levels[index]);
    const rkui_binding score = make_binding(RKUI_BINDING_FLOAT, &values->scores[index]);
    rkui_item_bind(item, "rank", 4, &rank);
    rkui_item_bind(item, "name", 4, &name);
    rkui_item_bind(item, "level", 5, &level);
    rkui_item_bind(item, "score", 5, &score);
}

class RakitLibrary final : public rakit::bench::Library {
  public:
    // The renderer is made before the load timer starts, as the render
    // interfaces of the other libraries are.
    explicit RakitLibrary(const rakit::bench::Gpu& gpu) : gpu_(gpu) {
        if (rkui_sdl3_gpu_renderer_create(gpu_.device, gpu_.format, &renderer_) != RKUI_OK ||
            rkui_sdl3_gpu_renderer_get_texture_interface(renderer_, &textures_) != RKUI_OK) {
            rkui_sdl3_gpu_renderer_destroy(renderer_);
            renderer_ = nullptr;
        }
    }

    ~RakitLibrary() override {
        // The context uses the textures of the renderer: it goes first.
        rkui_context_destroy(context_);
        rkui_sdl3_gpu_renderer_destroy(renderer_);
    }

    [[nodiscard]] std::string version() const override {
        const std::uint32_t version = rkui_get_version();
        return std::to_string(RKUI_VERSION_GET_MAJOR(version)) + "." +
               std::to_string(RKUI_VERSION_GET_MINOR(version)) + "." +
               std::to_string(RKUI_VERSION_GET_PATCH(version)) + " " + RAKIT_BENCH_COMMIT;
    }

    bool load(const rakit::bench::Screen& screen, const std::string& folder) override {
        if (renderer_ == nullptr) {
            return false;
        }
        rkui_context_desc desc{};
        desc.struct_size = sizeof desc;
        desc.version = RKUI_VERSION;
        desc.allocator = rkui_allocator{nullptr, allocate, deallocate};
        desc.textures = textures_;
        if (rkui_desktop_get_file_interface(&desc.files) != RKUI_OK ||
            rkui_context_create(&desc, &context_) != RKUI_OK) {
            return false;
        }
        rkui_viewport viewport{};
        viewport.struct_size = sizeof viewport;
        viewport.width = static_cast<float>(gpu_.width);
        viewport.height = static_cast<float>(gpu_.height);
        viewport.pixel_ratio = 1.0F;
        if (rkui_set_viewport(context_, &viewport) != RKUI_OK || !bind_models()) {
            return false;
        }
        const std::string path = folder + "/" + std::string(screen.name) + ".html";
        rkui_document document = 0;
        return rkui_document_load(context_, path.c_str(), path.size(), &document) == RKUI_OK;
    }

    void pointer_move(float x, float y) override {
        std::uint32_t used = 0;
        rkui_pointer_move(context_, x, y, &used);
    }

    void wheel(float x, float y, float delta_y) override {
        std::uint32_t used = 0;
        rkui_pointer_move(context_, x, y, &used);
        rkui_pointer_wheel(context_, 0.0F, delta_y, &used);
    }

    void update(double seconds) override {
        draw_list_ = rkui_draw_list{};
        draw_list_.struct_size = sizeof draw_list_;
        if (rkui_update(context_, static_cast<float>(seconds)) != RKUI_OK ||
            rkui_render(context_, &draw_list_) != RKUI_OK) {
            std::fputs("rakit: update failed\n", stderr);
            std::exit(1);
        }
    }

    void draw(SDL_GPUCommandBuffer* command_buffer, SDL_GPUTexture* target) override {
        rkui_sdl3_gpu_renderer_upload(renderer_, command_buffer, &draw_list_);
        SDL_GPUColorTargetInfo color{};
        color.texture = target;
        color.load_op = SDL_GPU_LOADOP_LOAD;
        color.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(command_buffer, &color, 1, nullptr);
        rkui_sdl3_gpu_renderer_draw(renderer_, command_buffer, pass, gpu_.width, gpu_.height);
        SDL_EndGPURenderPass(pass);
    }

  private:
    bool bind_models() {
        rkui_model settings = 0;
        rkui_model scores = 0;
        if (rkui_model_create(context_, "settings", 8, &settings) != RKUI_OK ||
            rkui_model_create(context_, "scores", 6, &scores) != RKUI_OK) {
            return false;
        }
        for (std::size_t index = 0; index < BENCH_SETTING_COUNT; ++index) {
            const bench_setting& setting = bench_settings[index];
            rkui_binding binding{};
            if (setting.kind == 0) {
                values_.flags[index] = setting.number != 0.0F ? 1 : 0;
                binding = make_binding(RKUI_BINDING_BOOLEAN, &values_.flags[index]);
            } else if (setting.kind == 1) {
                values_.numbers[index] = setting.number;
                binding = make_binding(RKUI_BINDING_FLOAT, &values_.numbers[index]);
            } else {
                std::snprintf(values_.texts[index].data(), values_.texts[index].size(), "%s",
                              setting.text);
                binding = make_binding(RKUI_BINDING_STRING, values_.texts[index].data());
                binding.capacity = values_.texts[index].size();
            }
            // As in RmlUi, the host tells the library when a value changes,
            // so an update does not read each value.
            binding.flags = RKUI_BINDING_WRITABLE | RKUI_BINDING_MANUAL;
            const std::string name = setting.name;
            if (rkui_model_bind(context_, settings, name.c_str(), name.size(), &binding) !=
                RKUI_OK) {
                return false;
            }
        }
        for (std::size_t index = 0; index < BENCH_SCORE_COUNT; ++index) {
            values_.ranks[index] = static_cast<float>(index + 1);
            values_.levels[index] = static_cast<float>(bench_scores[index].level);
            values_.scores[index] = static_cast<float>(bench_scores[index].score);
        }
        rkui_binding list{};
        list.struct_size = sizeof list;
        list.type = RKUI_BINDING_LIST;
        list.flags = RKUI_BINDING_MANUAL;
        list.list = rkui_list{&values_, count_scores, bind_score};
        rkui_binding count = make_binding(RKUI_BINDING_FLOAT, &values_.score_count);
        count.flags = RKUI_BINDING_MANUAL;
        return rkui_model_bind(context_, scores, "rows", 4, &list) == RKUI_OK &&
               rkui_model_bind(context_, scores, "count", 5, &count) == RKUI_OK;
    }

    rakit::bench::Gpu gpu_;
    rkui_sdl3_gpu_renderer* renderer_ = nullptr;
    rkui_texture_interface textures_{};
    rkui_context* context_ = nullptr;
    rkui_draw_list draw_list_{};
    Values values_;
};

std::unique_ptr<rakit::bench::Library> make_library(const rakit::bench::Gpu& gpu) {
    return std::make_unique<RakitLibrary>(gpu);
}

} // namespace

int main(int argc, char** argv) {
    return rakit::bench::run(argc, argv, "rakit", make_library);
}
