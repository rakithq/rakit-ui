// Compares the boxes of the library with boxes that headless Chrome recorded
// for the same HTML and CSS (scripts/record-browser-boxes.sh).
#pragma once

#include "draw_list_image.hpp"
#include "rakit_ui.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace rakit::test {

// The largest difference in px between a box of the library and the box of
// Chrome. Chrome rounds layout sizes to 1/64 px.
constexpr float browser_tolerance = 0.05F;

// The largest difference for boxes that text sizes: Chrome rounds glyph
// advances and font metrics in its own way.
constexpr float text_tolerance = 0.5F;

// Loads the fixture tests/browser/<name>.html with the style sheets of that
// folder, sets the viewport of <name>.boxes.txt, runs one update and compares
// the border box of each element in that file. Gives an empty text when all
// boxes match, else one line for each difference. When the fixture has a
// file <name>.data.txt, the page can be in another folder (its style sheets
// load too), and the test binds the model values and gives the data-l10n
// texts of that file before the load.
std::string compare_with_browser(std::string_view name, float tolerance = browser_tolerance);

// Loads the fixture tests/browser/<name>.html as compare_with_browser() does,
// sends the keys of <name>.focus.txt to rkui_navigate one at a time, and
// compares the focus after each key with the focus of Chrome in that file.
// Gives an empty text when all match, else one line for each difference.
std::string compare_focus_with_browser(std::string_view name);

// The result of compare_image_with_browser().
struct ImageScore {
    // An empty text when the fixture loaded and has the element, else the
    // problem.
    std::string error;
    // The mean absolute difference of the gray pixels, from 0 to 255.
    double score;
    // The largest absolute difference of one gray pixel, from 0 to 255.
    int worst = 0;
};

// A renderer that draws the image of a fixture in place of the copy of the
// reference shaders on the CPU (draw_list_image.hpp).
class ImageRenderer {
  public:
    ImageRenderer() = default;
    ImageRenderer(const ImageRenderer&) = delete;
    ImageRenderer& operator=(const ImageRenderer&) = delete;
    ImageRenderer(ImageRenderer&&) = delete;
    ImageRenderer& operator=(ImageRenderer&&) = delete;
    virtual ~ImageRenderer() = default;

    // The textures of the renderer, for the context of the fixture.
    virtual rkui_texture_interface textures() = 0;
    // Draws `draw_list` as draw_image() does, with `pixel_ratio` device pixels
    // in each px of the draw list.
    virtual GrayImage draw(const rkui_draw_list& draw_list, std::uint32_t width,
                           std::uint32_t height, float pixel_ratio) = 0;
};

// What compare_image_with_browser() compares.
struct ImageOptions {
    // CSS px more on each side of the border box that also count, for an
    // element whose transform draws it out of its box.
    float margin = 0.0F;
    // The device px in one CSS px: the pixel ratio of the viewport, and the
    // scale of the draw list, as a host with a high pixel density scales it.
    // The Chrome image is <name>@<scale>.chrome.pgm when it is not 1.
    float scale = 1.0F;
    // The renderer that draws the fixture, with opacity groups. Null: the
    // copy of the shaders on the CPU, with no groups.
    ImageRenderer* renderer = nullptr;
    // Whether the renderer scales the draw list, or the host does before it
    // gives the draw list to the renderer.
    bool renderer_scales = false;
};

// Loads the fixture tests/browser/<name>.html as compare_with_browser() does,
// draws its draw list as the reference shaders do (draw_list_image.hpp), and
// compares the pixels in the border box of the element with the Chrome image
// <name>.chrome.pgm (scripts/record-browser-images.py). Writes the image of
// the library to <name>.rakit.pgm in the working directory, so that a person
// can look at it.
ImageScore compare_image_with_browser(std::string_view name, std::string_view element_id,
                                      const ImageOptions& options = {});

// Loads the fixture tests/browser/<name>.html as compare_with_browser() does,
// then moves the time with rkui_update to each time of <name>.values.txt
// (scripts/record-browser-transitions.sh) and compares the computed values
// with the values of Chrome: numbers to 0.05 + 0.2%, color channels to 1. A
// transform compares as its matrix. Gives an empty text when all match,
// else one line for each difference.
std::string compare_transitions_with_browser(std::string_view name);

// The bytes of the file tests/browser/<path>, for example
// "fonts/NotoSans-Regular.ttf", or an empty text when it cannot be read.
std::string read_browser_file(std::string_view path);

// The bytes of the file <path> from the root of the repository, for example
// "samples/menu/menu.html", or an empty text when it cannot be read.
std::string read_source_file(std::string_view path);

} // namespace rakit::test
