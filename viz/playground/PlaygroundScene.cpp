#include "playground/PlaygroundScene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>

#include "imgui.h"
#include "implot.h"

namespace {

// ---- colors -------------------------------------------------------------------------------
const Color kBackground{22, 24, 30, 255};
const Color kPanel{30, 33, 41, 255};
const Color kGrid{60, 64, 76, 255};
const Color kText{220, 222, 228, 255};
const Color kDim{140, 144, 156, 255};
const Color kLibrary{80, 170, 255, 255}; // library body, solid
const Color kGhost{255, 150, 40, 102};   // explicit-Euler ghost, 40% alpha
const Color kExact{210, 210, 210, 255};  // exact parabola, dashed
const Color kWarn{235, 60, 60, 255};
const Color kBadge{230, 180, 40, 255};

const ImVec4 kWarnIm{0.92f, 0.24f, 0.24f, 1.0f};

constexpr float kArmLength = 1.0f; // [m]
constexpr float kRadToDeg = 57.29577951308232f;
constexpr std::size_t kMaxTrail = 20000;
constexpr float kMinPlotHeight = 85.0f; // [px]

// ---- world -> screen ----------------------------------------------------------------------
// Meters to pixels with y flipped: world +y is up, screen +y is down.
struct View {
    Vector2 originPx; // screen position of world (0, 0)
    float pixelsPerMeter;

    Vector2 toScreen(Vec2 w) const {
        return {originPx.x + w.x * pixelsPerMeter, originPx.y - w.y * pixelsPerMeter};
    }
};

bool finite(Vec2 v) { return std::isfinite(v.x) && std::isfinite(v.y); }

// Arm tip for angle theta [rad], measured counter-clockwise from straight down.
Vec2 armTip(float theta) { return {kArmLength * std::sin(theta), -kArmLength * std::cos(theta)}; }

void drawDashed(Vector2 a, Vector2 b, float dashPx, float thick, Color c) {
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-3f)
        return;
    const int n = static_cast<int>(len / dashPx);
    for (int i = 0; i < n; i += 2) {
        const float u0 = i * dashPx / len, u1 = std::min(1.0f, (i + 1) * dashPx / len);
        DrawLineEx({a.x + dx * u0, a.y + dy * u0}, {a.x + dx * u1, a.y + dy * u1}, thick, c);
    }
}

void drawLegendRow(float x, float y, Color c, bool dashed, const char* label) {
    if (dashed) {
        drawDashed({x, y + 7}, {x + 24, y + 7}, 4, 2, c);
    } else {
        DrawLineEx({x, y + 7}, {x + 24, y + 7}, 3, c);
    }
    DrawText(label, static_cast<int>(x + 32), static_cast<int>(y), 14, kText);
}

void drawBanner(Rectangle panel, float y, int fontSize, Color bg, const char* text) {
    DrawRectangle(static_cast<int>(panel.x), static_cast<int>(y), static_cast<int>(panel.width),
                  fontSize + 12, bg);
    const int w = MeasureText(text, fontSize);
    DrawText(text, static_cast<int>(panel.x + (panel.width - w) / 2), static_cast<int>(y + 6),
             fontSize, WHITE);
}

// ---- ImPlot getter over the model's ring buffer (x = t) -----------------------------------
using History = RingBuffer<PlaygroundModel::kHistory>;

struct Series {
    const History* history;
    float Sample::* field;
};

ImPlotPoint seriesPoint(int i, void* data) {
    const Series& s = *static_cast<const Series*>(data);
    const Sample& sample = (*s.history)[static_cast<std::size_t>(i)];
    return ImPlotPoint(sample.t, sample.*(s.field));
}

void plotSeries(const char* label, const History& h, float Sample::* field, ImVec4 color) {
    Series s{&h, field};
    ImPlotSpec spec;
    spec.LineColor = color;
    spec.LineWeight = 2.0f;
    ImPlot::PlotLineG(label, seriesPoint, &s, static_cast<int>(h.size()), spec);
}

ImVec4 toIm(Color c, float alpha = 1.0f) {
    return {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, alpha};
}

// ImGui::SliderFloat that can't produce NaN. Ctrl+click text entry parses "nan", and
// ImGuiSliderFlags_AlwaysClamp leaves NaN untouched, so a non-finite result reverts to
// the value before the edit. (The model sanitizes too; this keeps the scene's copies,
// and the "pending" markers that compare them, finite.)
bool checkedSlider(const char* label, float* v, float lo, float hi, const char* fmt,
                   ImGuiSliderFlags flags) {
    const float before = *v;
    const bool changed = ImGui::SliderFloat(label, v, lo, hi, fmt, flags);
    if (!std::isfinite(*v)) {
        *v = before;
        return false;
    }
    return changed;
}

// Y limits from the samples visible in [tMin, newest], computed this frame. ImPlot's
// AutoFit fits to the previous frame's data, so the newest point could sit outside the
// frame (visible in screenshots of fast-changing runs).
void setupYFromData(ImAxis axis, const History& h, std::initializer_list<float Sample::*> fields,
                    double tMin) {
    double lo = std::numeric_limits<double>::infinity();
    double hi = -lo;
    for (std::size_t i = 0; i < h.size(); ++i) {
        if (h[i].t < tMin)
            continue;
        for (float Sample::* f : fields) {
            lo = std::min(lo, static_cast<double>(h[i].*f));
            hi = std::max(hi, static_cast<double>(h[i].*f));
        }
    }
    if (!(lo <= hi)) { // no visible samples yet
        lo = 0.0;
        hi = 1.0;
    }
    const double pad = std::max((hi - lo) * 0.1, std::max(std::fabs(hi), 1.0) * 1e-3);
    ImPlot::SetupAxisLimits(axis, lo - pad, hi + pad, ImPlotCond_Always);
}

} // namespace

// ============================================================================================

PlaygroundScene::PlaygroundScene(const SpringParams& spring, const ProjectileParams& projectile,
                                 float dt, float speed)
    : model_(spring, projectile, dt), spring_(spring), projectile_(projectile),
      appliedInitialAngle_(spring.initialAngle), dt_(dt), speed_(speed) {
    trail_.reserve(4096);
    pushTrail();
}

void PlaygroundScene::resetAll() {
    // Hand the pending "on reset" values to the model right before reset().
    model_.setSpringParams(spring_);
    model_.setProjectileParams(projectile_);
    model_.setDt(dt_);
    model_.reset();
    appliedInitialAngle_ = spring_.initialAngle;
    trail_.clear();
    pushTrail();
    manualSteps_ = 0;
}

void PlaygroundScene::applyLiveSpring() {
    // Live: I, k, c. Keep the initial angle the model was reset with; the
    // pending one is applied by resetAll().
    SpringParams live = spring_;
    live.initialAngle = appliedInitialAngle_;
    model_.setSpringParams(live);
}

void PlaygroundScene::stepOnce() {
    model_.stepOnce();
    ++manualSteps_; // counted into stepsThisFrame_ by the next update()
    pushTrail();
}

void PlaygroundScene::pushTrail() {
    const Vec2 p = model_.projectile().position;
    if (!finite(p))
        return;
    if (!trail_.empty() && trail_.back().nearlyEqual(p, 1e-5f))
        return;
    if (trail_.size() >= kMaxTrail)
        trail_.erase(trail_.begin(), trail_.begin() + kMaxTrail / 2);
    trail_.push_back(p);
}

void PlaygroundScene::update(float frameSeconds) {
    // Single steps (key or button) taken since the last update count as this frame's.
    stepsThisFrame_ = manualSteps_;
    manualSteps_ = 0;
    capped_ = false;
    if (!paused_) {
        const PlaygroundModel::AdvanceResult r =
            model_.advance(static_cast<double>(frameSeconds) * speed_);
        stepsThisFrame_ += r.steps;
        capped_ = r.capped;
        pushTrail();
    }
    rateWindowSteps_ += stepsThisFrame_;
    rateWindowSeconds_ += frameSeconds;
    if (rateWindowSeconds_ >= 0.5) {
        stepsPerSecond_ = static_cast<double>(rateWindowSteps_) / rateWindowSeconds_;
        rateWindowSeconds_ = 0.0;
        rateWindowSteps_ = 0;
    }
}

void PlaygroundScene::handleKeys() {
    if (IsKeyPressed(KEY_SPACE))
        paused_ = !paused_;
    if (paused_ && (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_S)))
        stepOnce();
    if (IsKeyPressed(KEY_R))
        resetAll();
    if (IsKeyPressed(KEY_G))
        showGhost_ = !showGhost_;
}

// ---- canvas ---------------------------------------------------------------------------------

void PlaygroundScene::draw(Rectangle canvas) {
    DrawRectangleRec(canvas, kBackground); // only our rect; main owns the rest of the screen
    const float gap = 6.0f;
    const float topH = std::floor(canvas.height * 0.5f);
    const Rectangle top{canvas.x + gap, canvas.y + gap, canvas.width - 2 * gap, topH - 1.5f * gap};
    const Rectangle bottom{canvas.x + gap, canvas.y + topH + 0.5f * gap, canvas.width - 2 * gap,
                           canvas.height - topH - 1.5f * gap};

    drawSpring(top);
    drawProjectile(bottom);
    drawBadges(canvas);
}

void PlaygroundScene::drawSpring(Rectangle panel) const {
    DrawRectangleRec(panel, kPanel);
    BeginScissorMode(static_cast<int>(panel.x), static_cast<int>(panel.y),
                     static_cast<int>(panel.width), static_cast<int>(panel.height));

    const float usableH = panel.height - 40.0f;
    View view{{panel.x + panel.width * 0.5f, panel.y + 40.0f + usableH * 0.5f},
              0.42f * std::min(panel.width, usableH) / kArmLength};
    const Vector2 pivot = view.toScreen({0, 0});

    // Reach circle and equilibrium (theta = 0, straight down).
    DrawCircleLinesV(pivot, view.pixelsPerMeter * kArmLength, kGrid);
    drawDashed(pivot, view.toScreen(armTip(0.0f)), 6, 1.5f, kGrid);

    // Torsional spring glyph: a spiral wound by the library angle.
    const float theta = model_.spring().angularPosition;
    if (std::isfinite(theta)) {
        Vector2 prev = pivot;
        const int n = 48;
        for (int i = 1; i <= n; ++i) {
            const float u = static_cast<float>(i) / n;
            const float a = u * (2.5f * 2.0f * PI) + theta;
            const float r = 4.0f + 14.0f * u;
            const Vector2 p{pivot.x + r * std::sin(a), pivot.y + r * std::cos(a)};
            DrawLineEx(prev, p, 1.5f, kDim);
            prev = p;
        }
    }

    // Ghost first so the library arm draws on top.
    const float ghost = model_.ghostAngle();
    if (showGhost_ && std::isfinite(ghost)) {
        const Vector2 tip = view.toScreen(armTip(ghost));
        DrawLineEx(pivot, tip, 6, kGhost);
        DrawCircleV(tip, 10, kGhost);
    }
    if (std::isfinite(theta)) {
        const Vector2 tip = view.toScreen(armTip(theta));
        DrawLineEx(pivot, tip, 6, kLibrary);
        DrawCircleV(tip, 10, kLibrary);
    }
    DrawCircleV(pivot, 5, kText);

    // Title + legend.
    char buf[160];
    std::snprintf(buf, sizeof buf, "A  Rotational spring   theta = %+.3f rad   omega = %+.3f rad/s",
                  theta, model_.spring().angularVelocity);
    DrawText(buf, static_cast<int>(panel.x + 10), static_cast<int>(panel.y + 8), 16, kText);
    drawLegendRow(panel.x + 10, panel.y + 32, kLibrary, false, "library (semi-implicit Euler)");
    if (showGhost_) {
        drawLegendRow(panel.x + 10, panel.y + 50, {kGhost.r, kGhost.g, kGhost.b, 160}, false,
                      "ghost: explicit Euler (reference only)");
    }

    // Stability warning before divergence, banners after.
    float bannerY = panel.y + panel.height - 36.0f;
    const float limit = model_.stabilityLimit();
    if (model_.dt() > limit && !model_.springDiverged()) {
        std::snprintf(buf, sizeof buf, "dt = %.4f s > dt_crit = %.4f s: unstable", model_.dt(),
                      limit);
        // The ghost usually diverges first (for dt just above dt_crit, up to ~13 s before
        // the library spring), and its banner occupies bannerY, so move the warning above it.
        const bool ghostBanner = showGhost_ && model_.ghostDiverged();
        const float warnY = ghostBanner ? bannerY - 24.0f : bannerY + 8.0f;
        DrawText(buf, static_cast<int>(panel.x + 10), static_cast<int>(warnY), 18, kWarn);
    }
    if (model_.springDiverged()) {
        std::snprintf(buf, sizeof buf, "DIVERGED at t = %.3f s", model_.springDivergedAt());
        drawBanner(panel, panel.y + panel.height * 0.5f - 18.0f, 24, kWarn, buf);
    }
    if (showGhost_ && model_.ghostDiverged()) {
        std::snprintf(buf, sizeof buf, "ghost DIVERGED at t = %.3f s", model_.ghostDivergedAt());
        drawBanner(panel, bannerY, 16, {150, 70, 20, 230}, buf);
    }
    EndScissorMode();
}

void PlaygroundScene::drawProjectile(Rectangle panel) const {
    DrawRectangleRec(panel, kPanel);
    BeginScissorMode(static_cast<int>(panel.x), static_cast<int>(panel.y),
                     static_cast<int>(panel.width), static_cast<int>(panel.height));

    // Auto-fit: the max range over all angles, v0^2/g, plus a 10% margin. The apex
    // is at most half of that, so the box is 1.1 R wide and 0.6 R tall.
    const ProjectileParams& pp = model_.projectileParams();
    const float maxRange = pp.speed * pp.speed / pp.gravity;
    const float headerH = 44.0f;
    const float availW = panel.width - 20.0f, availH = panel.height - headerH - 30.0f;
    const float ppm = std::min(availW / (1.1f * maxRange), availH / (0.6f * maxRange));
    const float boxW = 1.1f * maxRange * ppm, boxH = 0.6f * maxRange * ppm;
    const float left = panel.x + 10.0f + (availW - boxW) * 0.5f;
    const float bottomY = panel.y + headerH + (availH + boxH) * 0.5f;
    View view{{left + 0.05f * maxRange * ppm, bottomY - 0.05f * maxRange * ppm}, ppm};

    // Ground line with 1 m-ish ticks at a readable spacing.
    const Vector2 g0 = view.toScreen({-0.05f * maxRange, 0});
    const Vector2 g1 = view.toScreen({1.05f * maxRange, 0});
    DrawLineEx({panel.x, g0.y}, {panel.x + panel.width, g1.y}, 2, kDim);
    const float tickStep = maxRange > 40 ? 10.0f : (maxRange > 8 ? 2.0f : 0.5f);
    char buf[160];
    for (float x = 0; x <= 1.05f * maxRange; x += tickStep) {
        const Vector2 s = view.toScreen({x, 0});
        DrawLineEx(s, {s.x, s.y + 5}, 1, kDim);
        std::snprintf(buf, sizeof buf, "%g", x);
        DrawText(buf, static_cast<int>(s.x - 4), static_cast<int>(s.y + 7), 10, kDim);
    }

    // Exact parabola, dashed: short segments, every other one drawn.
    const float flight = 2.0f * pp.speed * std::sin(pp.launchAngle) / pp.gravity;
    const int segments = 120;
    for (int i = 0; i < segments; i += 2) {
        const Vec2 a = model_.projectileExact(flight * i / segments);
        const Vec2 b = model_.projectileExact(flight * (i + 1) / segments);
        DrawLineEx(view.toScreen(a), view.toScreen(b), 2, kExact);
    }

    // Simulated trail and body.
    for (std::size_t i = 1; i < trail_.size(); ++i) {
        DrawLineEx(view.toScreen(trail_[i - 1]), view.toScreen(trail_[i]), 2.5f, kLibrary);
    }
    const Vec2 p = model_.projectile().position;
    if (finite(p))
        DrawCircleV(view.toScreen(p), 7, kLibrary);

    // Landing markers: exact range R (tick) and simulated landing x (triangle).
    const float range = model_.exactRange();
    const Vector2 rs = view.toScreen({range, 0});
    DrawLineEx({rs.x, rs.y - 14}, {rs.x, rs.y + 4}, 2, kExact);
    const float landX = model_.landingX();
    if (std::isfinite(landX)) {
        const Vector2 ls = view.toScreen({landX, 0});
        DrawTriangle({ls.x, ls.y}, {ls.x + 7, ls.y - 12}, {ls.x - 7, ls.y - 12}, kLibrary);
    }

    // Title + legend + landing readout.
    std::snprintf(buf, sizeof buf, "B  Projectile   v0 = %.1f m/s   alpha = %.3f rad   m = %.2f kg",
                  pp.speed, pp.launchAngle, pp.mass);
    DrawText(buf, static_cast<int>(panel.x + 10), static_cast<int>(panel.y + 8), 16, kText);
    drawLegendRow(panel.x + 10, panel.y + 30, kLibrary, false, "simulated (library)");
    drawLegendRow(panel.x + 200, panel.y + 30, kExact, true, "exact parabola");
    std::snprintf(buf, sizeof buf, "error = %.1f mm", model_.projectileError() * 1000.0f);
    DrawText(buf, static_cast<int>(panel.x + panel.width - 10 - MeasureText(buf, 14)),
             static_cast<int>(panel.y + 30), 14, kText);

    if (std::isfinite(landX)) {
        std::snprintf(buf, sizeof buf,
                      "landed: sim x = %.3f m   exact R = %.3f m   diff = %+.1f mm", landX, range,
                      (landX - range) * 1000.0f);
    } else {
        std::snprintf(buf, sizeof buf, "in flight   exact R = %.3f m", range);
    }
    DrawText(buf, static_cast<int>(panel.x + 10), static_cast<int>(panel.y + panel.height - 22), 16,
             kText);
    EndScissorMode();
}

void PlaygroundScene::drawBadges(Rectangle canvas) const {
    float x = canvas.x + canvas.width - 12.0f;
    const float y = canvas.y + 12.0f;
    auto badge = [&](const char* text, Color bg) {
        const int w = MeasureText(text, 16) + 16;
        x -= static_cast<float>(w);
        DrawRectangleRounded({x, y, static_cast<float>(w), 24}, 0.3f, 4, bg);
        DrawText(text, static_cast<int>(x + 8), static_cast<int>(y + 4), 16, BLACK);
        x -= 8.0f;
    };
    if (capped_)
        badge("slower than real time", kBadge);
    if (paused_)
        badge("PAUSED", kText);
}

// ---- ImGui panels ---------------------------------------------------------------------------

void PlaygroundScene::gui() {
    // Compact spacing so controls, readouts and three plots fit at 1280x800.
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 2));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 3));

    // Top: "Controls" (scrolls if the window is short) and the readouts, which
    // never scroll out of view. Bottom: "Plots" fill the rest. The controls give
    // up height first so the three plots keep a usable minimum at 960x600.
    const float avail = ImGui::GetContentRegionAvail().y;
    const float line = ImGui::GetTextLineHeightWithSpacing();
    const float readoutsH = 7.0f * line;
    const float plotsMinH = 3.0f * kMinPlotHeight + 2.0f * line;
    const float controlsH =
        std::floor(std::clamp(avail - readoutsH - plotsMinH, 6.0f * line, 0.45f * avail));
    if (ImGui::BeginChild("Controls", ImVec2(0, controlsH), ImGuiChildFlags_Borders)) {
        guiControls();
    }
    ImGui::EndChild();
    guiReadouts();
    guiPlots();

    ImGui::PopStyleVar(2);
}

void PlaygroundScene::guiControls() {
    ImGui::SeparatorText("Controls");

    if (ImGui::Button(paused_ ? "Resume [Space]" : "Pause [Space]"))
        paused_ = !paused_;
    ImGui::SameLine();
    ImGui::BeginDisabled(!paused_);
    if (ImGui::Button("Step [S]"))
        stepOnce();
    ImGui::SetItemTooltip("One dt for both experiments (S or Right arrow, while paused)");
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Reset [R]"))
        resetAll();
    ImGui::SameLine();
    ImGui::Checkbox("Ghost [G]", &showGhost_);

    // Units live in the value format so the labels stay short at 960 px wide;
    // angle labels show degrees beside the radian value.
    const ImGuiSliderFlags lin = ImGuiSliderFlags_AlwaysClamp;
    const ImGuiSliderFlags log = ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic;
    ImGui::PushItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - 150.0f));
    char label[96];

    ImGui::SeparatorText("Spring (live)");
    bool live = false;
    live |= checkedSlider("Inertia I", &spring_.inertia, 0.05f, 5.0f, "%.3f kg m^2", log);
    live |= checkedSlider("Stiffness k", &spring_.stiffness, 0.0f, 100.0f, "%.2f N m/rad", lin);
    live |= checkedSlider("Damping c", &spring_.damping, 0.0f, 5.0f, "%.3f N m s/rad", lin);
    if (live) {
        applyLiveSpring();
        // Show what the model actually applied (it sanitizes), so the copies can't drift.
        spring_.inertia = model_.springParams().inertia;
        spring_.stiffness = model_.springParams().stiffness;
        spring_.damping = model_.springParams().damping;
    }

    std::snprintf(label, sizeof label, "theta0 (%.1f deg)%s###theta0",
                  spring_.initialAngle * kRadToDeg,
                  spring_.initialAngle != appliedInitialAngle_ ? " *" : "");
    checkedSlider(label, &spring_.initialAngle, -PI, PI, "%.3f rad", lin);
    ImGui::SetItemTooltip("Initial angle, applied on reset");

    ImGui::SeparatorText("Time (live)");
    if (checkedSlider("Time step dt", &dt_, 1e-4f, 0.5f, "%.4f s", log)) {
        model_.setDt(dt_);
        dt_ = model_.dt(); // the model ignores invalid dt; show the dt actually in use
    }
    const float limit = model_.stabilityLimit();
    if (dt_ > limit) {
        ImGui::TextColored(kWarnIm, "dt > dt_crit = %.4f s: spring will diverge", limit);
    }
    checkedSlider("Sim speed", &speed_, 0.1f, 4.0f, "%.2f x", log);

    const ProjectileParams& applied = model_.projectileParams();
    const bool pending = projectile_.mass != applied.mass || projectile_.speed != applied.speed ||
                         projectile_.launchAngle != applied.launchAngle ||
                         spring_.initialAngle != appliedInitialAngle_;
    std::snprintf(label, sizeof label, "Projectile (on reset, g = %.2f m/s^2 fixed)",
                  projectile_.gravity);
    ImGui::SeparatorText(label);
    std::snprintf(label, sizeof label, "Mass m%s###mass",
                  projectile_.mass != applied.mass ? " *" : "");
    checkedSlider(label, &projectile_.mass, 0.1f, 10.0f, "%.2f kg", log);
    std::snprintf(label, sizeof label, "Speed v0%s###v0",
                  projectile_.speed != applied.speed ? " *" : "");
    checkedSlider(label, &projectile_.speed, 1.0f, 30.0f, "%.2f m/s", lin);
    std::snprintf(label, sizeof label, "alpha (%.1f deg)%s###alpha",
                  projectile_.launchAngle * kRadToDeg,
                  projectile_.launchAngle != applied.launchAngle ? " *" : "");
    checkedSlider(label, &projectile_.launchAngle, 0.05f, 1.52f, "%.3f rad", lin);
    ImGui::SetItemTooltip("Launch angle above horizontal, applied on reset");
    if (pending)
        ImGui::TextColored(toIm(kBadge), "* pending: press R to apply");
    ImGui::PopItemWidth();
}

void PlaygroundScene::guiReadouts() {
    ImGui::SeparatorText("Readouts");
    const float wn = model_.naturalFrequency();
    const float limit = model_.stabilityLimit();
    const float drift = model_.energyDrift() * 100.0f;
    const bool hasK = model_.springParams().stiffness > 0.0f;

    if (ImGui::BeginTable("readouts", 2, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        ImGui::Text("E = %.5g J", model_.springEnergy());
        ImGui::TableNextColumn();
        if (std::isfinite(drift)) {
            ImGui::Text("drift = %+.3g %%", drift);
        } else {
            ImGui::TextUnformatted("drift = --");
        }
        ImGui::TableNextColumn();
        ImGui::Text("omega_n = %.3f rad/s", wn);
        ImGui::TableNextColumn();
        if (hasK && wn > 0.0f) {
            ImGui::Text("T = %.3f s", 2.0f * PI / wn);
        } else {
            ImGui::TextUnformatted("T = --");
        }
        ImGui::TableNextColumn();
        if (std::isfinite(limit)) {
            ImGui::Text("dt_crit = %.4f s", limit);
        } else {
            ImGui::TextUnformatted("dt_crit = inf (k = 0)");
        }
        ImGui::TableNextColumn();
        ImGui::Text("t = %.3f s", model_.time());
        ImGui::TableNextColumn();
        ImGui::Text("steps this frame = %d", stepsThisFrame_);
        ImGui::TableNextColumn();
        ImGui::Text("steps/s = %.0f", stepsPerSecond_);
        ImGui::EndTable();
    }
    if (model_.springDiverged()) {
        ImGui::TextColored(kWarnIm, "Library spring DIVERGED at t = %.3f s",
                           model_.springDivergedAt());
    }
    if (model_.ghostDiverged()) {
        ImGui::TextColored(kWarnIm, "Ghost DIVERGED at t = %.3f s", model_.ghostDivergedAt());
    }
}

void PlaygroundScene::guiPlots() {
    ImGui::SeparatorText("Plots (last 10 s)");
    const History& h = model_.history();
    const double tMax =
        h.size() > 0 ? std::max(10.0, static_cast<double>(h[h.size() - 1].t)) : 10.0;
    const double tMin = tMax - 10.0;
    const float spacing = ImGui::GetStyle().ItemSpacing.y;
    const float plotH =
        std::max(kMinPlotHeight, (ImGui::GetContentRegionAvail().y - 2.0f * spacing) / 3.0f);
    const ImPlotFlags flags = ImPlotFlags_NoMouseText | ImPlotFlags_NoTitle;
    const ImPlotAxisFlags yFlags = 0; // limits set from this frame's data (setupYFromData)
    const ImPlotAxisFlags xInner = ImPlotAxisFlags_NoLabel; // only the bottom plot labels t
    const ImPlotLegendFlags legend = ImPlotLegendFlags_Horizontal;

    ImPlot::PushStyleVar(ImPlotStyleVar_PlotPadding, ImVec2(6, 4));
    ImPlot::PushStyleVar(ImPlotStyleVar_LabelPadding, ImVec2(3, 1));
    ImPlot::PushStyleVar(ImPlotStyleVar_LegendInnerPadding, ImVec2(3, 1));
    ImPlot::PushStyleVar(ImPlotStyleVar_FitPadding, ImVec2(0.0f, 0.1f)); // flat lines off the frame

    if (ImPlot::BeginPlot("##angle", ImVec2(-1, plotH), flags)) {
        ImPlot::SetupAxes("t [s]", "theta [rad]", xInner, yFlags);
        ImPlot::SetupAxis(ImAxis_Y2, "omega [rad/s]", ImPlotAxisFlags_AuxDefault | yFlags);
        ImPlot::SetupAxisLimits(ImAxis_X1, tMin, tMax, ImPlotCond_Always);
        setupYFromData(ImAxis_Y1, h, {&Sample::angle}, tMin);
        setupYFromData(ImAxis_Y2, h, {&Sample::angularVelocity}, tMin);
        ImPlot::SetupLegend(ImPlotLocation_NorthWest, legend);
        plotSeries("theta", h, &Sample::angle, toIm(kLibrary));
        ImPlot::SetAxes(ImAxis_X1, ImAxis_Y2);
        plotSeries("omega (right axis)", h, &Sample::angularVelocity,
                   ImVec4(0.45f, 0.85f, 0.45f, 1.0f));
        ImPlot::EndPlot();
    }
    if (ImPlot::BeginPlot("##energy", ImVec2(-1, plotH), flags)) {
        ImPlot::SetupAxes("t [s]", "E [J]", xInner, yFlags);
        ImPlot::SetupAxisLimits(ImAxis_X1, tMin, tMax, ImPlotCond_Always);
        if (showGhost_)
            setupYFromData(ImAxis_Y1, h, {&Sample::energy, &Sample::ghostEnergy}, tMin);
        else
            setupYFromData(ImAxis_Y1, h, {&Sample::energy}, tMin);
        ImPlot::SetupLegend(ImPlotLocation_NorthWest, legend);
        plotSeries("E library", h, &Sample::energy, toIm(kLibrary));
        if (showGhost_)
            plotSeries("E ghost (explicit Euler)", h, &Sample::ghostEnergy, toIm(kGhost, 0.9f));
        ImPlot::EndPlot();
    }
    if (ImPlot::BeginPlot("##error", ImVec2(-1, plotH), flags)) {
        ImPlot::SetupAxes("t [s]", "error [m]", 0, yFlags);
        ImPlot::SetupAxisLimits(ImAxis_X1, tMin, tMax, ImPlotCond_Always);
        setupYFromData(ImAxis_Y1, h, {&Sample::projectileError}, tMin);
        ImPlot::SetupLegend(ImPlotLocation_NorthWest, legend);
        plotSeries("projectile |p - p_exact|", h, &Sample::projectileError, toIm(kExact));
        ImPlot::EndPlot();
    }
    ImPlot::PopStyleVar(4);
}
