#include "opengl_context.hpp"

#include "draw_list_image.hpp"
#include "rakit_ui_opengl.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <EGL/eglplatform.h>
#include <GL/glcorearb.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rakit::test {

Pixel ColorImage::at(std::uint32_t column, std::uint32_t row) const {
    const std::size_t start = ((static_cast<std::size_t>(row) * width) + column) * 4;
    Pixel pixel{};
    std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(start), pixel.size(), pixel.begin());
    return pixel;
}

GrayImage ColorImage::gray() const {
    GrayImage image{.width = width, .height = height, .pixels = {}};
    for (std::size_t start = 0; start + 3 < bytes.size(); start += 4) {
        const int sum = bytes[start] + bytes[start + 1] + bytes[start + 2];
        image.pixels.push_back(static_cast<unsigned char>((sum + 1) / 3));
    }
    return image;
}

rkui_opengl_function OpenGlContext::get_function(const char* name) noexcept {
    return eglGetProcAddress(name);
}

OpenGlContext::OpenGlContext(OpenGlApi api) {
    const auto get_display = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
        eglGetProcAddress("eglGetPlatformDisplayEXT"));
    if (get_display == nullptr) {
        return;
    }
    display_ = get_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    const bool core = api == OpenGlApi::gl_33_core;
    if (display_ == EGL_NO_DISPLAY || eglInitialize(display_, nullptr, nullptr) != EGL_TRUE ||
        eglBindAPI(core ? EGL_OPENGL_API : EGL_OPENGL_ES_API) != EGL_TRUE) {
        return;
    }
    const std::array<EGLint, 7> core_attributes{
        EGL_CONTEXT_MAJOR_VERSION,
        3,
        EGL_CONTEXT_MINOR_VERSION,
        3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK,
        EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
        EGL_NONE,
    };
    const std::array<EGLint, 5> es_attributes{
        EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE,
    };
    context_ = eglCreateContext(display_, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT,
                                core ? core_attributes.data() : es_attributes.data());
    ok_ = context_ != EGL_NO_CONTEXT &&
          eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, context_) == EGL_TRUE;
}

OpenGlContext::~OpenGlContext() {
    if (ok_) {
        make_current(true);
        delete_target();
        make_current(false);
    }
    if (context_ != EGL_NO_CONTEXT) {
        eglDestroyContext(display_, context_);
    }
    // Without this, the leak check of the address sanitizer finds the display.
    if (display_ != EGL_NO_DISPLAY) {
        eglTerminate(display_);
    }
    eglReleaseThread();
}

void OpenGlContext::make_current(bool current) noexcept {
    eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, current ? context_ : EGL_NO_CONTEXT);
}

void OpenGlContext::delete_target() noexcept {
    gl_function<PFNGLDELETEFRAMEBUFFERSPROC>("glDeleteFramebuffers")(1, &framebuffer_);
    gl_function<PFNGLDELETERENDERBUFFERSPROC>("glDeleteRenderbuffers")(2, buffers_.data());
}

void OpenGlContext::bind_target(std::uint32_t width, std::uint32_t height,
                                const std::array<float, 4>& color, TargetKind kind) {
    delete_target();
    width_ = width;
    height_ = height;
    kind_ = kind;
    gl_function<PFNGLGENFRAMEBUFFERSPROC>("glGenFramebuffers")(1, &framebuffer_);
    gl_function<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer")(GL_FRAMEBUFFER, framebuffer_);
    gl_function<PFNGLGENRENDERBUFFERSPROC>("glGenRenderbuffers")(2, buffers_.data());
    const auto attach = [this](GLuint buffer, GLenum format, GLenum attachment) {
        gl_function<PFNGLBINDRENDERBUFFERPROC>("glBindRenderbuffer")(GL_RENDERBUFFER, buffer);
        gl_function<PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC>("glRenderbufferStorageMultisample")(
            GL_RENDERBUFFER, kind_ == TargetKind::plain ? 0 : 4, format,
            static_cast<GLsizei>(width_), static_cast<GLsizei>(height_));
        gl_function<PFNGLFRAMEBUFFERRENDERBUFFERPROC>("glFramebufferRenderbuffer")(
            GL_FRAMEBUFFER, attachment, GL_RENDERBUFFER, buffer);
    };
    attach(buffers_[0], kind == TargetKind::plain ? GL_RGBA8 : GL_SRGB8_ALPHA8,
           GL_COLOR_ATTACHMENT0);
    attach(buffers_[1], GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL_ATTACHMENT);
    gl_function<PFNGLCLEARBUFFERFVPROC>("glClearBufferfv")(GL_COLOR, 0, color.data());
}

ColorImage OpenGlContext::read_target() const {
    ColorImage image{.width = width_, .height = height_, .bytes = {}};
    const auto width = static_cast<GLsizei>(width_);
    const auto height = static_cast<GLsizei>(height_);
    const auto bind_framebuffer = gl_function<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer");
    const auto disable = gl_function<PFNGLDISABLEPROC>("glDisable");
    disable(GL_SCISSOR_TEST);
    disable(GL_RASTERIZER_DISCARD);
    // glReadPixels reads one sample for each pixel: copy to a framebuffer
    // that has that.
    GLuint framebuffer = 0;
    GLuint buffer = 0;
    gl_function<PFNGLGENFRAMEBUFFERSPROC>("glGenFramebuffers")(1, &framebuffer);
    gl_function<PFNGLGENRENDERBUFFERSPROC>("glGenRenderbuffers")(1, &buffer);
    bind_framebuffer(GL_READ_FRAMEBUFFER, framebuffer_);
    bind_framebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
    gl_function<PFNGLBINDRENDERBUFFERPROC>("glBindRenderbuffer")(GL_RENDERBUFFER, buffer);
    gl_function<PFNGLRENDERBUFFERSTORAGEPROC>("glRenderbufferStorage")(
        GL_RENDERBUFFER, kind_ == TargetKind::plain ? GL_RGBA8 : GL_SRGB8_ALPHA8, width, height);
    gl_function<PFNGLFRAMEBUFFERRENDERBUFFERPROC>("glFramebufferRenderbuffer")(
        GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, buffer);
    gl_function<PFNGLBLITFRAMEBUFFERPROC>("glBlitFramebuffer")(
        0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    bind_framebuffer(GL_READ_FRAMEBUFFER, framebuffer);

    const std::size_t row_size = static_cast<std::size_t>(width_) * 4;
    std::vector<unsigned char> rows(row_size * height_);
    gl_function<PFNGLREADPIXELSPROC>("glReadPixels")(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE,
                                                     rows.data());
    bind_framebuffer(GL_FRAMEBUFFER, framebuffer_);
    gl_function<PFNGLDELETEFRAMEBUFFERSPROC>("glDeleteFramebuffers")(1, &framebuffer);
    gl_function<PFNGLDELETERENDERBUFFERSPROC>("glDeleteRenderbuffers")(1, &buffer);
    // The first row of OpenGL is the lowest one.
    for (std::uint32_t row = height_; row > 0; --row) {
        const auto start = rows.begin() + static_cast<std::ptrdiff_t>((row - 1) * row_size);
        image.bytes.insert(image.bytes.end(), start, start + static_cast<std::ptrdiff_t>(row_size));
    }
    return image;
}

} // namespace rakit::test
