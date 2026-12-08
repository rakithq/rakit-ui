// The comparison benchmark for CEF (Chromium Embedded Framework) in
// offscreen mode, as a game embeds a browser: CEF paints each frame into a
// CPU buffer, and the game copies it into a GPU texture.
//
// The harness drives the frames: each update sends one begin frame to CEF
// and waits for its paint. A 1 px element in the page changes at each frame,
// so that each begin frame gives a paint also when the screen does not
// change. CEF runs transitions on its own clock, not on the update time.

#include "harness.hpp"

#include <include/cef_app.h>
#include <include/cef_client.h>
#include <include/cef_render_handler.h>
#include <include/cef_version_info.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

// The longest wait for the paint of a begin frame.
constexpr int paint_timeout_ms = 1000;

// Adds the element that changes at each frame.
const char* const frame_script =
    "addEventListener('DOMContentLoaded', () => {"
    "  const dot = document.createElement('div');"
    "  dot.style.cssText = 'position:fixed;left:0;top:0;width:1px;height:1px';"
    "  document.body.appendChild(dot);"
    "  let on = false;"
    "  (function tick() { on = !on; dot.style.backgroundColor = on ? '#000001' : '#000002';"
    "    requestAnimationFrame(tick); })();"
    "});";

class Handler final : public CefClient, public CefRenderHandler, public CefLoadHandler {
  public:
    Handler(int width, int height) : width_(width), height_(height) {
        pixels_.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    }

    CefRefPtr<CefRenderHandler> GetRenderHandler() override { return this; }
    CefRefPtr<CefLoadHandler> GetLoadHandler() override { return this; }

    void GetViewRect(CefRefPtr<CefBrowser> /*browser*/, CefRect& rect) override {
        rect = CefRect(0, 0, width_, height_);
    }

    void OnPaint(CefRefPtr<CefBrowser> /*browser*/, PaintElementType type,
                 const RectList& /*dirty*/, const void* buffer, int width, int height) override {
        if (type == PET_VIEW && width == width_ && height == height_) {
            // The copy is part of the cost of a browser in a game.
            std::memcpy(pixels_.data(), buffer, pixels_.size());
            ++paints_;
        }
    }

    void OnLoadEnd(CefRefPtr<CefBrowser> /*browser*/, CefRefPtr<CefFrame> frame,
                   int /*status*/) override {
        if (frame->IsMain()) {
            loaded_ = true;
        }
    }

    void OnLoadingStateChange(CefRefPtr<CefBrowser> browser, bool /*loading*/, bool /*back*/,
                              bool /*forward*/) override {
        browser_ = browser;
    }

    [[nodiscard]] const std::vector<std::uint8_t>& pixels() const noexcept { return pixels_; }
    [[nodiscard]] int paints() const noexcept { return paints_; }
    [[nodiscard]] bool loaded() const noexcept { return loaded_; }
    [[nodiscard]] CefRefPtr<CefBrowser> browser() const noexcept { return browser_; }

  private:
    int width_;
    int height_;
    std::vector<std::uint8_t> pixels_;
    int paints_ = 0;
    bool loaded_ = false;
    CefRefPtr<CefBrowser> browser_;

    IMPLEMENT_REFCOUNTING(Handler);
};

class App final : public CefApp {
  public:
    void OnBeforeCommandLineProcessing(const CefString& /*process_type*/,
                                       CefRefPtr<CefCommandLine> command_line) override {
        command_line->AppendSwitch("allow-file-access-from-files");
        command_line->AppendSwitch("hide-scrollbars");
        command_line->AppendSwitch("disable-smooth-scrolling");
        command_line->AppendSwitchWithValue("force-device-scale-factor", "1");
        // Software compositing, as the CEF sample client uses for offscreen
        // paints into a CPU buffer. With GPU compositing, a begin frame
        // often gives no paint (the wait hits its timeout), and the paints
        // follow a 60 Hz clock, not the begin frames.
        command_line->AppendSwitch("disable-gpu");
        command_line->AppendSwitch("disable-gpu-compositing");
    }

  private:
    IMPLEMENT_REFCOUNTING(App);
};

double now_ms() noexcept {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double, std::milli>(clock::now().time_since_epoch()).count();
}

class CefLibrary final : public rakit::bench::Library {
  public:
    CefLibrary(const rakit::bench::Gpu& gpu, const CefMainArgs& args, CefRefPtr<App> app)
        : gpu_(gpu),
          handler_(new Handler(static_cast<int>(gpu.width), static_cast<int>(gpu.height))) {
        CefSettings settings;
        settings.windowless_rendering_enabled = true;
        settings.no_sandbox = true;
        settings.multi_threaded_message_loop = false;
        started_ = CefInitialize(args, settings, app, nullptr);
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        // CEF paints BGRA bytes.
        info.format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = gpu.width;
        info.height = gpu.height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        texture_ = SDL_CreateGPUTexture(gpu.device, &info);
        SDL_GPUTransferBufferCreateInfo transfer{};
        transfer.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        transfer.size = gpu.width * gpu.height * 4;
        transfer_ = SDL_CreateGPUTransferBuffer(gpu.device, &transfer);
    }

    ~CefLibrary() override {
        if (handler_->browser() != nullptr) {
            handler_->browser()->GetHost()->CloseBrowser(true);
            for (int pump = 0; pump < 200; ++pump) {
                CefDoMessageLoopWork();
            }
        }
        handler_ = nullptr;
        if (started_) {
            CefShutdown();
        }
        SDL_WaitForGPUIdle(gpu_.device);
        SDL_ReleaseGPUTransferBuffer(gpu_.device, transfer_);
        SDL_ReleaseGPUTexture(gpu_.device, texture_);
    }

    [[nodiscard]] std::string version() const override {
        return std::to_string(cef_version_info(0)) + "." + std::to_string(cef_version_info(1)) +
               "." + std::to_string(cef_version_info(2)) + " (Chromium " +
               std::to_string(cef_version_info(4)) + "." + std::to_string(cef_version_info(5)) +
               "." + std::to_string(cef_version_info(6)) + "." +
               std::to_string(cef_version_info(7)) + ")";
    }

    bool load(const rakit::bench::Screen& screen, const std::string& folder) override {
        if (!started_ || texture_ == nullptr || transfer_ == nullptr) {
            return false;
        }
        CefWindowInfo window;
        window.SetAsWindowless(nullptr);
        window.external_begin_frame_enabled = true;
        CefBrowserSettings settings;
        settings.windowless_frame_rate = 60;
        std::string path = folder + "/" + std::string(screen.name) + ".html";
        for (char& character : path) {
            if (character == '\\') {
                character = '/';
            }
        }
        const std::string url = "file:///" + path;
        CefRefPtr<CefDictionaryValue> extra;
        if (!CefBrowserHost::CreateBrowser(window, handler_, url, settings, extra, nullptr)) {
            return false;
        }
        // The load ends at the first paint after the load event.
        const double deadline = now_ms() + 60000.0;
        while ((handler_->browser() == nullptr || !handler_->loaded()) && now_ms() < deadline) {
            CefDoMessageLoopWork();
        }
        if (handler_->browser() == nullptr || !handler_->loaded()) {
            return false;
        }
        handler_->browser()->GetMainFrame()->ExecuteJavaScript(frame_script, url, 0);
        // The page had its DOMContentLoaded already: add the element now.
        handler_->browser()->GetMainFrame()->ExecuteJavaScript(
            "dispatchEvent(new Event('DOMContentLoaded'))", url, 0);
        return true;
    }

    void pointer_move(float x, float y) override {
        if (handler_->browser() == nullptr) {
            return;
        }
        CefMouseEvent event;
        event.x = static_cast<int>(x);
        event.y = static_cast<int>(y);
        handler_->browser()->GetHost()->SendMouseMoveEvent(event, false);
    }

    void wheel(float x, float y, float delta_y) override {
        if (handler_->browser() == nullptr) {
            return;
        }
        CefMouseEvent event;
        event.x = static_cast<int>(x);
        event.y = static_cast<int>(y);
        handler_->browser()->GetHost()->SendMouseMoveEvent(event, false);
        // CEF moves the content down for a positive delta.
        handler_->browser()->GetHost()->SendMouseWheelEvent(event, 0, -static_cast<int>(delta_y));
    }

    void update(double /*seconds*/) override {
        // One begin frame, then the message loop until its paint.
        const int paints = handler_->paints();
        handler_->browser()->GetHost()->SendExternalBeginFrame();
        const double deadline = now_ms() + paint_timeout_ms;
        while (handler_->paints() == paints && now_ms() < deadline) {
            CefDoMessageLoopWork();
        }
        dirty_ = handler_->paints() != paints;
    }

    void draw(SDL_GPUCommandBuffer* command_buffer, SDL_GPUTexture* target) override {
        if (dirty_) {
            void* data = SDL_MapGPUTransferBuffer(gpu_.device, transfer_, true);
            if (data != nullptr) {
                std::memcpy(data, handler_->pixels().data(), handler_->pixels().size());
                SDL_UnmapGPUTransferBuffer(gpu_.device, transfer_);
                SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(command_buffer);
                SDL_GPUTextureTransferInfo source{};
                source.transfer_buffer = transfer_;
                SDL_GPUTextureRegion region{};
                region.texture = texture_;
                region.w = gpu_.width;
                region.h = gpu_.height;
                region.d = 1;
                SDL_UploadToGPUTexture(copy, &source, &region, true);
                SDL_EndGPUCopyPass(copy);
            }
        }
        SDL_GPUBlitInfo blit{};
        blit.source.texture = texture_;
        blit.source.w = gpu_.width;
        blit.source.h = gpu_.height;
        blit.destination.texture = target;
        blit.destination.w = gpu_.width;
        blit.destination.h = gpu_.height;
        blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
        blit.filter = SDL_GPU_FILTER_NEAREST;
        SDL_BlitGPUTexture(command_buffer, &blit);
    }

  private:
    rakit::bench::Gpu gpu_;
    CefRefPtr<Handler> handler_;
    bool started_ = false;
    bool dirty_ = false;
    SDL_GPUTexture* texture_ = nullptr;
    SDL_GPUTransferBuffer* transfer_ = nullptr;
};

CefMainArgs* g_args = nullptr;
CefRefPtr<App>* g_app = nullptr;

std::unique_ptr<rakit::bench::Library> make_library(const rakit::bench::Gpu& gpu) {
    return std::make_unique<CefLibrary>(gpu, *g_args, *g_app);
}

} // namespace

int main(int argc, char** argv) {
#if defined(_WIN32)
    CefMainArgs args(GetModuleHandle(nullptr));
#else
    CefMainArgs args(argc, argv);
#endif
    CefRefPtr<App> app(new App);
    // CEF starts this program again for its other processes.
    if (const int code = CefExecuteProcess(args, app, nullptr); code >= 0) {
        return code;
    }
    g_args = &args;
    g_app = &app;
    return rakit::bench::run(argc, argv, "cef", make_library);
}
