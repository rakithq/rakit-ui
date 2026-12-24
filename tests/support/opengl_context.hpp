// An OpenGL context with no window, and a framebuffer to draw in, for the
// tests of the OpenGL backend. It uses EGL on the surfaceless platform of
// Mesa.
#pragma once

#include "draw_list_image.hpp"
#include "rakit_ui_opengl.h"

#include <GL/glcorearb.h>

#include <array>
#include <cstdint>
#include <vector>

namespace rakit::test {

// The OpenGL function `name`, for use with the current context.
template <class Function> Function gl_function(const char* name) noexcept;

// The kinds of context that the backend supports.
enum class OpenGlApi : std::uint8_t { gl_33_core, gles_30 };

// The framebuffers of bind_target(): the second one has 4 samples in each
// pixel and an sRGB color format.
enum class TargetKind : std::uint8_t { plain, multisample_srgb };

// Red, green, blue and alpha of one pixel.
using Pixel = std::array<unsigned char, 4>;

// A color image, rows from the top.
struct ColorImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<unsigned char> bytes;

    [[nodiscard]] Pixel at(std::uint32_t column, std::uint32_t row) const;
    // The mean of red, green and blue of each pixel, as in the images of
    // Chrome.
    [[nodiscard]] GrayImage gray() const;
};

class OpenGlContext {
  public:
    explicit OpenGlContext(OpenGlApi api);
    ~OpenGlContext();
    OpenGlContext(const OpenGlContext&) = delete;
    OpenGlContext& operator=(const OpenGlContext&) = delete;
    OpenGlContext(OpenGlContext&&) = delete;
    OpenGlContext& operator=(OpenGlContext&&) = delete;

    // True when the context exists and is current.
    [[nodiscard]] bool ok() const noexcept { return ok_; }
    // Makes the context current, or with false makes no context current.
    void make_current(bool current) noexcept;

    // The function that a host gives to the renderer.
    static rkui_opengl_function get_function(const char* name) noexcept;

    // Makes a framebuffer of `width` x `height` pixels with a depth and a
    // stencil buffer, binds it and fills it with `color`.
    void bind_target(std::uint32_t width, std::uint32_t height, const std::array<float, 4>& color,
                     TargetKind kind = TargetKind::plain);
    // The pixels of that framebuffer. It turns off the scissor test and the
    // rasterizer discard.
    [[nodiscard]] ColorImage read_target() const;

  private:
    void* display_ = nullptr;
    void* context_ = nullptr;
    bool ok_ = false;
    void delete_target() noexcept;

    GLuint framebuffer_ = 0;
    // The color buffer, and the depth and stencil buffer.
    std::array<GLuint, 2> buffers_{};
    TargetKind kind_ = TargetKind::plain;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
};

template <class Function> Function gl_function(const char* name) noexcept {
    return reinterpret_cast<Function>(OpenGlContext::get_function(name));
}

} // namespace rakit::test
