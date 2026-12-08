#include "harness.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#if defined(_WIN32)
// The CEF build settings give these two on the command line.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// psapi.h needs windows.h first.
#include <psapi.h>
#else
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace rakit::bench {
namespace {

constexpr std::uint32_t screen_width = 1280;
constexpr std::uint32_t screen_height = 720;
// Each frame advances the UI by the same time, so that each library shows
// the same animation, at any speed.
constexpr double frame_seconds = 1.0 / 60.0;
// The pointer moves to the next point of the path after this many frames:
// long enough for a 0.2 s transition to run, short enough that one always
// runs.
constexpr int frames_per_hover = 15;
// The wheel turns this many px each frame, and turns back after this many
// frames.
constexpr float wheel_step = 8.0F;
constexpr int frames_per_scroll_turn = 120;

// The menu buttons, then the news cards.
constexpr std::array menu_path = {
    Point{200, 240}, Point{200, 304}, Point{200, 368},  Point{200, 432},  Point{200, 496},
    Point{200, 560}, Point{200, 624}, Point{1000, 420}, Point{1000, 520},
};
// Rows of the settings panel.
constexpr std::array settings_path = {
    Point{400, 180}, Point{400, 224}, Point{400, 268}, Point{400, 312}, Point{400, 356},
    Point{400, 400}, Point{400, 444}, Point{400, 488}, Point{400, 532}, Point{400, 576},
};
// Rows of the list.
constexpr std::array list_path = {
    Point{500, 120}, Point{500, 200}, Point{500, 280}, Point{500, 360},
    Point{500, 440}, Point{500, 520}, Point{500, 600}, Point{500, 680},
};
// Lines of the inner panels.
constexpr std::array nested_path = {
    Point{500, 160}, Point{500, 220}, Point{500, 300}, Point{500, 380},
    Point{500, 460}, Point{500, 540}, Point{500, 620},
};

constexpr std::array screens = {
    Screen{.name = "menu", .hover_path = menu_path, .scroll_point = {640, 360}},
    Screen{.name = "settings", .hover_path = settings_path, .scroll_point = {640, 400}},
    Screen{.name = "list", .hover_path = list_path, .scroll_point = {640, 400}},
    // The wheel turns over the outer panel, between two inner panels.
    Screen{.name = "nested", .hover_path = nested_path, .scroll_point = {1100, 400}},
};

double now_ms() noexcept {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double, std::milli>(clock::now().time_since_epoch()).count();
}

// Resident memory of the process now and at its peak, in bytes.
struct Memory {
    double now = 0;
    double peak = 0;
};

Memory read_memory() noexcept {
    Memory memory;
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof counters) != 0) {
        memory.now = static_cast<double>(counters.WorkingSetSize);
        memory.peak = static_cast<double>(counters.PeakWorkingSetSize);
    }
#else
    if (std::FILE* file = std::fopen("/proc/self/statm", "r"); file != nullptr) {
        long pages = 0;
        long resident = 0;
        if (std::fscanf(file, "%ld %ld", &pages, &resident) == 2) {
            memory.now = static_cast<double>(resident) * static_cast<double>(sysconf(_SC_PAGESIZE));
        }
        std::fclose(file);
    }
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        // Linux gives kilobytes.
        memory.peak = static_cast<double>(usage.ru_maxrss) * 1024.0;
    }
#endif
    return memory;
}

struct Stats {
    double median = 0;
    double p99 = 0;
};

Stats stats_of(std::vector<double> values) {
    if (values.empty()) {
        return {};
    }
    std::ranges::sort(values);
    const auto at = [&values](double fraction) {
        const auto index =
            static_cast<std::size_t>(fraction * static_cast<double>(values.size() - 1));
        return values[index];
    };
    return Stats{.median = at(0.5), .p99 = at(0.99)};
}

struct Options {
    std::string screen;
    std::string folder;
    std::string screenshot;
    int warmup = 120;
    int frames = 1000;
};

bool parse(int argc, char** argv, Options& options) {
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument = argv[index];
        const bool has_value = index + 1 < argc;
        if (argument == "--screen" && has_value) {
            options.screen = argv[++index];
        } else if (argument == "--folder" && has_value) {
            options.folder = argv[++index];
        } else if (argument == "--screenshot" && has_value) {
            options.screenshot = argv[++index];
        } else if (argument == "--frames" && has_value) {
            options.frames = std::atoi(argv[++index]);
        } else if (argument == "--warmup" && has_value) {
            options.warmup = std::atoi(argv[++index]);
        } else {
            return false;
        }
    }
    return !options.screen.empty() && !options.folder.empty() && options.frames > 0 &&
           options.warmup >= 0;
}

class Window {
  public:
    bool open(std::string_view title) {
        // All native libraries use the same GPU API.
        SDL_SetHint(SDL_HINT_GPU_DRIVER, "vulkan");
        if (!SDL_Init(SDL_INIT_VIDEO)) {
            return fail("cannot start SDL");
        }
        gpu_.device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
        if (gpu_.device == nullptr) {
            return fail("cannot make the GPU device");
        }
        const std::string name(title);
        gpu_.window = SDL_CreateWindow(name.c_str(), screen_width, screen_height, 0);
        if (gpu_.window == nullptr || !SDL_ClaimWindowForGPUDevice(gpu_.device, gpu_.window)) {
            return fail("cannot open the window");
        }
        // No vsync: present at once. Mailbox is the next choice, as it also
        // does not wait.
        SDL_GPUPresentMode mode = SDL_GPU_PRESENTMODE_IMMEDIATE;
        if (!SDL_WindowSupportsGPUPresentMode(gpu_.device, gpu_.window, mode)) {
            mode = SDL_GPU_PRESENTMODE_MAILBOX;
        }
        if (!SDL_SetGPUSwapchainParameters(gpu_.device, gpu_.window,
                                           SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode)) {
            return fail("cannot turn off vsync");
        }
        present_mode_ = mode == SDL_GPU_PRESENTMODE_IMMEDIATE ? "immediate" : "mailbox";
        gpu_.format = SDL_GetGPUSwapchainTextureFormat(gpu_.device, gpu_.window);
        gpu_.width = screen_width;
        gpu_.height = screen_height;
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = gpu_.format;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = screen_width;
        info.height = screen_height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        target_ = SDL_CreateGPUTexture(gpu_.device, &info);
        if (target_ == nullptr) {
            return fail("cannot make the color texture");
        }
        return true;
    }

    void close() {
        if (gpu_.device != nullptr) {
            SDL_WaitForGPUIdle(gpu_.device);
            SDL_ReleaseGPUTexture(gpu_.device, target_);
            if (gpu_.window != nullptr) {
                SDL_ReleaseWindowFromGPUDevice(gpu_.device, gpu_.window);
            }
            SDL_DestroyWindow(gpu_.window);
            SDL_DestroyGPUDevice(gpu_.device);
        }
        SDL_Quit();
    }

    [[nodiscard]] const Gpu& gpu() const noexcept { return gpu_; }
    [[nodiscard]] std::string_view present_mode() const noexcept { return present_mode_; }
    // The CPU time of the draw call of the library in the last frame.
    [[nodiscard]] double draw_ms() const noexcept { return draw_ms_; }

    // Clears the color texture, lets the library draw into it, copies it to
    // the window and presents it.
    bool frame(Library& library) {
        SDL_PumpEvents();
        SDL_GPUCommandBuffer* command_buffer = SDL_AcquireGPUCommandBuffer(gpu_.device);
        if (command_buffer == nullptr) {
            return fail("cannot get a command buffer");
        }
        clear(command_buffer);
        const double draw_start = now_ms();
        library.draw(command_buffer, target_);
        draw_ms_ = now_ms() - draw_start;
        SDL_GPUTexture* swapchain = nullptr;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        if (!SDL_WaitAndAcquireGPUSwapchainTexture(command_buffer, gpu_.window, &swapchain, &width,
                                                   &height)) {
            SDL_CancelGPUCommandBuffer(command_buffer);
            return fail("cannot get the swapchain texture");
        }
        if (swapchain != nullptr) {
            SDL_GPUBlitInfo blit{};
            blit.source.texture = target_;
            blit.source.w = screen_width;
            blit.source.h = screen_height;
            blit.destination.texture = swapchain;
            blit.destination.w = width;
            blit.destination.h = height;
            blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
            blit.filter = SDL_GPU_FILTER_NEAREST;
            SDL_BlitGPUTexture(command_buffer, &blit);
        }
        return SDL_SubmitGPUCommandBuffer(command_buffer) || fail("cannot submit");
    }

    // Saves the color texture as a BMP file.
    bool save(const std::string& file) {
        const std::uint32_t pitch = screen_width * 4;
        SDL_GPUTransferBufferCreateInfo transfer_info{};
        transfer_info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
        transfer_info.size = pitch * screen_height;
        SDL_GPUTransferBuffer* transfer = SDL_CreateGPUTransferBuffer(gpu_.device, &transfer_info);
        SDL_GPUCommandBuffer* command_buffer = SDL_AcquireGPUCommandBuffer(gpu_.device);
        if (transfer == nullptr || command_buffer == nullptr) {
            return fail("cannot download the texture");
        }
        SDL_GPUCopyPass* copy_pass = SDL_BeginGPUCopyPass(command_buffer);
        SDL_GPUTextureRegion region{};
        region.texture = target_;
        region.w = screen_width;
        region.h = screen_height;
        region.d = 1;
        SDL_GPUTextureTransferInfo destination{};
        destination.transfer_buffer = transfer;
        SDL_DownloadFromGPUTexture(copy_pass, &region, &destination);
        SDL_EndGPUCopyPass(copy_pass);
        SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(command_buffer);
        bool saved = false;
        if (fence != nullptr) {
            SDL_WaitForGPUFences(gpu_.device, true, &fence, 1);
            SDL_ReleaseGPUFence(gpu_.device, fence);
            void* pixels = SDL_MapGPUTransferBuffer(gpu_.device, transfer, false);
            const SDL_PixelFormat format = gpu_.format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM
                                               ? SDL_PIXELFORMAT_BGRA32
                                               : SDL_PIXELFORMAT_RGBA32;
            SDL_Surface* surface = SDL_CreateSurfaceFrom(static_cast<int>(screen_width),
                                                         static_cast<int>(screen_height), format,
                                                         pixels, static_cast<int>(pitch));
            saved = surface != nullptr && SDL_SaveBMP(surface, file.c_str());
            SDL_DestroySurface(surface);
            SDL_UnmapGPUTransferBuffer(gpu_.device, transfer);
        }
        SDL_ReleaseGPUTransferBuffer(gpu_.device, transfer);
        return saved || fail("cannot save the screenshot");
    }

  private:
    void clear(SDL_GPUCommandBuffer* command_buffer) {
        SDL_GPUColorTargetInfo color{};
        color.texture = target_;
        color.load_op = SDL_GPU_LOADOP_CLEAR;
        color.store_op = SDL_GPU_STOREOP_STORE;
        color.clear_color = SDL_FColor{0.0F, 0.0F, 0.0F, 1.0F};
        SDL_EndGPURenderPass(SDL_BeginGPURenderPass(command_buffer, &color, 1, nullptr));
    }

    static bool fail(const char* what) {
        std::fprintf(stderr, "%s: %s\n", what, SDL_GetError());
        return false;
    }

    Gpu gpu_;
    SDL_GPUTexture* target_ = nullptr;
    std::string_view present_mode_;
    double draw_ms_ = 0;
};

struct Phase {
    std::vector<double> cpu;
    std::vector<double> frame;
};

std::string json_text(std::string_view text) {
    std::string out = "\"";
    for (const char character : text) {
        if (character == '"' || character == '\\') {
            out += '\\';
        }
        if (static_cast<unsigned char>(character) >= 0x20) {
            out += character;
        }
    }
    return out + "\"";
}

void print_phase(std::string& out, std::string_view name, const Phase& phase) {
    const Stats cpu = stats_of(phase.cpu);
    const Stats frame = stats_of(phase.frame);
    std::array<char, 256> text{};
    std::snprintf(text.data(), text.size(),
                  ",\"%.*s\":{\"cpu_median_ms\":%.4f,\"cpu_p99_ms\":%.4f,"
                  "\"frame_median_ms\":%.4f,\"frame_p99_ms\":%.4f}",
                  static_cast<int>(name.size()), name.data(), cpu.median, cpu.p99, frame.median,
                  frame.p99);
    out += text.data();
}

std::string device_property(SDL_GPUDevice* device, const char* name) {
    const char* value = SDL_GetStringProperty(SDL_GetGPUDeviceProperties(device), name, "");
    return value == nullptr ? std::string() : std::string(value);
}

} // namespace

const Screen* find_screen(std::string_view name) noexcept {
    for (const Screen& screen : screens) {
        if (screen.name == name) {
            return &screen;
        }
    }
    return nullptr;
}

int run(int argc, char** argv, std::string_view library_name, LibraryFactory factory) {
    Options options;
    if (!parse(argc, argv, options)) {
        std::fprintf(stderr,
                     "usage: %s --screen menu|settings|list|nested --folder DIR [--frames N] "
                     "[--warmup N] [--screenshot FILE.bmp]\n",
                     argv[0]);
        return 2;
    }
    const Screen* screen = find_screen(options.screen);
    if (screen == nullptr) {
        std::fprintf(stderr, "unknown screen '%s'\n", options.screen.c_str());
        return 2;
    }
    Window window;
    if (!window.open(library_name)) {
        window.close();
        return 1;
    }
    int code = 1;
    {
        std::unique_ptr<Library> library = factory(window.gpu());
        const Memory before = read_memory();
        // Load time: from the load call to the first frame on the screen.
        const double load_start = now_ms();
        if (library == nullptr || !library->load(*screen, options.folder)) {
            std::fprintf(stderr, "%.*s cannot load %s\n", static_cast<int>(library_name.size()),
                         library_name.data(), options.screen.c_str());
            // The library uses the GPU device: it goes first.
            library.reset();
            window.close();
            return 1;
        }
        library->update(0.0);
        if (!window.frame(*library)) {
            library.reset();
            window.close();
            return 1;
        }
        SDL_WaitForGPUIdle(window.gpu().device);
        const double load_ms = now_ms() - load_start;
        // The peak of the resident memory, from a reading after each frame:
        // on Linux, ru_maxrss can stay below the current value for a time.
        double peak = std::max(before.peak, read_memory().now);
        if (!options.screenshot.empty()) {
            code = window.save(options.screenshot) ? 0 : 1;
            library.reset();
            window.close();
            return code;
        }
        bool ok = true;
        // Runs `count` frames; `input` gives the scripted input of a frame.
        const auto run_frames = [&](int count, Phase* phase, auto&& input) {
            double last = now_ms();
            for (int index = 0; index < count && ok; ++index) {
                input(index);
                const double start = now_ms();
                library->update(frame_seconds);
                const double update_ms = now_ms() - start;
                ok = window.frame(*library);
                // The CPU time of the library: its update and the recording
                // of its draw commands. RmlUi makes its geometry in the draw
                // call, Rakit in the update.
                const double cpu = update_ms + window.draw_ms();
                const double end = now_ms();
                if (phase != nullptr) {
                    phase->cpu.push_back(cpu);
                    phase->frame.push_back(end - last);
                }
                // Not in the frame time.
                peak = std::max(peak, read_memory().now);
                last = now_ms();
            }
        };
        const auto no_input = [](int) {};
        // The pointer starts away from the hover path.
        library->pointer_move(4.0F, 4.0F);
        run_frames(options.warmup, nullptr, no_input);
        Phase idle;
        run_frames(options.frames, &idle, no_input);
        const Memory steady = read_memory();
        Phase animate;
        const std::span<const Point> path = screen->hover_path;
        run_frames(options.warmup, nullptr, no_input);
        run_frames(options.frames, &animate, [&](int index) {
            if (index % frames_per_hover == 0) {
                const Point point =
                    path[static_cast<std::size_t>(index / frames_per_hover) % path.size()];
                library->pointer_move(point.x, point.y);
            }
        });
        Phase scroll;
        const Point at = screen->scroll_point;
        library->pointer_move(at.x, at.y);
        run_frames(options.warmup, nullptr, no_input);
        run_frames(options.frames, &scroll, [&](int index) {
            const bool down = (index / frames_per_scroll_turn) % 2 == 0;
            library->wheel(at.x, at.y, down ? wheel_step : -wheel_step);
        });
        const Memory end = read_memory();
        if (ok) {
            std::string out =
                "{\"library\":" + json_text(library_name) +
                ",\"version\":" + json_text(library->version()) +
                ",\"screen\":" + json_text(screen->name) + ",\"gpu\":" +
                json_text(device_property(window.gpu().device, SDL_PROP_GPU_DEVICE_NAME_STRING)) +
                ",\"driver\":" +
                json_text(
                    device_property(window.gpu().device, SDL_PROP_GPU_DEVICE_DRIVER_INFO_STRING)) +
                ",\"gpu_api\":" + json_text(SDL_GetGPUDeviceDriver(window.gpu().device)) +
                ",\"present\":" + json_text(window.present_mode()) +
                ",\"os\":" + json_text(SDL_GetPlatform());
            std::array<char, 256> text{};
            std::snprintf(text.data(), text.size(),
                          ",\"frames\":%d,\"load_ms\":%.3f,\"rss_before_mb\":%.2f,"
                          "\"rss_steady_mb\":%.2f,\"rss_end_mb\":%.2f,\"rss_peak_mb\":%.2f",
                          options.frames, load_ms, before.now / 1048576.0, steady.now / 1048576.0,
                          end.now / 1048576.0, std::max(peak, end.peak) / 1048576.0);
            out += text.data();
            print_phase(out, "idle", idle);
            print_phase(out, "animate", animate);
            print_phase(out, "scroll", scroll);
            out += "}\n";
            std::fputs(out.c_str(), stdout);
            // On Windows, the GPU and window shutdown can end the process
            // before the C runtime writes its buffers, so write them now.
            std::fflush(stdout);
            code = 0;
        }
    }
    window.close();
    return code;
}

} // namespace rakit::bench
