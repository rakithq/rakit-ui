// Tests of the OpenGL backend (backends/opengl) through its public header:
// they draw with OpenGL 3.3 core and with OpenGL ES 3.0, with no window, and
// read the pixels.
#include "browser_boxes.hpp"
#include "draw_list_image.hpp"
#include "opengl_context.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "rakit_ui_opengl.h"
#include "test_host.hpp"

#include <GL/glcorearb.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <vector>

using rakit::test::ColorImage;
using rakit::test::gl_function;
using rakit::test::OpenGlApi;
using rakit::test::OpenGlContext;
using rakit::test::Pixel;
using rakit::test::TargetKind;

namespace {

constexpr std::array<OpenGlApi, 2> both_apis{OpenGlApi::gl_33_core, OpenGlApi::gles_30};
constexpr std::array<float, 4> white{1.0F, 1.0F, 1.0F, 1.0F};

// Runs a test in a context of each kind.
void for_each_api(void (*test)(OpenGlContext& opengl, OpenGlApi api)) {
    for (const OpenGlApi api : both_apis) {
        OpenGlContext opengl(api);
        REQUIRE(opengl.ok());
        test(opengl, api);
    }
}

const char* name_of(OpenGlApi api) {
    return api == OpenGlApi::gl_33_core ? "OpenGL" : "OpenGL ES";
}

// A renderer of the backend, destroyed at the end of the test.
class Renderer {
  public:
    explicit Renderer(rkui_opengl_get_function get_function = &OpenGlContext::get_function)
        : result_(rkui_opengl_renderer_create(get_function, &renderer_)) {}
    ~Renderer() { rkui_opengl_renderer_destroy(renderer_); }
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    Renderer(Renderer&&) = delete;
    Renderer& operator=(Renderer&&) = delete;

    [[nodiscard]] bool ok() const { return result_ == RKUI_OK && renderer_ != nullptr; }
    [[nodiscard]] rkui_opengl_renderer* get() const { return renderer_; }
    [[nodiscard]] rkui_texture_interface textures() const {
        rkui_texture_interface textures{};
        rkui_opengl_renderer_get_texture_interface(renderer_, &textures);
        return textures;
    }

  private:
    rkui_opengl_renderer* renderer_ = nullptr;
    rkui_result result_;
};

// Draws the fixtures of the image tests with the backend.
class FixtureRenderer final : public rakit::test::ImageRenderer {
  public:
    explicit FixtureRenderer(OpenGlContext& opengl) : gl_(&opengl) {}

    [[nodiscard]] bool ok() const { return renderer_.ok(); }
    rkui_texture_interface textures() override { return renderer_.textures(); }
    rakit::test::GrayImage draw(const rkui_draw_list& draw_list, std::uint32_t width,
                                std::uint32_t height, float pixel_ratio) override {
        CHECK(rkui_opengl_renderer_set_pixel_ratio(renderer_.get(), pixel_ratio) == RKUI_OK);
        gl_->bind_target(width, height, white);
        CHECK(rkui_opengl_renderer_upload(renderer_.get(), &draw_list) == RKUI_OK);
        CHECK(rkui_opengl_renderer_draw(renderer_.get(), width, height) == RKUI_OK);
        CHECK(gl_function<PFNGLGETERRORPROC>("glGetError")() == GL_NO_ERROR);
        return gl_->read_target().gray();
    }

  private:
    OpenGlContext* gl_;
    Renderer renderer_;
};

// The largest mean and the largest single difference of an element.
struct Limit {
    const char* fixture = "";
    const char* element = "";
    double mean = 0.0;
    int worst = 255;
    float margin = 0.0F;
    float scale = 1.0F;
};

// Compares one element with Chrome. At a pixel ratio that is not 1, the
// renderer or the host scales the draw list.
void check_fixture(FixtureRenderer& renderer, OpenGlApi api, const Limit& limit,
                   bool renderer_scales) {
    const rakit::test::ImageOptions options{
        .margin = limit.margin,
        .scale = limit.scale,
        .renderer = &renderer,
        .renderer_scales = renderer_scales,
    };
    const rakit::test::ImageScore result =
        rakit::test::compare_image_with_browser(limit.fixture, limit.element, options);
    std::fprintf(stderr, "%s%s %s.html %s at %.2f%s: mean %.2f, worst %d\n", result.error.c_str(),
                 name_of(api), limit.fixture, limit.element, static_cast<double>(limit.scale),
                 renderer_scales ? " by the renderer" : "", result.score, result.worst);
    CHECK(result.error.empty());
    CHECK(result.score <= limit.mean);
    CHECK(result.worst <= limit.worst);
}

void check_fixtures(const std::vector<Limit>& limits) {
    for (const OpenGlApi api : both_apis) {
        OpenGlContext opengl(api);
        REQUIRE(opengl.ok());
        FixtureRenderer renderer(opengl);
        REQUIRE(renderer.ok());
        for (const Limit& limit : limits) {
            check_fixture(renderer, api, limit, false);
            if (limit.scale != 1.0F) {
                check_fixture(renderer, api, limit, true);
            }
        }
    }
}

// Whether a page gets its first update.
enum class PageStart : std::uint8_t { update, no_update };

// A page of the library that the renderer draws.
class Page {
  public:
    Page(const Renderer& renderer, const std::string& css, const std::string& body,
         float width = 64.0F, float height = 64.0F, std::uint32_t index_size = 0,
         PageStart start = PageStart::update)
        : textures_(renderer.textures()) {
        host_.renderer_textures = &textures_;
        host_.group_memory_limit = std::size_t{16} * 1024 * 1024;
        host_.index_size = index_size;
        host_.files.add("page.css", "@font-face { font-family: 'Noto Sans'; src: "
                                    "url(fonts/NotoSans-Regular.ttf); }"
                                    "body { margin: 0; font-family: 'Noto Sans'; } " +
                                        css);
        host_.files.add("page.html", R"(<link rel="stylesheet" href="page.css">)" + body);
        for (const char* file :
             {"images/check.png", "images/frame_gray.png", "fonts/NotoSans-Regular.ttf"}) {
            host_.files.add(file, rakit::test::read_browser_file(file));
        }
        const rkui_context_desc desc = host_.context_desc();
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(viewport);
        viewport.width = width;
        viewport.height = height;
        constexpr std::string_view path = "page.html";
        ok_ = rkui_context_create(&desc, &context_) == RKUI_OK &&
              rkui_set_viewport(context_, &viewport) == RKUI_OK &&
              rkui_document_load(context_, path.data(), path.size(), &document_) == RKUI_OK &&
              (start == PageStart::no_update || rkui_update(context_, 0.0F) == RKUI_OK);
    }
    Page(const Renderer& renderer, const std::string& css, const std::string& body, PageStart start)
        : Page(renderer, css, body, 64.0F, 64.0F, 0, start) {}
    ~Page() { rkui_context_destroy(context_); }
    Page(const Page&) = delete;
    Page& operator=(const Page&) = delete;
    Page(Page&&) = delete;
    Page& operator=(Page&&) = delete;

    [[nodiscard]] bool ok() const { return ok_; }
    [[nodiscard]] rkui_context* context() const { return context_; }
    [[nodiscard]] rkui_document document() const { return document_; }
    [[nodiscard]] rkui_draw_list draw_list() const {
        rkui_draw_list list{};
        list.struct_size = sizeof(list);
        CHECK(rkui_render(context_, &list) == RKUI_OK);
        return list;
    }
    [[nodiscard]] rkui_element element(std::string_view element_id) const {
        rkui_element found = 0;
        CHECK(rkui_document_find_element_by_id(context_, document_, element_id.data(),
                                               element_id.size(), &found) == RKUI_OK);
        return found;
    }

  private:
    rakit::test::TestHost host_;
    rkui_texture_interface textures_;
    rkui_context* context_ = nullptr;
    rkui_document document_ = 0;
    bool ok_ = false;
};

// Uploads and draws the page into the target that is bound. It must get the
// first draw list after an update: the next one has no changes.
void draw_page(const Renderer& renderer, const Page& page, std::uint32_t width = 64,
               std::uint32_t height = 64) {
    const rkui_draw_list list = page.draw_list();
    CHECK(rkui_opengl_renderer_upload(renderer.get(), &list) == RKUI_OK);
    CHECK(rkui_opengl_renderer_draw(renderer.get(), width, height) == RKUI_OK);
    CHECK(gl_function<PFNGLGETERRORPROC>("glGetError")() == GL_NO_ERROR);
}

void set_class(const Page& page, std::string_view element_id, std::string_view value) {
    CHECK(rkui_element_set_attribute(page.context(), page.element(element_id), "class", 5,
                                     value.data(), value.size()) == RKUI_OK);
}

bool same_color(const Pixel& actual, const Pixel& expected) {
    for (std::size_t channel = 0; channel < actual.size(); ++channel) {
        if (std::abs(static_cast<int>(actual.at(channel)) -
                     static_cast<int>(expected.at(channel))) > 1) {
            std::fprintf(stderr, "the pixel is %d %d %d %d\n", actual[0], actual[1], actual[2],
                         actual[3]);
            return false;
        }
    }
    return true;
}

} // namespace

TEST_CASE("create needs a function, a place for the renderer and a current context") {
    OpenGlContext opengl(OpenGlApi::gl_33_core);
    REQUIRE(opengl.ok());
    auto* const other = reinterpret_cast<rkui_opengl_renderer*>(&opengl);
    rkui_opengl_renderer* renderer = other;
    CHECK(rkui_opengl_renderer_create(nullptr, &renderer) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(renderer == nullptr);
    CHECK(rkui_opengl_renderer_create(&OpenGlContext::get_function, nullptr) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    opengl.make_current(false);
    renderer = other;
    CHECK(rkui_opengl_renderer_create(&OpenGlContext::get_function, &renderer) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(renderer == nullptr);
}

TEST_CASE("create refuses a context with a missing function") {
    OpenGlContext opengl(OpenGlApi::gl_33_core);
    REQUIRE(opengl.ok());
    rkui_opengl_renderer* renderer = nullptr;
    const rkui_opengl_get_function get_function = [](const char* name) -> rkui_opengl_function {
        return std::string_view(name) == "glBindSampler" ? nullptr
                                                         : OpenGlContext::get_function(name);
    };
    CHECK(rkui_opengl_renderer_create(get_function, &renderer) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(renderer == nullptr);
}

namespace {

// The version that the driver of the next tests tells.
const char* told_version = "";

rkui_result create_with_version(const char* version) {
    told_version = version;
    rkui_opengl_renderer* renderer = nullptr;
    const rkui_opengl_get_function get_function = [](const char* name) -> rkui_opengl_function {
        if (std::string_view(name) != "glGetString") {
            return OpenGlContext::get_function(name);
        }
        const PFNGLGETSTRINGPROC get_string = [](GLenum) {
            return reinterpret_cast<const GLubyte*>(told_version);
        };
        return reinterpret_cast<rkui_opengl_function>(get_string);
    };
    const rkui_result result = rkui_opengl_renderer_create(get_function, &renderer);
    CHECK((renderer != nullptr) == (result == RKUI_OK));
    rkui_opengl_renderer_destroy(renderer);
    return result;
}

} // namespace

TEST_CASE("create refuses a context below OpenGL 3.3 and OpenGL ES 3.0") {
    {
        OpenGlContext opengl(OpenGlApi::gl_33_core);
        REQUIRE(opengl.ok());
        for (const char* version : {"2.1 Mesa 10.0", "3.2.0 NVIDIA 340.0", "1.4", "no number"}) {
            CHECK(create_with_version(version) == RKUI_ERROR_VERSION_MISMATCH);
        }
        CHECK(create_with_version("3.3.0 Some driver") == RKUI_OK);
        CHECK(create_with_version("3.3 (Compatibility Profile)") == RKUI_OK);
    }
    OpenGlContext opengl(OpenGlApi::gles_30);
    REQUIRE(opengl.ok());
    for (const char* version : {"OpenGL ES 2.0 Mesa 26.0", "OpenGL ES-CM 1.1"}) {
        CHECK(create_with_version(version) == RKUI_ERROR_VERSION_MISMATCH);
    }
    CHECK(create_with_version("OpenGL ES 3.0 (WebGL 2.0)") == RKUI_OK);
}

TEST_CASE("the functions refuse null and empty arguments") {
    OpenGlContext opengl(OpenGlApi::gl_33_core);
    REQUIRE(opengl.ok());
    const Renderer renderer;
    REQUIRE(renderer.ok());
    rkui_draw_list list{};
    list.struct_size = sizeof(list);
    list.index_size = 2;
    rkui_texture_interface textures{};
    textures.user_data = &list;
    CHECK(rkui_opengl_renderer_get_texture_interface(nullptr, &textures) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(textures.user_data == nullptr);
    CHECK(rkui_opengl_renderer_get_texture_interface(renderer.get(), nullptr) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_opengl_renderer_upload(nullptr, &list) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_opengl_renderer_upload(renderer.get(), nullptr) == RKUI_ERROR_INVALID_ARGUMENT);
    list.index_size = 3;
    CHECK(rkui_opengl_renderer_upload(renderer.get(), &list) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_opengl_renderer_draw(nullptr, 1, 1) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_opengl_renderer_draw(renderer.get(), 0, 1) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_opengl_renderer_draw(renderer.get(), 1, 0) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_opengl_renderer_draw(renderer.get(), 1, 1) == RKUI_OK);
    CHECK(rkui_opengl_renderer_set_state_saving(nullptr, 0) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_opengl_renderer_set_pixel_ratio(nullptr, 1.0F) == RKUI_ERROR_INVALID_ARGUMENT);
    for (const float ratio :
         {-1.0F, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        CHECK(rkui_opengl_renderer_set_pixel_ratio(renderer.get(), ratio) ==
              RKUI_ERROR_INVALID_ARGUMENT);
    }
    CHECK(rkui_opengl_renderer_destroy(nullptr) == RKUI_OK);
}

TEST_CASE("text has the pixels of Chrome") {
    // The limits of the image tests of the C API.
#ifdef RAKIT_UI_TEST_HINTING
    check_fixtures({
        {.fixture = "text_sharp", .element = "dark-14", .mean = 6.5},
        {.fixture = "text_sharp", .element = "light-14", .mean = 5.12},
    });
#endif
    check_fixtures({
        {.fixture = "text_sharp", .element = "dark-14", .mean = 13.01},
        {.fixture = "text_sharp", .element = "light-14", .mean = 10.25},
        {.fixture = "text_sharp", .element = "dark-32", .mean = 7.71},
        {.fixture = "text_sharp", .element = "light-32", .mean = 5.98},
    });
}

TEST_CASE("boxes, borders, clips and controls have the pixels of Chrome") {
    // The limits of the image tests of the C API.
    check_fixtures({
        {.fixture = "round_box", .element = "plain", .mean = 1.0, .worst = 12},
        {.fixture = "round_box", .element = "framed", .mean = 1.0},
        {.fixture = "round_box", .element = "side", .mean = 1.0},
        {.fixture = "round_clip", .element = "round", .mean = 1.0},
        {.fixture = "round_clip", .element = "ellipse", .mean = 1.0},
        {.fixture = "shape_controls", .element = "checked", .mean = 2.0, .worst = 48, .margin = 2},
        {.fixture = "shape_controls", .element = "empty", .mean = 2.0, .worst = 48, .margin = 2},
        {.fixture = "shape_controls", .element = "slider", .mean = 3.0, .margin = 2},
        {.fixture = "shape_controls", .element = "moved_slider", .mean = 3.0, .margin = 2},
        {.fixture = "shape_controls", .element = "big", .mean = 2.0, .worst = 48, .margin = 2},
        {.fixture = "shape_edges", .element = "mitered", .mean = 0.2, .worst = 12},
        {.fixture = "shape_edges", .element = "joined", .mean = 1.0, .worst = 64},
        {.fixture = "shape_edges", .element = "moved", .mean = 0.2, .worst = 4, .margin = 6},
        {.fixture = "shape_edges", .element = "half", .mean = 0.2, .worst = 4, .margin = 4},
        {.fixture = "shape_edges", .element = "shifted", .mean = 0.2, .worst = 4, .margin = 4},
        {.fixture = "shape_edges", .element = "scaled", .mean = 0.2, .worst = 4, .margin = 6},
        {.fixture = "shape_edges", .element = "turned", .mean = 0.4, .worst = 16, .margin = 6},
    });
}

namespace {

// Compares the elements of a fixture at each of these pixel ratios.
void check_at_scales(const char* fixture, float margin, std::initializer_list<float> scales,
                     const std::vector<Limit>& elements) {
    std::vector<Limit> limits;
    for (const float scale : scales) {
        for (Limit limit : elements) {
            limit.fixture = fixture;
            limit.margin = margin;
            limit.scale = scale;
            limits.push_back(limit);
        }
    }
    check_fixtures(limits);
}

} // namespace

TEST_CASE("soft edges, clips in clips and pixel ratios have the pixels of Chrome") {
    // The limits of the image tests of the C API.
    check_at_scales("shape_details", 4.0F, {1.0F, 2.0F},
                    {
                        {.element = "half_moved", .mean = 0.2, .worst = 4},
                        {.element = "stretched", .mean = 0.5, .worst = 32},
                        {.element = "glass", .mean = 0.2, .worst = 4},
                        {.element = "faded", .mean = 0.3, .worst = 12},
                        {.element = "thin", .mean = 0.5, .worst = 8},
                        {.element = "clipper", .mean = 0.2, .worst = 8},
                        {.element = "round_clipper", .mean = 1.2, .worst = 80},
                        {.element = "scaled_clipper", .mean = 0.4, .worst = 16},
                        {.element = "moved_clipper", .mean = 0.2, .worst = 8},
                        {.element = "tiny", .mean = 0.5, .worst = 96},
                        {.element = "inline_box", .mean = 0.2, .worst = 8},
                    });
    check_at_scales("shape_nested", 4.0F, {1.0F, 1.5F, 2.5F},
                    {
                        {.element = "nested_scaled", .mean = 0.6, .worst = 24},
                        {.element = "nested_moved", .mean = 0.2, .worst = 4},
                        {.element = "nested_plain", .mean = 0.2, .worst = 8},
                        {.element = "nested_offset", .mean = 4.0, .worst = 160},
                    });
    check_at_scales("shape_edges", 6.0F, {2.0F},
                    {
                        {.element = "scaled", .mean = 0.2, .worst = 4},
                        {.element = "turned", .mean = 0.4, .worst = 32},
                        {.element = "joined", .mean = 1.0, .worst = 80},
                        {.element = "mitered", .mean = 0.2, .worst = 8},
                        {.element = "half", .mean = 0.2, .worst = 4},
                        {.element = "shifted", .mean = 0.2, .worst = 4},
                    });
    check_at_scales("round_clip", 0.0F, {1.5F},
                    {
                        {.element = "round", .mean = 0.5, .worst = 255},
                        {.element = "ellipse", .mean = 0.5, .worst = 255},
                    });
}

TEST_CASE("gradients, shadows, images and opacity groups have the pixels of Chrome") {
    // The library has no shadow below the soft edge of a round corner, and
    // Chrome has one there: these pixels are the largest differences of
    // `shadow` and `inset`.
    check_fixtures({
        {.fixture = "materials", .element = "linear", .mean = 0.5, .worst = 2},
        {.fixture = "materials", .element = "radial", .mean = 0.6, .worst = 32},
        {.fixture = "materials", .element = "shadow", .mean = 1.2, .margin = 12},
        {.fixture = "materials", .element = "inset", .mean = 2.8},
        {.fixture = "materials", .element = "tiles", .worst = 0},
        {.fixture = "materials", .element = "sliced", .worst = 0},
        {.fixture = "materials", .element = "faded", .mean = 0.5, .worst = 1},
        {.fixture = "materials", .element = "nested", .mean = 0.5, .worst = 1},
    });
}

TEST_CASE("the renderer draws text, styles and opacity groups for a dense screen") {
    // The dark text comes first on its page: the library and Chrome round the
    // heights of the lines above the light text in different ways.
    std::vector<Limit> limits{
        {.fixture = "text_sharp", .element = "dark-14", .mean = 3.0, .scale = 2.0F},
        {.fixture = "text_sharp", .element = "dark-32", .mean = 2.0, .scale = 2.0F},
    };
    // The largest differences are where they are at a pixel ratio of 1.
    for (const float scale : {1.5F, 2.0F}) {
        for (Limit limit : std::initializer_list<Limit>{
                 {.element = "linear", .mean = 0.5, .worst = 2},
                 {.element = "radial", .mean = 0.6, .worst = 48},
                 {.element = "shadow", .mean = 1.8, .margin = 12},
                 {.element = "inset", .mean = 2.8},
                 {.element = "tiles", .mean = 1.5, .worst = 12},
                 {.element = "faded", .mean = 0.5, .worst = 1},
                 {.element = "nested", .mean = 0.5, .worst = 1},
             }) {
            limit.fixture = "materials";
            limit.scale = scale;
            limits.push_back(limit);
        }
    }
    for (const OpenGlApi api : both_apis) {
        OpenGlContext opengl(api);
        REQUIRE(opengl.ok());
        FixtureRenderer renderer(opengl);
        REQUIRE(renderer.ok());
        for (const Limit& limit : limits) {
            check_fixture(renderer, api, limit, true);
        }
    }
}

namespace {

void check_colors(OpenGlContext& opengl, OpenGlApi /*api*/) {
    const Renderer renderer;
    REQUIRE(renderer.ok());
    const Page page(
        renderer,
        "div { position: absolute; width: 20px; height: 20px; } #solid { background: #ff8020; }"
        "#border { left: 20px; box-sizing: border-box; border: 8px solid #2080ff; }"
        "#gradient { left: 40px; background-image: linear-gradient(#10c040, #10c040); }"
        "#image { top: 20px; width: 40px; height: 40px;"
        " background: url(images/check.png) 0 0 / 40px 40px no-repeat; }"
        "#half { top: 20px; left: 40px; background: rgba(255, 0, 0, 0.5); }",
        "<div id='solid'></div><div id='border'></div><div id='gradient'></div>"
        "<div id='image'></div><div id='half'></div>");
    REQUIRE(page.ok());
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    const ColorImage image = opengl.read_target();
    CHECK(same_color(image.at(10, 10), {255, 128, 32, 255}));
    CHECK(same_color(image.at(22, 10), {32, 128, 255, 255}));
    CHECK(same_color(image.at(50, 10), {16, 192, 64, 255}));
    // The four pixels of the image.
    CHECK(same_color(image.at(2, 22), {255, 0, 0, 255}));
    CHECK(same_color(image.at(37, 22), {0, 255, 0, 255}));
    CHECK(same_color(image.at(2, 57), {0, 0, 255, 255}));
    CHECK(same_color(image.at(50, 30), {255, 128, 128, 255}));
    CHECK(same_color(image.at(63, 63), {255, 255, 255, 255}));
}

} // namespace

TEST_CASE("the colors of boxes, borders, gradients and images keep their channels") {
    for_each_api(&check_colors);
}

namespace {

void check_full_inset_shadow(OpenGlContext& opengl, OpenGlApi /*api*/) {
    const Renderer renderer;
    REQUIRE(renderer.ok());
    // The spread leaves no hole: no width and no height, no width, no height.
    const Page page(renderer,
                    "div { position: absolute; background: #ffffff; }"
                    "#all { width: 32px; height: 32px;"
                    " box-shadow: inset 0 0 8px 20px #ff0000; }"
                    "#high { left: 32px; width: 16px; height: 64px;"
                    " box-shadow: inset 0 0 8px 8px #00ff00; }"
                    "#wide { top: 32px; width: 32px; height: 16px;"
                    " box-shadow: inset 0 0 8px 8px #0000ff; }",
                    "<div id='all'></div><div id='high'></div><div id='wide'></div>");
    REQUIRE(page.ok());
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    const ColorImage image = opengl.read_target();
    CHECK(same_color(image.at(4, 4), {255, 0, 0, 255}));
    CHECK(same_color(image.at(16, 16), {255, 0, 0, 255}));
    CHECK(same_color(image.at(40, 32), {0, 255, 0, 255}));
    CHECK(same_color(image.at(16, 40), {0, 0, 255, 255}));
}

} // namespace

TEST_CASE("an inset shadow with no hole fills the box") {
    for_each_api(&check_full_inset_shadow);
}

namespace {

// A page with each kind of content that needs its own OpenGL state: a glyph
// texture, an image, uniform blocks, a clip and an opacity group.
constexpr const char* mixed_css =
    "div { position: absolute; }"
    "#text { left: 2px; top: 2px; font-size: 14px; color: #203040; }"
    "#gradient { left: 0; top: 24px; width: 30px; height: 16px;"
    " background-image: linear-gradient(90deg, #ff0000, #0000ff); }"
    "#clip { left: 34px; top: 24px; width: 28px; height: 16px; border-radius: 6px;"
    " overflow: hidden; }"
    "#image { width: 28px; height: 16px; background: url(images/check.png) 0 0 / 8px 8px; }"
    "#group { left: 4px; top: 44px; width: 40px; height: 16px; background: #00a000;"
    " opacity: 0.5; }"
    "#inner { left: 8px; top: 4px; width: 40px; height: 6px; background: #ffff00; }"
    "#dot { left: 30px; top: 2px; width: 6px; height: 12px; background: #0000ff; }"
    "#group.off { background: #c00000; }";
constexpr const char* mixed_body = "<div id='text'>Menu</div><div id='gradient'></div>"
                                   "<div id='clip'><div id='image'></div></div><div "
                                   "id='group'><div id='inner'></div><div id='dot'></div></div>";

// The pixels of that page with the state of a new context. Empty on failure.
ColorImage draw_mixed_page(OpenGlContext& opengl, TargetKind kind = TargetKind::plain) {
    const Renderer renderer;
    CHECK(renderer.ok());
    if (!renderer.ok()) {
        return {};
    }
    const Page page(renderer, mixed_css, mixed_body);
    CHECK(page.ok());
    if (!page.ok()) {
        return {};
    }
    opengl.bind_target(64, 64, white, kind);
    draw_page(renderer, page);
    return opengl.read_target();
}

bool has_material(const rkui_draw_list& list, rkui_material material) {
    bool found = false;
    for (std::uint32_t index = 0; index < list.command_count; ++index) {
        found = found || list.commands[index].material == material;
    }
    return found;
}

GLint integer(GLenum name) {
    GLint value = 0;
    gl_function<PFNGLGETINTEGERVPROC>("glGetIntegerv")(name, &value);
    return value;
}

// A name and a value of the OpenGL state.
struct StateValue {
    std::string name;
    std::vector<GLint64> values;
};

bool has_extension(std::string_view name) {
    const GLint count = integer(GL_NUM_EXTENSIONS);
    bool found = false;
    for (GLint index = 0; index < count; ++index) {
        const auto* const text = gl_function<PFNGLGETSTRINGIPROC>("glGetStringi")(
            GL_EXTENSIONS, static_cast<GLuint>(index));
        found = found || reinterpret_cast<const char*>(text) == name;
    }
    return found;
}

// What a context has besides OpenGL 3.3 or OpenGL ES 3.0.
struct Features {
    explicit Features(OpenGlApi api)
        : es(api == OpenGlApi::gles_30),
          version((integer(GL_MAJOR_VERSION) * 10) + integer(GL_MINOR_VERSION)),
          blend_extension(
              has_extension(es ? "GL_OES_draw_buffers_indexed" : "GL_ARB_draw_buffers_blend")),
          clip_control((!es && version >= 45) ||
                       has_extension(es ? "GL_EXT_clip_control" : "GL_ARB_clip_control")),
          sample_shading(version >= (es ? 32 : 40) ||
                         has_extension(es ? "GL_OES_sample_shading" : "GL_ARB_sample_shading")),
          fixed_restart_index(es || version >= 43 || has_extension("GL_ARB_ES3_compatibility")),
          depth_bounds(has_extension("GL_EXT_depth_bounds_test")) {}
    bool es;
    int version;
    bool blend_extension;
    bool clip_control;
    bool sample_shading;
    bool fixed_restart_index;
    bool depth_bounds;

    [[nodiscard]] bool buffer_masks() const { return !es || version >= 32 || blend_extension; }
    [[nodiscard]] bool buffer_blend() const { return version >= (es ? 32 : 40) || blend_extension; }
    // The name of a function for one draw buffer.
    [[nodiscard]] std::string mask_name(const std::string& name) const {
        return es && version < 32 ? name + "OES" : name;
    }
    [[nodiscard]] std::string blend_name(const std::string& name) const {
        return !es && version < 40 ? name + "ARB" : mask_name(name);
    }
};

// GL_DEPTH_BOUNDS_TEST_EXT, which the header for core OpenGL does not have.
constexpr GLenum depth_bounds_test = 0x8890;

// The states that turn on and off.
std::vector<GLenum> switches(const Features& features) {
    std::vector<GLenum> names{
        GL_BLEND,
        GL_CULL_FACE,
        GL_DEPTH_TEST,
        GL_STENCIL_TEST,
        GL_DITHER,
        GL_SCISSOR_TEST,
        GL_SAMPLE_ALPHA_TO_COVERAGE,
        GL_SAMPLE_COVERAGE,
        GL_RASTERIZER_DISCARD,
    };
    if (features.fixed_restart_index) {
        names.push_back(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    }
    if (!features.es || features.version >= 31) {
        names.push_back(GL_SAMPLE_MASK);
    }
    if (!features.es) {
        names.insert(names.end(), {
                                      GL_POLYGON_SMOOTH,
                                      GL_COLOR_LOGIC_OP,
                                      GL_SAMPLE_ALPHA_TO_ONE,
                                      GL_FRAMEBUFFER_SRGB,
                                      GL_PRIMITIVE_RESTART,
                                      GL_CLIP_DISTANCE0,
                                      GL_CLIP_DISTANCE7,
                                  });
    }
    if (features.sample_shading) {
        names.push_back(GL_SAMPLE_SHADING);
    }
    if (features.depth_bounds) {
        names.push_back(depth_bounds_test);
    }
    return names;
}

// All state that the renderer changes, and more that it must not change.
std::vector<StateValue> read_state(const Features& features) {
    std::vector<StateValue> state;
    const auto is_enabled = gl_function<PFNGLISENABLEDPROC>("glIsEnabled");
    for (const GLenum name : switches(features)) {
        state.push_back({.name = "switch " + std::to_string(name), .values = {is_enabled(name)}});
    }
    const auto add = [&state](GLenum name, std::size_t count) {
        std::array<GLint, 4> values{};
        gl_function<PFNGLGETINTEGERVPROC>("glGetIntegerv")(name, values.data());
        state.push_back({
            .name = "value " + std::to_string(name),
            .values = {values.begin(), values.begin() + static_cast<std::ptrdiff_t>(count)},
        });
    };
    for (const GLenum name : std::initializer_list<GLenum>{
             GL_CURRENT_PROGRAM,
             GL_VERTEX_ARRAY_BINDING,
             GL_ARRAY_BUFFER_BINDING,
             GL_ELEMENT_ARRAY_BUFFER_BINDING,
             GL_ACTIVE_TEXTURE,
             GL_UNIFORM_BUFFER_BINDING,
             GL_DRAW_FRAMEBUFFER_BINDING,
             GL_READ_FRAMEBUFFER_BINDING,
             GL_PIXEL_UNPACK_BUFFER_BINDING,
             GL_UNPACK_ALIGNMENT,
             GL_UNPACK_ROW_LENGTH,
             GL_UNPACK_SKIP_ROWS,
             GL_UNPACK_SKIP_PIXELS,
             GL_BLEND_SRC_RGB,
             GL_BLEND_DST_RGB,
             GL_BLEND_SRC_ALPHA,
             GL_BLEND_DST_ALPHA,
             GL_BLEND_EQUATION_RGB,
             GL_BLEND_EQUATION_ALPHA,
             GL_DEPTH_FUNC,
             GL_CULL_FACE_MODE,
         }) {
        add(name, 1);
    }
    for (const GLenum name :
         std::initializer_list<GLenum>{GL_VIEWPORT, GL_SCISSOR_BOX, GL_COLOR_WRITEMASK}) {
        add(name, 4);
    }
    if (!features.es) {
        add(GL_POLYGON_MODE, 1);
    }
    if (features.clip_control) {
        add(GL_CLIP_ORIGIN, 1);
        add(GL_CLIP_DEPTH_MODE, 1);
    }
    // The texture and the sampler of units 0 and 1.
    const auto active_texture = gl_function<PFNGLACTIVETEXTUREPROC>("glActiveTexture");
    const auto active = static_cast<GLenum>(integer(GL_ACTIVE_TEXTURE));
    for (const GLenum unit : std::initializer_list<GLenum>{GL_TEXTURE0, GL_TEXTURE1}) {
        active_texture(unit);
        add(GL_TEXTURE_BINDING_2D, 1);
        add(GL_SAMPLER_BINDING, 1);
    }
    active_texture(active);
    for (GLuint binding = 0; binding < 3; ++binding) {
        for (const GLenum name : std::initializer_list<GLenum>{
                 GL_UNIFORM_BUFFER_BINDING,
                 GL_UNIFORM_BUFFER_START,
                 GL_UNIFORM_BUFFER_SIZE,
             }) {
            GLint64 value = 0;
            gl_function<PFNGLGETINTEGER64I_VPROC>("glGetInteger64i_v")(name, binding, &value);
            state.push_back({
                .name = "binding " + std::to_string(binding) + " " + std::to_string(name),
                .values = {value},
            });
        }
    }
    for (GLuint buffer = 0; buffer < 2; ++buffer) {
        const std::string prefix = "draw buffer " + std::to_string(buffer) + " ";
        if (features.buffer_masks()) {
            std::array<GLint, 4> mask{};
            gl_function<PFNGLGETINTEGERI_VPROC>("glGetIntegeri_v")(GL_COLOR_WRITEMASK, buffer,
                                                                   mask.data());
            state.push_back({.name = prefix + "mask", .values = {mask.begin(), mask.end()}});
            const GLboolean blending = gl_function<PFNGLISENABLEDIPROC>(
                features.mask_name("glIsEnabledi").c_str())(GL_BLEND, buffer);
            state.push_back({.name = prefix + "blend", .values = {blending}});
        }
        if (features.buffer_blend()) {
            for (const GLenum name : std::initializer_list<GLenum>{
                     GL_BLEND_SRC_RGB,
                     GL_BLEND_DST_RGB,
                     GL_BLEND_SRC_ALPHA,
                     GL_BLEND_DST_ALPHA,
                     GL_BLEND_EQUATION_RGB,
                     GL_BLEND_EQUATION_ALPHA,
                 }) {
                GLint value = 0;
                gl_function<PFNGLGETINTEGERI_VPROC>("glGetIntegeri_v")(name, buffer, &value);
                state.push_back({.name = prefix + std::to_string(name), .values = {value}});
            }
        }
    }
    return state;
}

bool same_state(const std::vector<StateValue>& before, const std::vector<StateValue>& after) {
    bool same = before.size() == after.size();
    for (std::size_t index = 0; same && index < before.size(); ++index) {
        if (before[index].values != after[index].values) {
            std::fprintf(stderr, "the renderer changed the state %s\n", before[index].name.c_str());
            same = false;
        }
    }
    return same;
}

// The program of the host.
GLuint make_host_program(OpenGlApi api) {
    const auto make = [api](GLenum type, const std::string& text) {
        const std::string source =
            (api == OpenGlApi::gles_30 ? "#version 300 es\nprecision highp float;\n"
                                       : "#version 330 core\n") +
            text;
        const char* start = source.c_str();
        const GLuint shader = gl_function<PFNGLCREATESHADERPROC>("glCreateShader")(type);
        gl_function<PFNGLSHADERSOURCEPROC>("glShaderSource")(shader, 1, &start, nullptr);
        gl_function<PFNGLCOMPILESHADERPROC>("glCompileShader")(shader);
        return shader;
    };
    const GLuint program = gl_function<PFNGLCREATEPROGRAMPROC>("glCreateProgram")();
    const auto attach = gl_function<PFNGLATTACHSHADERPROC>("glAttachShader");
    attach(program, make(GL_VERTEX_SHADER, "void main() { gl_Position = vec4(0.0); }"));
    attach(program, make(GL_FRAGMENT_SHADER, "out vec4 color; void main() { color = vec4(1.0); }"));
    gl_function<PFNGLLINKPROGRAMPROC>("glLinkProgram")(program);
    return program;
}

// Sets the state of a host that would spoil each draw and each copy of the
// renderer.
void set_hostile_state(OpenGlApi api, const Features& features) {
    if (features.depth_bounds) {
        // The depth of the target is not in these bounds.
        constexpr GLfloat depth = 1.0F;
        gl_function<PFNGLCLEARBUFFERFVPROC>("glClearBufferfv")(GL_DEPTH, 0, &depth);
        using SetBounds = void(APIENTRY*)(GLdouble nearest, GLdouble farthest);
        gl_function<SetBounds>("glDepthBoundsEXT")(0.0, 0.5);
    }
    const auto enable = gl_function<PFNGLENABLEPROC>("glEnable");
    for (const GLenum name : switches(features)) {
        enable(name);
    }
    gl_function<PFNGLDEPTHFUNCPROC>("glDepthFunc")(GL_NEVER);
    gl_function<PFNGLCULLFACEPROC>("glCullFace")(GL_FRONT_AND_BACK);
    gl_function<PFNGLSTENCILFUNCPROC>("glStencilFunc")(GL_NEVER, 1, 1);
    gl_function<PFNGLBLENDFUNCSEPARATEPROC>("glBlendFuncSeparate")(GL_ZERO, GL_DST_COLOR,
                                                                   GL_DST_ALPHA, GL_SRC_COLOR);
    gl_function<PFNGLBLENDEQUATIONSEPARATEPROC>("glBlendEquationSeparate")(GL_FUNC_SUBTRACT,
                                                                           GL_MAX);
    gl_function<PFNGLCOLORMASKPROC>("glColorMask")(GL_FALSE, GL_TRUE, GL_FALSE, GL_TRUE);
    if (features.buffer_masks()) {
        gl_function<PFNGLCOLORMASKIPROC>(features.mask_name("glColorMaski").c_str())(
            1, GL_TRUE, GL_FALSE, GL_FALSE, GL_TRUE);
        gl_function<PFNGLDISABLEIPROC>(features.mask_name("glDisablei").c_str())(GL_BLEND, 1);
    }
    if (features.buffer_blend()) {
        gl_function<PFNGLBLENDFUNCSEPARATEIPROC>(
            features.blend_name("glBlendFuncSeparatei").c_str())(1, GL_ONE, GL_ONE, GL_ZERO,
                                                                 GL_ONE);
        gl_function<PFNGLBLENDEQUATIONSEPARATEIPROC>(
            features.blend_name("glBlendEquationSeparatei").c_str())(1, GL_MIN, GL_MAX);
    }
    if (!features.es) {
        gl_function<PFNGLPOLYGONMODEPROC>("glPolygonMode")(GL_FRONT_AND_BACK, GL_LINE);
        gl_function<PFNGLLOGICOPPROC>("glLogicOp")(GL_INVERT);
        // The first index of most quads.
        gl_function<PFNGLPRIMITIVERESTARTINDEXPROC>("glPrimitiveRestartIndex")(0);
    }
    gl_function<PFNGLSAMPLECOVERAGEPROC>("glSampleCoverage")(0.0F, GL_FALSE);
    if (!features.es || features.version >= 31) {
        gl_function<PFNGLSAMPLEMASKIPROC>("glSampleMaski")(0, 0);
    }
    if (features.sample_shading) {
        gl_function<PFNGLMINSAMPLESHADINGPROC>(features.es && features.version < 32
                                                   ? "glMinSampleShadingOES"
                                                   : "glMinSampleShading")(1.0F);
    }
    if (features.clip_control) {
        gl_function<PFNGLCLIPCONTROLPROC>(features.es ? "glClipControlEXT" : "glClipControl")(
            GL_UPPER_LEFT, GL_ZERO_TO_ONE);
    }
    gl_function<PFNGLVIEWPORTPROC>("glViewport")(5, 6, 7, 8);
    gl_function<PFNGLSCISSORPROC>("glScissor")(1, 2, 3, 4);

    std::array<GLuint, 5> buffers{};
    gl_function<PFNGLGENBUFFERSPROC>("glGenBuffers")(5, buffers.data());
    const auto bind_buffer = gl_function<PFNGLBINDBUFFERPROC>("glBindBuffer");
    const auto buffer_data = gl_function<PFNGLBUFFERDATAPROC>("glBufferData");
    GLuint vertex_array = 0;
    gl_function<PFNGLGENVERTEXARRAYSPROC>("glGenVertexArrays")(1, &vertex_array);
    gl_function<PFNGLBINDVERTEXARRAYPROC>("glBindVertexArray")(vertex_array);
    bind_buffer(GL_ELEMENT_ARRAY_BUFFER, buffers[0]);
    bind_buffer(GL_ARRAY_BUFFER, buffers[1]);
    bind_buffer(GL_PIXEL_UNPACK_BUFFER, buffers[2]);
    buffer_data(GL_PIXEL_UNPACK_BUFFER, 4, nullptr, GL_STATIC_DRAW);
    bind_buffer(GL_UNIFORM_BUFFER, buffers[3]);
    buffer_data(GL_UNIFORM_BUFFER, 1024, nullptr, GL_STATIC_DRAW);
    // Binding 0 has a part of the buffer, and binding 1 all of it.
    gl_function<PFNGLBINDBUFFERRANGEPROC>("glBindBufferRange")(GL_UNIFORM_BUFFER, 0, buffers[3],
                                                               256, 128);
    gl_function<PFNGLBINDBUFFERBASEPROC>("glBindBufferBase")(GL_UNIFORM_BUFFER, 1, buffers[3]);
    bind_buffer(GL_UNIFORM_BUFFER, buffers[4]);

    const auto pixel_store = gl_function<PFNGLPIXELSTOREIPROC>("glPixelStorei");
    pixel_store(GL_UNPACK_ALIGNMENT, 8);
    pixel_store(GL_UNPACK_ROW_LENGTH, 100);
    pixel_store(GL_UNPACK_SKIP_ROWS, 3);
    pixel_store(GL_UNPACK_SKIP_PIXELS, 2);

    std::array<GLuint, 2> textures{};
    std::array<GLuint, 2> samplers{};
    gl_function<PFNGLGENTEXTURESPROC>("glGenTextures")(2, textures.data());
    gl_function<PFNGLGENSAMPLERSPROC>("glGenSamplers")(2, samplers.data());
    for (GLuint unit = 0; unit < 2; ++unit) {
        gl_function<PFNGLACTIVETEXTUREPROC>("glActiveTexture")(GL_TEXTURE0 + unit);
        gl_function<PFNGLBINDTEXTUREPROC>("glBindTexture")(GL_TEXTURE_2D, textures.at(unit));
        gl_function<PFNGLBINDSAMPLERPROC>("glBindSampler")(unit, samplers.at(unit));
    }
    gl_function<PFNGLUSEPROGRAMPROC>("glUseProgram")(make_host_program(api));
    CHECK(gl_function<PFNGLGETERRORPROC>("glGetError")() == GL_NO_ERROR);
}

void check_host_state(OpenGlApi api, TargetKind kind) {
    OpenGlContext opengl(api);
    REQUIRE(opengl.ok());
    const ColorImage expected = draw_mixed_page(opengl, kind);

    const Features features(api);
    if (!features.es) {
        // The samples and the sRGB format change no pixel. OpenGL ES always
        // converts the colors for an sRGB framebuffer.
        CHECK(expected.bytes == draw_mixed_page(opengl).bytes);
    }
    opengl.bind_target(64, 64, white, kind);
    set_hostile_state(api, features);
    const std::vector<StateValue> before = read_state(features);
    const auto unchanged = [&] { return same_state(before, read_state(features)); };
    {
        const Renderer renderer;
        REQUIRE(renderer.ok());
        CHECK(unchanged());
        const Page page(renderer, mixed_css, mixed_body);
        REQUIRE(page.ok());
        const rkui_draw_list list = page.draw_list();
        CHECK(list.group_count == 1);
        CHECK(has_material(list, RKUI_MATERIAL_GLYPH_COVERAGE));
        CHECK(has_material(list, RKUI_MATERIAL_TEXTURED));
        CHECK(rkui_opengl_renderer_upload(renderer.get(), &list) == RKUI_OK);
        CHECK(unchanged());
        CHECK(rkui_opengl_renderer_draw(renderer.get(), 64, 64) == RKUI_OK);
        CHECK(unchanged());
    }
    CHECK(unchanged());
    CHECK(gl_function<PFNGLGETERRORPROC>("glGetError")() == GL_NO_ERROR);
    CHECK(opengl.read_target().bytes == expected.bytes);
}

} // namespace

TEST_CASE("the state of the host changes no pixel, and the renderer puts it back") {
    for (const OpenGlApi api : both_apis) {
        check_host_state(api, TargetKind::plain);
        check_host_state(api, TargetKind::multisample_srgb);
    }
}

namespace {

// The calls of the next renderer that ask OpenGL for a value, and its calls
// that name a switch that WebGL does not have.
std::map<std::string, int> questions;
int unknown_switches = 0;

// Two unpack settings that only WebGL has: UNPACK_FLIP_Y_WEBGL and
// UNPACK_PREMULTIPLY_ALPHA_WEBGL. They change the pixels of each copy.
constexpr GLenum unpack_flip_y = 0x9240;
constexpr GLenum unpack_premultiply_alpha = 0x9241;
std::map<GLenum, GLint> webgl_unpack;
int changed_copies = 0;

void APIENTRY count_integer(GLenum name, GLint* values) {
    ++questions["glGetIntegerv"];
    if (const auto setting = webgl_unpack.find(name); setting != webgl_unpack.end()) {
        *values = setting->second;
        return;
    }
    const auto get = gl_function<PFNGLGETINTEGERVPROC>("glGetIntegerv");
    get(name, values);
}

void APIENTRY count_indexed_integer(GLenum name, GLuint index, GLint* values) {
    ++questions["glGetIntegeri_v"];
    const auto get = gl_function<PFNGLGETINTEGERI_VPROC>("glGetIntegeri_v");
    get(name, index, values);
}

void APIENTRY count_large_integer(GLenum name, GLuint index, GLint64* values) {
    ++questions["glGetInteger64i_v"];
    const auto get = gl_function<PFNGLGETINTEGER64I_VPROC>("glGetInteger64i_v");
    get(name, index, values);
}

GLboolean APIENTRY count_is_enabled(GLenum name) {
    ++questions["glIsEnabled"];
    unknown_switches += name == GL_PRIMITIVE_RESTART_FIXED_INDEX ? 1 : 0;
    return gl_function<PFNGLISENABLEDPROC>("glIsEnabled")(name);
}

GLboolean APIENTRY count_is_program(GLuint program) {
    ++questions["glIsProgram"];
    return gl_function<PFNGLISPROGRAMPROC>("glIsProgram")(program);
}

GLenum APIENTRY count_status(GLenum target) {
    ++questions["glCheckFramebufferStatus"];
    return gl_function<PFNGLCHECKFRAMEBUFFERSTATUSPROC>("glCheckFramebufferStatus")(target);
}

void APIENTRY count_enable(GLenum name) {
    unknown_switches += name == GL_PRIMITIVE_RESTART_FIXED_INDEX ? 1 : 0;
    gl_function<PFNGLENABLEPROC>("glEnable")(name);
}

void APIENTRY count_disable(GLenum name) {
    unknown_switches += name == GL_PRIMITIVE_RESTART_FIXED_INDEX ? 1 : 0;
    gl_function<PFNGLDISABLEPROC>("glDisable")(name);
}

const GLubyte* APIENTRY tell_webgl(GLenum name) {
    return name == GL_VERSION
               ? reinterpret_cast<const GLubyte*>("OpenGL ES 3.0 (WebGL 2.0 (Some browser))")
               : gl_function<PFNGLGETSTRINGPROC>("glGetString")(name);
}

void APIENTRY store_webgl_unpack(GLenum name, GLint value) {
    if (const auto setting = webgl_unpack.find(name); setting != webgl_unpack.end()) {
        setting->second = value;
        return;
    }
    gl_function<PFNGLPIXELSTOREIPROC>("glPixelStorei")(name, value);
}

void APIENTRY count_changed_copy(GLenum target, GLint level, GLint left, GLint top, GLsizei width,
                                 GLsizei height, GLenum format, GLenum type, const void* pixels) {
    const bool changes =
        std::ranges::any_of(webgl_unpack, [](const auto& setting) { return setting.second != 0; });
    changed_copies += changes ? 1 : 0;
    gl_function<PFNGLTEXSUBIMAGE2DPROC>("glTexSubImage2D")(target, level, left, top, width, height,
                                                           format, type, pixels);
}

// The name of glIsEnabledi in the context: some contexts have it from an
// extension.
std::string is_enabled_i;

GLboolean APIENTRY count_is_enabled_i(GLenum name, GLuint index) {
    ++questions[is_enabled_i];
    return gl_function<PFNGLISENABLEDIPROC>(is_enabled_i.c_str())(name, index);
}

rkui_opengl_function get_counted_function(const char* name) {
    const std::string_view text(name);
    if (text.starts_with("glIsEnabledi") && OpenGlContext::get_function(name) != nullptr) {
        is_enabled_i = name;
        return reinterpret_cast<rkui_opengl_function>(&count_is_enabled_i);
    }
    if (text == "glGetIntegerv") {
        return reinterpret_cast<rkui_opengl_function>(&count_integer);
    }
    if (text == "glGetIntegeri_v") {
        return reinterpret_cast<rkui_opengl_function>(&count_indexed_integer);
    }
    if (text == "glGetInteger64i_v") {
        return reinterpret_cast<rkui_opengl_function>(&count_large_integer);
    }
    if (text == "glIsEnabled") {
        return reinterpret_cast<rkui_opengl_function>(&count_is_enabled);
    }
    if (text == "glIsProgram") {
        return reinterpret_cast<rkui_opengl_function>(&count_is_program);
    }
    if (text == "glCheckFramebufferStatus") {
        return reinterpret_cast<rkui_opengl_function>(&count_status);
    }
    if (text == "glEnable") {
        return reinterpret_cast<rkui_opengl_function>(&count_enable);
    }
    if (text == "glDisable") {
        return reinterpret_cast<rkui_opengl_function>(&count_disable);
    }
    return OpenGlContext::get_function(name);
}

rkui_opengl_function get_webgl_function(const char* name) {
    const std::string_view text(name);
    if (text == "glGetString") {
        return reinterpret_cast<rkui_opengl_function>(&tell_webgl);
    }
    if (text == "glPixelStorei") {
        return reinterpret_cast<rkui_opengl_function>(&store_webgl_unpack);
    }
    if (text == "glTexSubImage2D") {
        return reinterpret_cast<rkui_opengl_function>(&count_changed_copy);
    }
    return get_counted_function(name);
}

int asked() {
    int count = 0;
    for (const auto& [name, calls] : questions) {
        std::fprintf(stderr, "%s: %d calls\n", name.c_str(), calls);
        count += calls;
    }
    return count;
}

// Draws frames for a host that does not need its state back.
void check_no_state_saving(OpenGlContext& opengl, OpenGlApi api) {
    const ColorImage expected = draw_mixed_page(opengl);
    opengl.bind_target(64, 64, white);
    const GLint target = integer(GL_DRAW_FRAMEBUFFER_BINDING);
    const Features features(api);
    set_hostile_state(api, features);
    const Renderer renderer(&get_counted_function);
    REQUIRE(renderer.ok());
    CHECK(rkui_opengl_renderer_set_state_saving(renderer.get(), 0) == RKUI_OK);
    const Page page(renderer, mixed_css, mixed_body);
    REQUIRE(page.ok());
    const auto draw = [&] {
        const rkui_draw_list list = page.draw_list();
        CHECK(list.changed != 0);
        CHECK(list.group_count == 1);
        CHECK(rkui_opengl_renderer_upload(renderer.get(), &list) == RKUI_OK);
        gl_function<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer")(GL_DRAW_FRAMEBUFFER,
                                                                   static_cast<GLuint>(target));
        CHECK(rkui_opengl_renderer_draw(renderer.get(), 64, 64) == RKUI_OK);
        CHECK(integer(GL_DRAW_FRAMEBUFFER_BINDING) == target);
    };
    draw();
    CHECK(opengl.read_target().bytes == expected.bytes);

    // The first frame asks if OpenGL can draw in the new picture of the
    // group. The next one asks nothing.
    set_class(page, "group", "off");
    CHECK(rkui_update(page.context(), 0.016F) == RKUI_OK);
    questions.clear();
    draw();
    CHECK(asked() == 0);

    // With the state saving on again, the questions come back.
    CHECK(rkui_opengl_renderer_set_state_saving(renderer.get(), 1) == RKUI_OK);
    CHECK(rkui_opengl_renderer_draw(renderer.get(), 64, 64) == RKUI_OK);
    CHECK(asked() > 0);
    questions.clear();
    CHECK(gl_function<PFNGLGETERRORPROC>("glGetError")() == GL_NO_ERROR);
}

// The state of a new context, but for the viewport and the scissor rectangle,
// which the host sets.
std::vector<StateValue> read_new_state(const Features& features) {
    std::vector<StateValue> state = read_state(features);
    std::erase_if(state, [](const StateValue& value) {
        return value.name == "value " + std::to_string(GL_VIEWPORT) ||
               value.name == "value " + std::to_string(GL_SCISSOR_BOX);
    });
    return state;
}

// After a call with no state saving, the context has the state of a new one.
void check_state_after_draw(OpenGlApi api) {
    OpenGlContext opengl(api);
    REQUIRE(opengl.ok());
    const Features features(api);
    const Renderer renderer;
    REQUIRE(renderer.ok());
    CHECK(rkui_opengl_renderer_set_state_saving(renderer.get(), 0) == RKUI_OK);
    const Page page(renderer, mixed_css, mixed_body);
    REQUIRE(page.ok());
    opengl.bind_target(64, 64, white);
    const auto bind = gl_function<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer");
    const auto target = static_cast<GLuint>(integer(GL_DRAW_FRAMEBUFFER_BINDING));
    bind(GL_DRAW_FRAMEBUFFER, 0);
    const std::vector<StateValue> before = read_new_state(features);
    const rkui_draw_list list = page.draw_list();
    CHECK(rkui_opengl_renderer_upload(renderer.get(), &list) == RKUI_OK);
    CHECK(same_state(before, read_new_state(features)));
    bind(GL_DRAW_FRAMEBUFFER, target);
    CHECK(rkui_opengl_renderer_draw(renderer.get(), 64, 64) == RKUI_OK);
    bind(GL_DRAW_FRAMEBUFFER, 0);
    CHECK(same_state(before, read_new_state(features)));
    CHECK(gl_function<PFNGLGETERRORPROC>("glGetError")() == GL_NO_ERROR);
}

} // namespace

TEST_CASE("with no state saving, a frame asks OpenGL for nothing and has the same pixels") {
    for_each_api(&check_no_state_saving);
}

TEST_CASE("with no state saving, the renderer leaves the state of a new context") {
    for (const OpenGlApi api : both_apis) {
        check_state_after_draw(api);
    }
}

namespace {

// Draws a frame in a context that says that it is WebGL, and that belongs to a
// page that turns its own images around.
void check_webgl(OpenGlContext& opengl, const ColorImage& expected, std::uint32_t save) {
    unknown_switches = 0;
    changed_copies = 0;
    webgl_unpack = {{unpack_flip_y, 1}, {unpack_premultiply_alpha, 1}};
    const Renderer renderer(&get_webgl_function);
    REQUIRE(renderer.ok());
    CHECK(rkui_opengl_renderer_set_state_saving(renderer.get(), save) == RKUI_OK);
    const Page page(renderer, mixed_css, mixed_body);
    REQUIRE(page.ok());
    opengl.bind_target(64, 64, white);
    const auto target = static_cast<GLuint>(integer(GL_DRAW_FRAMEBUFFER_BINDING));
    const rkui_draw_list list = page.draw_list();
    CHECK(rkui_opengl_renderer_upload(renderer.get(), &list) == RKUI_OK);
    gl_function<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer")(GL_DRAW_FRAMEBUFFER, target);
    CHECK(rkui_opengl_renderer_draw(renderer.get(), 64, 64) == RKUI_OK);
    CHECK(opengl.read_target().bytes == expected.bytes);
    CHECK(unknown_switches == 0);
    CHECK(changed_copies == 0);
    // The settings of the page, or those of a new context.
    const GLint left = save != 0 ? 1 : 0;
    CHECK(webgl_unpack.at(unpack_flip_y) == left);
    CHECK(webgl_unpack.at(unpack_premultiply_alpha) == left);
    webgl_unpack.clear();
    questions.clear();
}

} // namespace

TEST_CASE("the renderer uses the switches and the unpack settings of WebGL 2") {
    OpenGlContext opengl(OpenGlApi::gles_30);
    REQUIRE(opengl.ok());
    const ColorImage expected = draw_mixed_page(opengl);
    check_webgl(opengl, expected, 1);
    check_webgl(opengl, expected, 0);
    CHECK(gl_function<PFNGLGETERRORPROC>("glGetError")() == GL_NO_ERROR);
}

namespace {

// Moves a window to a screen with twice the pixels and back, with no new draw
// list from the library.
void check_new_ratio(OpenGlContext& opengl, OpenGlApi /*api*/) {
    const ColorImage expected = draw_mixed_page(opengl);
    const Renderer renderer;
    REQUIRE(renderer.ok());
    const Page page(renderer, mixed_css, mixed_body);
    REQUIRE(page.ok());
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    CHECK(rkui_opengl_renderer_set_pixel_ratio(renderer.get(), 2.0F) == RKUI_OK);
    // Until the next upload, the draws have the old ratio.
    opengl.bind_target(64, 64, white);
    CHECK(rkui_opengl_renderer_draw(renderer.get(), 64, 64) == RKUI_OK);
    CHECK(opengl.read_target().bytes == expected.bytes);

    opengl.bind_target(128, 128, white);
    CHECK(rkui_update(page.context(), 0.016F) == RKUI_OK);
    CHECK(page.draw_list().changed == 0);
    draw_page(renderer, page, 128, 128);
    const ColorImage large = opengl.read_target();
    // Both sides of the edges of the blue box in the yellow one, in the group:
    // the picture has no blur.
    CHECK(same_color(large.at(67, 100), {255, 255, 128, 255}));
    CHECK(same_color(large.at(68, 100), {128, 128, 255, 255}));
    CHECK(same_color(large.at(79, 100), {128, 128, 255, 255}));
    CHECK(same_color(large.at(80, 100), {255, 255, 128, 255}));

    CHECK(rkui_opengl_renderer_set_pixel_ratio(renderer.get(), 0.0F) == RKUI_OK);
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    CHECK(opengl.read_target().bytes == expected.bytes);
}

} // namespace

TEST_CASE("a new pixel ratio applies from the next upload") {
    for_each_api(&check_new_ratio);
}

namespace {

// A program that the host deleted while it is current is gone after the
// calls of the renderer.
void check_deleted_program(OpenGlContext& opengl, OpenGlApi api) {
    const ColorImage expected = draw_mixed_page(opengl);
    const Renderer renderer;
    REQUIRE(renderer.ok());
    const Page page(renderer, mixed_css, mixed_body);
    REQUIRE(page.ok());
    opengl.bind_target(64, 64, white);
    const GLuint program = make_host_program(api);
    gl_function<PFNGLUSEPROGRAMPROC>("glUseProgram")(program);
    gl_function<PFNGLDELETEPROGRAMPROC>("glDeleteProgram")(program);
    draw_page(renderer, page);
    CHECK(integer(GL_CURRENT_PROGRAM) == 0);
    CHECK(opengl.read_target().bytes == expected.bytes);
}

} // namespace

TEST_CASE("a current program that the host deleted gives no error") {
    for_each_api(&check_deleted_program);
}

namespace {

// Draws the first list of a new page, which has no changes and no commands,
// after the renderer drew another page.
void check_new_page(OpenGlContext& opengl, OpenGlApi /*api*/) {
    const Renderer renderer;
    REQUIRE(renderer.ok());
    opengl.bind_target(64, 64, white);
    const ColorImage empty = opengl.read_target();
    {
        const Page page(renderer, mixed_css, mixed_body);
        REQUIRE(page.ok());
        draw_page(renderer, page);
    }
    const Page page(renderer, mixed_css, mixed_body, PageStart::no_update);
    REQUIRE(page.ok());
    CHECK(page.draw_list().changed == 0);
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    CHECK(opengl.read_target().bytes == empty.bytes);
}

// The host leaves out the upload of the frame in which the textures go.
void check_skipped_upload(OpenGlContext& opengl, OpenGlApi /*api*/) {
    const Renderer renderer;
    REQUIRE(renderer.ok());
    const Page page(renderer, mixed_css, mixed_body);
    REQUIRE(page.ok());
    opengl.bind_target(64, 64, white);
    const ColorImage empty = opengl.read_target();
    draw_page(renderer, page);
    CHECK(rkui_document_unload(page.context(), page.document()) == RKUI_OK);
    CHECK(rkui_update(page.context(), 0.016F) == RKUI_OK);
    CHECK(page.draw_list().changed != 0);
    CHECK(rkui_update(page.context(), 0.016F) == RKUI_OK);
    CHECK(page.draw_list().changed == 0);
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    CHECK(opengl.read_target().bytes == empty.bytes);
}

} // namespace

TEST_CASE("the renderer does not draw textures that are gone") {
    for_each_api(&check_new_page);
    for_each_api(&check_skipped_upload);
}

namespace {

// Gives a texture an update that is too large for the memory.
void lose_update(const rkui_texture_interface& textures, std::uint64_t texture) {
    constexpr std::uint32_t size = 1U << 22U;
    constexpr Pixel pixel{};
    textures.update(textures.user_data, texture, 0, 0, size, size, pixel.data(), pixel.size());
}

// The pixels of the mixed page with the group in red.
ColorImage draw_red_group(OpenGlContext& opengl) {
    const Renderer renderer;
    CHECK(renderer.ok());
    const Page page(renderer, std::string(mixed_css) + "#group { background: #c00000; }",
                    mixed_body);
    CHECK(page.ok());
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    return opengl.read_target();
}

void check_lost_update(OpenGlContext& opengl, OpenGlApi /*api*/) {
    const Renderer renderer;
    REQUIRE(renderer.ok());
    const Page page(renderer, mixed_css, mixed_body);
    REQUIRE(page.ok());
    opengl.bind_target(64, 64, white);
    const ColorImage empty = opengl.read_target();
    draw_page(renderer, page);

    const rkui_texture_interface textures = renderer.textures();
    std::uint64_t texture = 0;
    REQUIRE(textures.create(textures.user_data, 1, 1, RKUI_TEXTURE_FORMAT_RGBA8, &texture) ==
            RKUI_OK);
    draw_page(renderer, page);

    // A change comes with the update.
    set_class(page, "group", "off");
    lose_update(textures, texture);
    CHECK(rkui_update(page.context(), 0.016F) == RKUI_OK);
    rkui_draw_list list = page.draw_list();
    CHECK(rkui_opengl_renderer_upload(renderer.get(), &list) == RKUI_ERROR_OUT_OF_MEMORY);
    CHECK(rkui_update(page.context(), 0.016F) == RKUI_OK);
    CHECK(page.draw_list().changed == 0);
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    const ColorImage changed = opengl.read_target();
    CHECK(changed.bytes == draw_red_group(opengl).bytes);

    // The textures of the last commands go with the update.
    CHECK(rkui_document_unload(page.context(), page.document()) == RKUI_OK);
    lose_update(textures, texture);
    CHECK(rkui_update(page.context(), 0.016F) == RKUI_OK);
    list = page.draw_list();
    CHECK(rkui_opengl_renderer_upload(renderer.get(), &list) == RKUI_ERROR_OUT_OF_MEMORY);
    opengl.bind_target(64, 64, white);
    CHECK(rkui_opengl_renderer_draw(renderer.get(), 64, 64) == RKUI_OK);
    CHECK(opengl.read_target().bytes == empty.bytes);
    textures.destroy(textures.user_data, texture);
}

} // namespace

TEST_CASE("after a lost texture update, the next frame has all changes") {
    for_each_api(&check_lost_update);
}

namespace {

void check_textures_without_context(OpenGlContext& opengl, OpenGlApi /*api*/) {
    const ColorImage expected = draw_mixed_page(opengl);
    const Renderer renderer;
    REQUIRE(renderer.ok());
    {
        opengl.make_current(false);
        const Page page(renderer, mixed_css, mixed_body);
        REQUIRE(page.ok());
        opengl.make_current(true);
        opengl.bind_target(64, 64, white);
        draw_page(renderer, page);
        CHECK(opengl.read_target().bytes == expected.bytes);
        opengl.make_current(false);
    }
    {
        // This page goes before the renderer copied its textures.
        const Page page(renderer, mixed_css, mixed_body);
        REQUIRE(page.ok());
    }
    // The pages are gone, with their textures. The next page can get
    // handles that the old ones had.
    const Page page(renderer, mixed_css, mixed_body);
    REQUIRE(page.ok());
    opengl.make_current(true);
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    CHECK(opengl.read_target().bytes == expected.bytes);
}

} // namespace

TEST_CASE("the library can change textures while no context is current") {
    for_each_api(&check_textures_without_context);
}

namespace {

void check_frame_without_changes(OpenGlContext& opengl, OpenGlApi /*api*/) {
    const Renderer renderer;
    REQUIRE(renderer.ok());
    const Page page(renderer, mixed_css, mixed_body);
    REQUIRE(page.ok());
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    const ColorImage first = opengl.read_target();

    CHECK(rkui_update(page.context(), 0.016F) == RKUI_OK);
    CHECK(page.draw_list().changed == 0);
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    CHECK(opengl.read_target().bytes == first.bytes);

    // The top left corner of the draw list stays at the top left corner.
    opengl.bind_target(80, 100, white);
    draw_page(renderer, page, 80, 100);
    const ColorImage larger = opengl.read_target();
    bool same = true;
    for (std::uint32_t row = 0; row < 64; ++row) {
        for (std::uint32_t column = 0; column < 64; ++column) {
            same = same && larger.at(column, row) == first.at(column, row);
        }
    }
    CHECK(same);
}

} // namespace

TEST_CASE("a frame with no changes draws the last upload, also into another framebuffer") {
    for_each_api(&check_frame_without_changes);
}

namespace {

// A state of the mixed page.
struct Step {
    const char* text;
    const char* image_class;
    const char* group_class;
};

// The pixels of a new page in this state, with a new renderer.
ColorImage draw_step(OpenGlContext& opengl, const std::string& css, const Step& step) {
    const Renderer renderer;
    CHECK(renderer.ok());
    const std::string body = std::string("<div id='text'>") + step.text +
                             "</div><div id='gradient'></div><div id='clip'>"
                             "<div id='image' class='" +
                             step.image_class + "'></div></div><div id='group' class='" +
                             step.group_class +
                             "'><div id='inner'></div><div id='dot'></div></div>";
    const Page page(renderer, css, body, 160.0F, 128.0F);
    CHECK(page.ok());
    opengl.bind_target(160, 128, white);
    draw_page(renderer, page, 160, 128);
    return opengl.read_target();
}

void check_changes(OpenGlContext& opengl, OpenGlApi /*api*/) {
    const std::string css = std::string(mixed_css) + "#image.off { background: #102030; }"
                                                     "#group.empty { background: transparent; }"
                                                     "#group.wide { width: 100px; opacity: 0.25; }"
                                                     "#group.small { width: 20px; height: 12px; }"
                                                     "#group.tall { height: 70px; }";
    // The picture of the group keeps its texture in the second step. It gets a
    // wider one in the fifth step and a higher one in the last step.
    constexpr std::array<Step, 6> steps{
        {
            {.text = "Menu", .image_class = "", .group_class = ""},
            {.text = "Quit", .image_class = "off", .group_class = "empty"},
            {.text = "Quit now", .image_class = "off", .group_class = "empty wide"},
            {.text = "Menu", .image_class = "", .group_class = "empty small"},
            {.text = "Play", .image_class = "off", .group_class = "wide"},
            {.text = "Play", .image_class = "off", .group_class = "wide tall"},
        },
    };
    const Renderer renderer;
    REQUIRE(renderer.ok());
    const Page page(renderer, css, mixed_body, 160.0F, 128.0F);
    REQUIRE(page.ok());
    for (const Step& step : steps) {
        CHECK(rkui_element_set_text(page.context(), page.element("text"), step.text,
                                    std::string_view(step.text).size()) == RKUI_OK);
        set_class(page, "image", step.image_class);
        set_class(page, "group", step.group_class);
        CHECK(rkui_update(page.context(), 0.016F) == RKUI_OK);
        opengl.bind_target(160, 128, white);
        draw_page(renderer, page, 160, 128);
        CHECK(page.draw_list().group_count == 1);
        const ColorImage changed = opengl.read_target();
        CHECK(draw_step(opengl, css, step).bytes == changed.bytes);
    }
}

} // namespace

TEST_CASE("changes of texts, images and groups show in the next frame") {
    for_each_api(&check_changes);
}

namespace {

void check_sliced_edges(OpenGlContext& opengl, OpenGlApi /*api*/) {
    const Renderer renderer;
    REQUIRE(renderer.ok());
    // With a scale of 2, the filter reads past the edge of the image at
    // the edge pixels.
    const Page page(renderer,
                    "div { width: 32px; height: 32px; transform: scale(2); transform-origin: 0 0;"
                    " -rk-nine-slice: url(images/frame_gray.png) 5; }",
                    "<div></div>");
    REQUIRE(page.ok());
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    const ColorImage image = opengl.read_target();
    CHECK(same_color(image.at(0, 0), {20, 20, 20, 255}));
    CHECK(same_color(image.at(0, 32), {120, 120, 120, 255}));
    CHECK(same_color(image.at(63, 32), {160, 160, 160, 255}));
    CHECK(same_color(image.at(63, 63), {0, 0, 0, 255}));
}

} // namespace

TEST_CASE("the edges of a sliced image do not mix with its other side") {
    for_each_api(&check_sliced_edges);
}

namespace {

// What the driver of the next tests tells and gets.
constexpr GLint told_alignment = 256;
bool blocks_are_aligned = true;
int bound_blocks = 0;
bool framebuffer_is_complete = true;
GLint told_texture_size = 0;
std::string_view missing_function;

void APIENTRY tell_integer(GLenum name, GLint* values) {
    if (name == GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT) {
        *values = told_alignment;
        return;
    }
    if (name == GL_MAX_TEXTURE_SIZE && told_texture_size != 0) {
        *values = told_texture_size;
        return;
    }
    gl_function<PFNGLGETINTEGERVPROC>("glGetIntegerv")(name, values);
}

// A function that makes objects, of a driver with no memory.
void APIENTRY make_nothing(GLsizei count, GLuint* names) {
    std::fill_n(names, count, 0U);
}

void APIENTRY check_block(GLenum target, GLuint index, GLuint buffer, GLintptr offset,
                          GLsizeiptr size) {
    blocks_are_aligned = blocks_are_aligned && offset % told_alignment == 0;
    ++bound_blocks;
    gl_function<PFNGLBINDBUFFERRANGEPROC>("glBindBufferRange")(target, index, buffer, offset, size);
}

GLenum APIENTRY tell_framebuffer_status(GLenum target) {
    return framebuffer_is_complete
               ? gl_function<PFNGLCHECKFRAMEBUFFERSTATUSPROC>("glCheckFramebufferStatus")(target)
               : GL_FRAMEBUFFER_UNSUPPORTED;
}

rkui_opengl_function get_told_function(const char* name) {
    const std::string_view text(name);
    if (text == missing_function) {
        return text.starts_with("glGen") ? reinterpret_cast<rkui_opengl_function>(&make_nothing)
                                         : nullptr;
    }
    if (text == "glGetIntegerv") {
        return reinterpret_cast<rkui_opengl_function>(&tell_integer);
    }
    if (text == "glBindBufferRange") {
        return reinterpret_cast<rkui_opengl_function>(&check_block);
    }
    if (text == "glCheckFramebufferStatus") {
        return reinterpret_cast<rkui_opengl_function>(&tell_framebuffer_status);
    }
    return OpenGlContext::get_function(name);
}

} // namespace

TEST_CASE("each uniform block starts at a multiple of the alignment of the driver") {
    OpenGlContext opengl(OpenGlApi::gl_33_core);
    REQUIRE(opengl.ok());
    const ColorImage expected = draw_mixed_page(opengl);
    const Renderer renderer(&get_told_function);
    REQUIRE(renderer.ok());
    const Page page(renderer, mixed_css, mixed_body);
    REQUIRE(page.ok());
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    CHECK(bound_blocks > 0);
    CHECK(blocks_are_aligned);
    CHECK(opengl.read_target().bytes == expected.bytes);
}

TEST_CASE("create gives an error when the driver cannot make an object") {
    OpenGlContext opengl(OpenGlApi::gl_33_core);
    REQUIRE(opengl.ok());
    for (const char* function :
         {"glGenVertexArrays", "glGenBuffers", "glGenFramebuffers", "glGenSamplers"}) {
        missing_function = function;
        rkui_opengl_renderer* renderer = nullptr;
        CHECK(rkui_opengl_renderer_create(&get_told_function, &renderer) ==
              RKUI_ERROR_OUT_OF_MEMORY);
        CHECK(renderer == nullptr);
    }
    missing_function = {};
}

namespace {

// Some contexts name an extension but do not have all its functions, for
// example WebGL 2.
void check_missing_extension(OpenGlContext& opengl, OpenGlApi api) {
    const ColorImage expected = draw_mixed_page(opengl);
    const Features features(api);
    if (!features.blend_extension || features.version >= (features.es ? 32 : 40)) {
        return;
    }
    const std::string function = features.blend_name("glBlendFuncSeparatei");
    missing_function = function;
    const Renderer renderer(&get_told_function);
    missing_function = {};
    REQUIRE(renderer.ok());
    const Page page(renderer, mixed_css, mixed_body);
    REQUIRE(page.ok());
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    CHECK(opengl.read_target().bytes == expected.bytes);
}

void check_large_image(OpenGlContext& opengl, OpenGlApi /*api*/) {
    // The image has 2 x 2 pixels.
    for (const GLint size : {1, 2}) {
        told_texture_size = size;
        const Renderer renderer(&get_told_function);
        told_texture_size = 0;
        REQUIRE(renderer.ok());
        const Page page(renderer,
                        "div { width: 64px; height: 64px;"
                        " background: url(images/check.png) 0 0 / 64px 64px; }",
                        "<div></div>");
        REQUIRE(page.ok());
        opengl.bind_target(64, 64, white);
        draw_page(renderer, page);
        const bool is_white = opengl.read_target().at(2, 2) == Pixel{255, 255, 255, 255};
        CHECK(is_white == (size == 1));
    }
}

} // namespace

TEST_CASE("an extension with a missing function is as no extension") {
    for_each_api(&check_missing_extension);
}

TEST_CASE("an image that is too large for the driver draws nothing") {
    for_each_api(&check_large_image);
}

TEST_CASE("upload gives an error when the driver cannot draw the picture of a group") {
    OpenGlContext opengl(OpenGlApi::gl_33_core);
    REQUIRE(opengl.ok());
    const ColorImage expected = draw_mixed_page(opengl);
    const Renderer renderer(&get_told_function);
    REQUIRE(renderer.ok());
    const Page page(renderer, mixed_css, mixed_body);
    REQUIRE(page.ok());
    opengl.bind_target(64, 64, white);
    const ColorImage empty = opengl.read_target();
    rkui_draw_list list = page.draw_list();
    framebuffer_is_complete = false;
    CHECK(rkui_opengl_renderer_upload(renderer.get(), &list) == RKUI_ERROR_OUT_OF_MEMORY);
    framebuffer_is_complete = true;
    CHECK(rkui_opengl_renderer_draw(renderer.get(), 64, 64) == RKUI_OK);
    CHECK(opengl.read_target().bytes == empty.bytes);
    // The next frame uploads the list again, also with no changes.
    list = page.draw_list();
    CHECK(list.changed == 0);
    draw_page(renderer, page);
    CHECK(opengl.read_target().bytes == expected.bytes);
}

namespace {

// A command with 16-bit indices has at most 16384 letters of 4 vertices.
constexpr std::size_t letters = 16384;

// Draws more letters than a command with 16-bit indices can have, and a box
// after them.
ColorImage draw_letters(OpenGlContext& opengl, std::uint32_t index_size) {
    // All letters but the last one of the first command are at one place,
    // because the library leaves out the text outside the page.
    std::string body = "<div id='text'>";
    for (std::size_t index = 0; index < letters - 1; ++index) {
        body += index % 8 == 7 ? "x " : "x";
    }
    body += "</div><div id='last'>x</div><div id='more'>xxxx</div><div id='box'></div>";
    const Renderer renderer;
    CHECK(renderer.ok());
    const Page page(renderer,
                    "#text, #more { font-size: 10px; line-height: 0; height: 20px; }"
                    "#more { height: 0; }"
                    "#last { font-size: 20px; height: 24px; }"
                    "#box { width: 20px; height: 20px; background: #ff8020; }",
                    body, 64.0F, 64.0F, index_size);
    CHECK(page.ok());
    const rkui_draw_list list = page.draw_list();
    CHECK(list.vertex_count > letters * 4);
    CHECK(list.index_size == index_size);
    if (index_size == 2) {
        CHECK(static_cast<const std::uint16_t*>(list.indices)[(letters * 6) - 1] == 65535);
    }
    opengl.bind_target(64, 64, white);
    draw_page(renderer, page);
    return opengl.read_target();
}

void check_large_lists(OpenGlContext& opengl, OpenGlApi api) {
    const Features features(api);
    if (features.fixed_restart_index) {
        gl_function<PFNGLENABLEPROC>("glEnable")(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    }
    const ColorImage image = draw_letters(opengl, 2);
    CHECK(same_color(image.at(10, 50), {255, 128, 32, 255}));
    CHECK(image.bytes == draw_letters(opengl, 4).bytes);
}

} // namespace

TEST_CASE("draws reach the vertices that 16-bit indices cannot, and index 65535") {
    for_each_api(&check_large_lists);
}
