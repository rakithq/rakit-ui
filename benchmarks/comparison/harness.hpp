#pragma once

// The frame loop of the comparison benchmark. It is the same for each
// library: the library draws a screen into a color texture, and the harness
// copies that texture to the window and presents it with vsync off.

#include <SDL3/SDL.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace rakit::bench {

// A point of the scripted pointer path, in px of the screen.
struct Point {
    float x;
    float y;
};

// One benchmark screen: its file names and the scripted input.
struct Screen {
    std::string_view name;
    // The pointer goes to each point in turn during the animate phase.
    std::span<const Point> hover_path;
    // The wheel turns at this point during the scroll phase.
    Point scroll_point;
};

[[nodiscard]] const Screen* find_screen(std::string_view name) noexcept;

// What the harness gives a library.
struct Gpu {
    SDL_GPUDevice* device = nullptr;
    SDL_Window* window = nullptr;
    // The format of the color texture that the library draws into.
    SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_INVALID;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

class Library {
  public:
    Library() = default;
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
    Library(Library&&) = delete;
    Library& operator=(Library&&) = delete;
    virtual ~Library() = default;

    // The library name and version for the results.
    [[nodiscard]] virtual std::string version() const = 0;
    // Loads the screen from `folder`. Returns false on failure.
    virtual bool load(const Screen& screen, const std::string& folder) = 0;
    virtual void pointer_move(float x, float y) = 0;
    // `delta_y` is in px: a positive value moves the content up.
    virtual void wheel(float x, float y, float delta_y) = 0;
    // Updates the UI by `seconds` (input, animation, layout).
    virtual void update(double seconds) = 0;
    // Records the GPU work: upload the draw data and draw into `target`. The
    // CPU time of the library in a frame is the time of update() and draw():
    // libraries make their draw data in one call or the other.
    virtual void draw(SDL_GPUCommandBuffer* command_buffer, SDL_GPUTexture* target) = 0;
};

using LibraryFactory = std::unique_ptr<Library> (*)(const Gpu& gpu);

// Runs the benchmark program: parses the arguments, opens the window, runs
// the phases and prints the results. Returns the exit code.
int run(int argc, char** argv, std::string_view library_name, LibraryFactory factory);

} // namespace rakit::bench
