// Tests of the scissor rule of the SDL3 GPU backend (backends/sdl3_gpu).
#include "rakit_test.hpp"
#include "scissor.h"

#include <limits>

TEST_CASE("a scissor edge in the target goes to the nearest pixel") {
    CHECK(rkui_sdl3_gpu_scissor_edge(0.0F, 100) == 0);
    CHECK(rkui_sdl3_gpu_scissor_edge(0.4F, 100) == 0);
    CHECK(rkui_sdl3_gpu_scissor_edge(0.5F, 100) == 1);
    CHECK(rkui_sdl3_gpu_scissor_edge(12.0F, 100) == 12);
    CHECK(rkui_sdl3_gpu_scissor_edge(12.6F, 100) == 13);
    CHECK(rkui_sdl3_gpu_scissor_edge(99.4F, 100) == 99);
}

TEST_CASE("a scissor edge out of the target goes to the edge of the target") {
    CHECK(rkui_sdl3_gpu_scissor_edge(-0.6F, 100) == 0);
    CHECK(rkui_sdl3_gpu_scissor_edge(-40.0F, 100) == 0);
    CHECK(rkui_sdl3_gpu_scissor_edge(99.5F, 100) == 100);
    CHECK(rkui_sdl3_gpu_scissor_edge(140.0F, 100) == 100);
}

TEST_CASE("a scissor edge that does not fit in an int stays in the target") {
    // An axis that does not clip has edges at 1e9 px, before a transform.
    CHECK(rkui_sdl3_gpu_scissor_edge(-1.0e9F, 100) == 0);
    CHECK(rkui_sdl3_gpu_scissor_edge(1.0e12F, 100) == 100);
    CHECK(rkui_sdl3_gpu_scissor_edge(std::numeric_limits<float>::infinity(), 100) == 100);
    CHECK(rkui_sdl3_gpu_scissor_edge(-std::numeric_limits<float>::infinity(), 100) == 0);
    CHECK(rkui_sdl3_gpu_scissor_edge(std::numeric_limits<float>::quiet_NaN(), 100) == 0);
}