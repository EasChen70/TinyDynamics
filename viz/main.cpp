// td_viz: TinyDynamics visualizer (raylib for the canvas, Dear ImGui/ImPlot for panels).
//
//   td_viz [--preset default|unstable|damped] [--frames N] [--screenshot PATH] [--size WxH]
//
// --frames N runs exactly N frames with a fixed 1/60 s per frame (not wall time),
// so screenshots are deterministic; --screenshot needs --frames and writes the
// last frame. --size sets the initial window size (e.g. 960x600 to check the
// minimum layout). Unknown flags print usage and exit 2.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "imgui.h"
#include "implot.h"
#include "raylib.h"
#include "rlImGui.h"

#include "Scene.h"
#include "playground/PlaygroundScene.h"

namespace {

struct Options {
    long frames = 0; // 0 = run until Esc / window close
    std::string screenshot;
    std::string preset = "default";
    int width = 1280, height = 800;
};

constexpr int kMinWidth = 960, kMinHeight = 600;

void printUsage() {
    std::fprintf(stderr,
                 "usage: td_viz [--preset default|unstable|damped] [--frames N] "
                 "[--screenshot PATH] [--size WxH]\n"
                 "  --preset      starting parameters (default: spec defaults;\n"
                 "                unstable: dt = 0.35 s at 4x speed; damped: c = 1.0)\n"
                 "  --frames N    quit after N frames, stepping a fixed 1/60 s per frame\n"
                 "  --screenshot  write the last frame to PATH as PNG (requires --frames)\n"
                 "  --size WxH    initial window size, at least 960x600 (default 1280x800)\n");
}

// Returns 0 to run, -1 after --help (exit 0), otherwise the process exit code.
int parseArgs(int argc, char** argv, Options& opt) {
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        const bool hasValue = i + 1 < argc;
        if (std::strcmp(a, "--frames") == 0 && hasValue) {
            char* end = nullptr;
            opt.frames = std::strtol(argv[++i], &end, 10);
            if (*end != '\0' || opt.frames <= 0) {
                std::fprintf(stderr, "td_viz: --frames needs a positive integer\n");
                printUsage();
                return 2;
            }
        } else if (std::strcmp(a, "--screenshot") == 0 && hasValue) {
            opt.screenshot = argv[++i];
            if (opt.screenshot.empty()) {
                std::fprintf(stderr, "td_viz: --screenshot needs a non-empty path\n");
                printUsage();
                return 2;
            }
        } else if (std::strcmp(a, "--preset") == 0 && hasValue) {
            opt.preset = argv[++i];
            if (opt.preset != "default" && opt.preset != "unstable" && opt.preset != "damped") {
                std::fprintf(stderr, "td_viz: unknown preset '%s'\n", opt.preset.c_str());
                printUsage();
                return 2;
            }
        } else if (std::strcmp(a, "--size") == 0 && hasValue) {
            char* end = nullptr;
            const long w = std::strtol(argv[++i], &end, 10);
            const long h = (*end == 'x') ? std::strtol(end + 1, &end, 10) : 0;
            opt.width = static_cast<int>(w);
            opt.height = static_cast<int>(h);
            if (*end != '\0' || w < kMinWidth || h < kMinHeight || w > 16384 || h > 16384) {
                std::fprintf(stderr, "td_viz: --size needs WxH, at least %dx%d\n", kMinWidth,
                             kMinHeight);
                printUsage();
                return 2;
            }
        } else if (std::strcmp(a, "--help") == 0 || std::strcmp(a, "-h") == 0) {
            printUsage();
            return -1; // caller exits 0
        } else {
            std::fprintf(stderr, "td_viz: unknown or incomplete argument '%s'\n", a);
            printUsage();
            return 2;
        }
    }
    if (!opt.screenshot.empty() && opt.frames == 0) {
        std::fprintf(stderr, "td_viz: --screenshot requires --frames\n");
        printUsage();
        return 2;
    }
    return 0;
}

std::unique_ptr<Scene> makePlayground(const std::string& preset) {
    SpringParams spring;         // spec defaults (§1.3)
    ProjectileParams projectile; // spec defaults
    float dt = 0.01f;
    float speed = 1.0f;
    if (preset == "unstable") {
        // dt > dt_crit (= 2/omega_n ~ 0.316 s here, since c = 0; see
        // PlaygroundModel::stabilityLimit for the damped formula). |theta| grows ~2.5x per step, so
        // the 1e4 rad threshold trips after ~10 steps (~3.5 s of sim). At 4x the
        // 120-frame smoke run covers 8 s, enough to show the DIVERGED banner.
        dt = 0.35f;
        speed = 4.0f;
    }
    if (preset == "damped")
        spring.damping = 1.0f;
    return std::make_unique<PlaygroundScene>(spring, projectile, dt, speed);
}

} // namespace

int main(int argc, char** argv) {
    Options opt;
    if (const int code = parseArgs(argc, argv, opt); code != 0)
        return code < 0 ? 0 : code;

    SetTraceLogLevel(LOG_WARNING); // keep raylib's INFO chatter out of smoke-run output
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);
    InitWindow(opt.width, opt.height, "TinyDynamics Visualizer");
    if (!IsWindowReady()) {
        // e.g. no OpenGL 3.3 (Remote Desktop). Without this check WindowShouldClose() is
        // true immediately and a smoke run would "pass" with exit 0 and no screenshot.
        std::fprintf(stderr, "td_viz: could not open a window (needs OpenGL 3.3)\n");
        return 1;
    }
    if (GetScreenWidth() != opt.width || GetScreenHeight() != opt.height) {
        std::fprintf(stderr,
                     "td_viz: note: window is %dx%d, not the requested %dx%d (screen limit)\n",
                     GetScreenWidth(), GetScreenHeight(), opt.width, opt.height);
    }
    SetWindowMinSize(kMinWidth, kMinHeight);
    SetTargetFPS(60);
    SetExitKey(KEY_NULL); // Esc is handled below so ImGui text fields can use it

    rlImGuiSetup(true);
    ImPlot::CreateContext();
    ImGui::GetIO().IniFilename = nullptr; // saving the layout is out of scope

    std::vector<std::unique_ptr<Scene>> scenes;
    scenes.push_back(makePlayground(opt.preset));
    std::size_t active = 0;

    const bool fixedStep = opt.frames > 0;
    bool quit = false;
    bool screenshotWritten = false;
    int exitCode = 0;
    for (long frame = 1; !quit && !WindowShouldClose(); ++frame) {
        const bool lastFrame = fixedStep && frame >= opt.frames;

        // Input: last frame's ImGui focus state decides whether keys reach the scene.
        const bool imguiKeyboard = ImGui::GetIO().WantCaptureKeyboard;
        if (!imguiKeyboard) {
            if (IsKeyPressed(KEY_ESCAPE))
                quit = true;
            scenes[active]->handleKeys();
        }

        const float frameSeconds = fixedStep ? 1.0f / 60.0f : GetFrameTime();
        scenes[active]->update(frameSeconds);

        // Layout, recomputed every frame: canvas left 60%, panels right 40%.
        const float w = static_cast<float>(GetScreenWidth());
        const float h = static_cast<float>(GetScreenHeight());
        const float canvasW = std::floor(w * 0.6f);
        const Rectangle canvas{0, 0, canvasW, h};

        BeginDrawing();
        ClearBackground(BLACK);
        scenes[active]->draw(canvas);

        rlImGuiBegin();
        ImGui::SetNextWindowPos(ImVec2(canvasW, 0), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w - canvasW, h), ImGuiCond_Always);
        const ImGuiWindowFlags panelFlags =
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings;
        if (ImGui::Begin("TinyDynamics", nullptr, panelFlags)) {
            if (ImGui::BeginTabBar("scenes")) {
                for (std::size_t i = 0; i < scenes.size(); ++i) {
                    if (ImGui::BeginTabItem(scenes[i]->name())) {
                        active = i;
                        scenes[i]->gui();
                        ImGui::EndTabItem();
                    }
                }
                ImGui::EndTabBar();
            }
        }
        ImGui::End();
        rlImGuiEnd();

        if (lastFrame) {
            if (!opt.screenshot.empty()) {
                Image img = LoadImageFromScreen();
                const bool ok = ExportImage(img, opt.screenshot.c_str());
                UnloadImage(img);
                if (!ok) {
                    std::fprintf(stderr, "td_viz: failed to write %s\n", opt.screenshot.c_str());
                    exitCode = 1;
                }
                screenshotWritten = ok;
            }
            quit = true;
        }
        EndDrawing();
    }

    // A smoke run closed early (window closed, Esc) never reached its last frame: fail it,
    // so an agent can't read a stale PNG from an earlier run and believe it.
    if (!opt.screenshot.empty() && !screenshotWritten && exitCode == 0) {
        std::fprintf(stderr, "td_viz: closed before frame %ld; %s was not written\n", opt.frames,
                     opt.screenshot.c_str());
        exitCode = 1;
    }

    scenes.clear();
    ImPlot::DestroyContext();
    rlImGuiShutdown();
    CloseWindow();
    return exitCode;
}
