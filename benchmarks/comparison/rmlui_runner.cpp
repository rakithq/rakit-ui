// The comparison benchmark for RmlUi, with its SDL GPU renderer.

#include "harness.hpp"
#include "screen_data.h"

#include <RmlUi/Core.h>
#include <RmlUi_Renderer_SDL_GPU.h>

#include <array>
#include <cstdio>
#include <string>
#include <vector>

namespace {

// RmlUi scrolls 80 px for one wheel unit.
constexpr float px_per_wheel_unit = 80.0F;

// The clock of RmlUi moves only with the update time, so that transitions
// show the same frames as in the other libraries.
class System final : public Rml::SystemInterface {
  public:
    double GetElapsedTime() override { return seconds_; }
    void advance(double seconds) { seconds_ += seconds; }

    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override {
        if (type <= Rml::Log::LT_WARNING) {
            std::fprintf(stderr, "rmlui: %s\n", message.c_str());
        }
        return true;
    }

  private:
    double seconds_ = 0.0;
};

struct Score {
    int rank = 0;
    Rml::String name;
    int level = 0;
    int score = 0;
};

class RmlUiLibrary final : public rakit::bench::Library {
  public:
    explicit RmlUiLibrary(const rakit::bench::Gpu& gpu)
        : gpu_(gpu), renderer_(gpu.device, gpu.window) {
        Rml::SetSystemInterface(&system_);
        Rml::SetRenderInterface(&renderer_);
        started_ = Rml::Initialise();
    }

    ~RmlUiLibrary() override {
        if (started_) {
            Rml::Shutdown();
        }
        SDL_WaitForGPUIdle(gpu_.device);
        renderer_.Shutdown();
    }

    [[nodiscard]] std::string version() const override { return Rml::GetVersion(); }

    bool load(const rakit::bench::Screen& screen, const std::string& folder) override {
        if (!started_ || !Rml::LoadFontFace(folder + "/fonts/NotoSans-Regular.ttf") ||
            !Rml::LoadFontFace(folder + "/fonts/NotoSans-Bold.ttf")) {
            return false;
        }
        context_ = Rml::CreateContext(
            "main", Rml::Vector2i(static_cast<int>(gpu_.width), static_cast<int>(gpu_.height)));
        if (context_ == nullptr || !bind_models()) {
            return false;
        }
        // Rakit and Chrome (with smooth scrolling off) scroll at once.
        context_->SetDefaultScrollBehavior(Rml::ScrollBehavior::Instant, 1.0F);
        Rml::ElementDocument* document =
            context_->LoadDocument(folder + "/" + std::string(screen.name) + ".rml");
        if (document == nullptr) {
            return false;
        }
        document->Show();
        return true;
    }

    void pointer_move(float x, float y) override {
        context_->ProcessMouseMove(static_cast<int>(x), static_cast<int>(y), 0);
    }

    void wheel(float x, float y, float delta_y) override {
        pointer_move(x, y);
        context_->ProcessMouseWheel(Rml::Vector2f(0.0F, delta_y / px_per_wheel_unit), 0);
    }

    void update(double seconds) override {
        system_.advance(seconds);
        context_->Update();
    }

    void draw(SDL_GPUCommandBuffer* command_buffer, SDL_GPUTexture* target) override {
        renderer_.BeginFrame(command_buffer, target, gpu_.width, gpu_.height);
        context_->Render();
        renderer_.EndFrame();
    }

  private:
    bool bind_models() {
        Rml::DataModelConstructor settings = context_->CreateDataModel("settings");
        if (!settings) {
            return false;
        }
        for (std::size_t index = 0; index < BENCH_SETTING_COUNT; ++index) {
            const bench_setting& setting = bench_settings[index];
            flags_[index] = setting.number != 0.0F;
            numbers_[index] = setting.number;
            texts_[index] = setting.text;
            if (setting.kind == 0) {
                settings.Bind(setting.name, &flags_[index]);
            } else if (setting.kind == 1) {
                settings.Bind(setting.name, &numbers_[index]);
            } else {
                settings.Bind(setting.name, &texts_[index]);
            }
        }
        Rml::DataModelConstructor scores = context_->CreateDataModel("scores");
        if (!scores) {
            return false;
        }
        if (Rml::StructHandle<Score> handle = scores.RegisterStruct<Score>()) {
            handle.RegisterMember("rank", &Score::rank);
            handle.RegisterMember("name", &Score::name);
            handle.RegisterMember("level", &Score::level);
            handle.RegisterMember("score", &Score::score);
        }
        scores.RegisterArray<std::vector<Score>>();
        rows_.resize(BENCH_SCORE_COUNT);
        for (std::size_t index = 0; index < BENCH_SCORE_COUNT; ++index) {
            rows_[index] = Score{.rank = static_cast<int>(index) + 1,
                                 .name = bench_scores[index].name,
                                 .level = bench_scores[index].level,
                                 .score = bench_scores[index].score};
        }
        count_ = BENCH_SCORE_COUNT;
        return scores.Bind("rows", &rows_) && scores.Bind("count", &count_);
    }

    rakit::bench::Gpu gpu_;
    System system_;
    RenderInterface_SDL_GPU renderer_;
    bool started_ = false;
    Rml::Context* context_ = nullptr;
    std::array<bool, BENCH_SETTING_COUNT> flags_{};
    std::array<float, BENCH_SETTING_COUNT> numbers_{};
    std::array<Rml::String, BENCH_SETTING_COUNT> texts_{};
    std::vector<Score> rows_;
    int count_ = 0;
};

std::unique_ptr<rakit::bench::Library> make_library(const rakit::bench::Gpu& gpu) {
    return std::make_unique<RmlUiLibrary>(gpu);
}

} // namespace

int main(int argc, char** argv) {
    return rakit::bench::run(argc, argv, "rmlui", make_library);
}
