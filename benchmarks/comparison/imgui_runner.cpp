// The comparison benchmark for Dear ImGui, with its SDL GPU backend. Dear
// ImGui is an immediate-mode library, so the screens are code that copies
// the look of the HTML screens. The results show it as a reference point
// only, not in the ranking.

#include "harness.hpp"
#include "screen_data.h"

#include <imgui.h>
#include <imgui_impl_sdlgpu3.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>

namespace {

// Dear ImGui scrolls five font sizes for one wheel unit: 80 px at 16 px.
constexpr float px_per_wheel_unit = 80.0F;
constexpr float transition_seconds = 0.2F;

ImU32 color(std::uint32_t rgb, std::uint32_t alpha = 0xffU) {
    return IM_COL32((rgb >> 16U) & 0xffU, (rgb >> 8U) & 0xffU, rgb & 0xffU, alpha);
}

ImVec4 color4(std::uint32_t rgb) {
    return ImGui::ColorConvertU32ToFloat4(color(rgb));
}

// A value that moves to its target in transition_seconds, as a CSS
// transition of 0.2 s does.
struct Eased {
    float value = 0.0F;
    void move(bool on, float seconds) {
        const float step = seconds / transition_seconds;
        value = on ? std::min(1.0F, value + step) : std::max(0.0F, value - step);
    }
};

class ImGuiLibrary final : public rakit::bench::Library {
  public:
    explicit ImGuiLibrary(const rakit::bench::Gpu& gpu) : gpu_(gpu) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(static_cast<float>(gpu.width), static_cast<float>(gpu.height));
        io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;
        ImGui_ImplSDLGPU3_InitInfo info;
        info.Device = gpu.device;
        info.ColorTargetFormat = gpu.format;
        started_ = ImGui_ImplSDLGPU3_Init(&info);
    }

    ~ImGuiLibrary() override {
        SDL_WaitForGPUIdle(gpu_.device);
        if (started_) {
            ImGui_ImplSDLGPU3_Shutdown();
        }
        ImGui::DestroyContext();
    }

    [[nodiscard]] std::string version() const override { return ImGui::GetVersion(); }

    bool load(const rakit::bench::Screen& screen, const std::string& folder) override {
        ImGuiIO& io = ImGui::GetIO();
        regular_ =
            io.Fonts->AddFontFromFileTTF((folder + "/fonts/NotoSans-Regular.ttf").c_str(), 16.0F);
        bold_ = io.Fonts->AddFontFromFileTTF((folder + "/fonts/NotoSans-Bold.ttf").c_str(), 16.0F);
        if (!started_ || regular_ == nullptr || bold_ == nullptr) {
            return false;
        }
        screen_ = std::string(screen.name);
        for (std::size_t index = 0; index < BENCH_SETTING_COUNT; ++index) {
            flags_[index] = bench_settings[index].number != 0.0F;
            numbers_[index] = bench_settings[index].number;
            std::snprintf(texts_[index].data(), texts_[index].size(), "%s",
                          bench_settings[index].text);
        }
        ImGuiStyle& style = ImGui::GetStyle();
        style.WindowPadding = ImVec2(0, 0);
        style.WindowBorderSize = 0;
        style.ChildBorderSize = 0;
        style.ScrollbarSize = 0;
        style.ItemSpacing = ImVec2(0, 0);
        return true;
    }

    void pointer_move(float x, float y) override { ImGui::GetIO().AddMousePosEvent(x, y); }

    void wheel(float x, float y, float delta_y) override {
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(x, y);
        io.AddMouseWheelEvent(0.0F, -delta_y / px_per_wheel_unit);
    }

    void update(double seconds) override {
        ImGuiIO& io = ImGui::GetIO();
        // Dear ImGui needs a time above zero.
        io.DeltaTime = seconds > 0.0 ? static_cast<float>(seconds) : 1.0F / 60.0F;
        ImGui_ImplSDLGPU3_NewFrame();
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, color4(0x0b1220));
        ImGui::Begin("screen", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImGui::PushFont(regular_, 16.0F);
        if (screen_ == "menu") {
            menu(io.DeltaTime);
        } else if (screen_ == "settings") {
            settings();
        } else if (screen_ == "list") {
            list();
        } else {
            nested();
        }
        ImGui::PopFont();
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::Render();
    }

    void draw(SDL_GPUCommandBuffer* command_buffer, SDL_GPUTexture* target) override {
        ImDrawData* data = ImGui::GetDrawData();
        ImGui_ImplSDLGPU3_PrepareDrawData(data, command_buffer);
        SDL_GPUColorTargetInfo color_target{};
        color_target.texture = target;
        color_target.load_op = SDL_GPU_LOADOP_LOAD;
        color_target.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(command_buffer, &color_target, 1, nullptr);
        ImGui_ImplSDLGPU3_RenderDrawData(data, command_buffer, pass);
        SDL_EndGPURenderPass(pass);
    }

  private:
    void text_at(ImFont* font, float size, ImVec2 at, std::uint32_t rgb, const char* text,
                 float wrap = 0.0F) {
        ImGui::GetWindowDrawList()->AddText(font, size, at, color(rgb), text, nullptr, wrap);
    }

    void menu(float seconds) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(1280, 720), color(0x13233f),
                                      color(0x13233f), color(0x0b1220), color(0x0b1220));
        text_at(bold_, 56, ImVec2(64, 80), 0xf8fafc, "Iron Tide");
        text_at(regular_, 18, ImVec2(64, 150), 0x94a3b8, "Chapter 3: The Harbor");
        static constexpr std::array items = {"Continue", "New game", "Load game", "Settings",
                                             "Extras",   "Credits",  "Quit"};
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        for (std::size_t index = 0; index < items.size(); ++index) {
            const float top = 208.0F + 64.0F * static_cast<float>(index);
            const bool hovered =
                mouse.x >= 64 && mouse.x < 424 && mouse.y >= top && mouse.y < top + 54;
            eased_[index].move(hovered, seconds);
            const float shift = 12.0F * eased_[index].value;
            const ImVec2 low(64 + shift, top);
            const ImVec2 high(424 + shift, top + 54);
            if (index == 0) {
                draw->AddRectFilled(low, high, color(0xf1661a), 8.0F);
            } else {
                const ImVec4 rest = color4(0x1e293b);
                const ImVec4 over = color4(0x334155);
                const float t = eased_[index].value;
                draw->AddRectFilled(
                    low, high,
                    ImGui::ColorConvertFloat4ToU32(ImVec4(rest.x + (over.x - rest.x) * t,
                                                          rest.y + (over.y - rest.y) * t,
                                                          rest.z + (over.z - rest.z) * t, 1.0F)),
                    8.0F);
            }
            text_at(bold_, 22, ImVec2(88 + shift, top + 12), index == 0 ? 0x111827 : 0xe5e7eb,
                    items[index]);
        }
        static constexpr std::array cards = {
            std::array{"Patch 1.4", "New boats, a photo mode and faster loading on all platforms."},
            std::array{"Weekly event", "Win three harbor races this week to get the golden sail."},
            std::array{"Community",
                       "Share your best photo with the tag #irontide for a chance to win."},
        };
        for (std::size_t index = 0; index < cards.size(); ++index) {
            const float top = 270.0F + 118.0F * static_cast<float>(index);
            draw->AddRectFilled(ImVec2(796, top + 6), ImVec2(1216, top + 108),
                                color(0x000000, 0x40), 12.0F);
            draw->AddRectFilled(ImVec2(796, top), ImVec2(1216, top + 102), color(0x111827, 0xe6),
                                12.0F);
            text_at(bold_, 18, ImVec2(816, top + 16), 0xfdba74, cards[index][0]);
            text_at(regular_, 15, ImVec2(816, top + 44), 0xcbd5e1, cards[index][1],
                    1196.0F - 816.0F);
        }
        draw->AddRectFilled(ImVec2(0, 656), ImVec2(1280, 720), color(0x020617, 0xb3));
        text_at(regular_, 15, ImVec2(64, 678), 0x94a3b8, "Enter: select");
        text_at(regular_, 15, ImVec2(182, 678), 0x94a3b8, "Esc: back");
        text_at(regular_, 15, ImVec2(1125, 678), 0x94a3b8, "Version 1.4.2");
    }

    void header(const char* title) { text_at(bold_, 36, ImVec2(96, 24), 0xf8fafc, title); }

    void settings() {
        header("Settings");
        ImGui::SetCursorPos(ImVec2(96, 96));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, color4(0x111827));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, color4(0x1e293b));
        ImGui::PushStyleColor(ImGuiCol_CheckMark, color4(0x0075ff));
        ImGui::PushStyleColor(ImGuiCol_SliderGrab, color4(0x0075ff));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0F);
        ImGui::BeginChild("panel", ImVec2(1088, 560));
        const char* section = nullptr;
        for (std::size_t index = 0; index < BENCH_SETTING_COUNT; ++index) {
            const char* now = index < 10   ? "Video"
                              : index < 20 ? "Audio"
                              : index < 30 ? "Controls"
                              : index < 40 ? "Gameplay"
                                           : "Accessibility";
            if (now != section) {
                section = now;
                ImGui::SetCursorPosX(16);
                ImGui::Dummy(ImVec2(0, 20));
                ImGui::SetCursorPosX(16);
                ImGui::PushFont(bold_, 20.0F);
                ImGui::TextColored(color4(0xfdba74), "%s", section);
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0, 8));
            }
            ImGui::PushID(static_cast<int>(index));
            const ImVec2 row = ImGui::GetCursorScreenPos();
            const bool hovered = ImGui::IsMouseHoveringRect(ImVec2(row.x + 16, row.y),
                                                            ImVec2(row.x + 1072, row.y + 44));
            if (hovered) {
                ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(row.x + 16, row.y),
                                                          ImVec2(row.x + 1072, row.y + 44),
                                                          color(0x1e293b), 6.0F);
            }
            ImGui::SetCursorPos(ImVec2(28, ImGui::GetCursorPosY() + 12));
            ImGui::TextUnformatted(bench_settings[index].label);
            ImGui::SameLine(804);
            ImGui::SetNextItemWidth(240);
            if (bench_settings[index].kind == 0) {
                ImGui::SameLine(1040);
                ImGui::Checkbox("##v", &flags_[index]);
            } else if (bench_settings[index].kind == 1) {
                ImGui::Text("%d", static_cast<int>(numbers_[index]));
                ImGui::SameLine(820);
                ImGui::SetNextItemWidth(240);
                ImGui::SliderFloat("##v", &numbers_[index], 0, 100, "");
            } else {
                ImGui::InputText("##v", texts_[index].data(), texts_[index].size());
            }
            ImGui::SetCursorPosY(row.y - ImGui::GetWindowPos().y + ImGui::GetScrollY() + 44);
            ImGui::PopID();
        }
        // A last item makes the child as tall as its rows.
        ImGui::Dummy(ImVec2(0, 0));
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);
    }

    void list() {
        header("High scores");
        ImGui::SetCursorPos(ImVec2(96, 96));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, color4(0x111827));
        ImGui::BeginChild("list", ImVec2(1088, 592));
        for (std::size_t index = 0; index < BENCH_SCORE_COUNT; ++index) {
            const ImVec2 row = ImGui::GetCursorScreenPos();
            if (ImGui::IsMouseHoveringRect(row, ImVec2(row.x + 1088, row.y + 32))) {
                ImGui::GetWindowDrawList()->AddRectFilled(row, ImVec2(row.x + 1088, row.y + 32),
                                                          color(0x1e293b));
            }
            const float y = ImGui::GetCursorPosY();
            ImGui::SetCursorPos(ImVec2(16, y + 7));
            ImGui::TextColored(color4(0x64748b), "%d", static_cast<int>(index) + 1);
            ImGui::SameLine(96);
            ImGui::TextUnformatted(bench_scores[index].name);
            ImGui::SameLine(880);
            ImGui::TextColored(color4(0x93c5fd), "Level %d", bench_scores[index].level);
            ImGui::SameLine(1000);
            ImGui::PushFont(bold_, 0.0F);
            ImGui::TextColored(color4(0xfdba74), "%d", bench_scores[index].score);
            ImGui::PopFont();
            ImGui::SetCursorPosY(y + 32);
        }
        // A last item makes the child as tall as its rows.
        ImGui::Dummy(ImVec2(0, 0));
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }

    void nested() {
        header("Logbook");
        ImGui::SetCursorPos(ImVec2(96, 96));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, color4(0x111827));
        ImGui::BeginChild("outer", ImVec2(1088, 592));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, color4(0x1e293b));
        std::array<char, 64> line{};
        for (int panel = 0; panel < 20; ++panel) {
            ImGui::SetCursorPos(ImVec2(16, ImGui::GetCursorPosY() + 16));
            ImGui::PushFont(bold_, 18.0F);
            ImGui::TextColored(color4(0xfdba74), "Day %d", panel + 1);
            ImGui::PopFont();
            ImGui::SetCursorPosX(16);
            ImGui::PushID(panel);
            ImGui::BeginChild("inner", ImVec2(1056, 160));
            for (int index = 0; index < 30; ++index) {
                const ImVec2 row = ImGui::GetCursorScreenPos();
                if (ImGui::IsMouseHoveringRect(row, ImVec2(row.x + 1056, row.y + 28))) {
                    ImGui::GetWindowDrawList()->AddRectFilled(row, ImVec2(row.x + 1056, row.y + 28),
                                                              color(0x334155));
                }
                std::snprintf(line.data(), line.size(), "Entry %d.%d: harbor log line", panel + 1,
                              index + 1);
                const float y = ImGui::GetCursorPosY();
                ImGui::SetCursorPos(ImVec2(12, y + 4));
                ImGui::TextUnformatted(line.data());
                ImGui::SetCursorPosY(y + 28);
            }
            // A last item makes the child as tall as its rows.
            ImGui::Dummy(ImVec2(0, 0));
            ImGui::EndChild();
            ImGui::PopID();
        }
        ImGui::PopStyleColor();
        // A last item makes the child as tall as its rows.
        ImGui::Dummy(ImVec2(0, 0));
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }

    rakit::bench::Gpu gpu_;
    bool started_ = false;
    std::string screen_;
    ImFont* regular_ = nullptr;
    ImFont* bold_ = nullptr;
    std::array<Eased, 7> eased_{};
    std::array<bool, BENCH_SETTING_COUNT> flags_{};
    std::array<float, BENCH_SETTING_COUNT> numbers_{};
    std::array<std::array<char, 64>, BENCH_SETTING_COUNT> texts_{};
};

std::unique_ptr<rakit::bench::Library> make_library(const rakit::bench::Gpu& gpu) {
    return std::make_unique<ImGuiLibrary>(gpu);
}

} // namespace

int main(int argc, char** argv) {
    return rakit::bench::run(argc, argv, "imgui", make_library);
}
