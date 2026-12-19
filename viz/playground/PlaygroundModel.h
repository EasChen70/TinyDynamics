#pragma once

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <limits>

#include "td/physics/Damping.h"
#include "td/physics/Particle.h"
#include "td/physics/RotationalBody.h"

// Physics playground model: the state behind the visualizer's playground scene.
// Pure C++ (td/ headers + std only, no raylib/imgui) so tests/test_playground_model.cpp
// can check it without a window.
//
// Two experiments share one fixed time step dt [s]:
//   A. Damped rotational spring: a library RotationalBody + AngularDamping with
//      tau = -k * theta, plus an explicit-Euler "ghost" of the same system
//      (reference only; see stepGhost()).
//   B. Projectile: a library Particle under gravity, compared with the exact parabola.
//
// Invariants:
//   - Every step goes through the library (applyTorque/apply/integrate,
//     applyForce/integrate). The ghost is the one hand-written integrator, and it
//     exists only to show why the library uses semi-implicit Euler.
//   - History never holds NaN/Inf: a step that makes a body non-finite or blows past
//     |theta| > 1e4 rad or |omega| > 1e6 rad/s is rolled back, and that body is marked
//     diverged and stops stepping.
//   - Sim time and the frame accumulator are double, so long runs don't drift;
//     physics state stays float, like the library.
//
// Why an accumulator instead of one step per frame: results then don't depend on
// frame rate. Why a step cap: at dt = 1e-4 s and 4x speed, uncapped catch-up would
// freeze the window, so extra time is dropped and reported as `capped`.

struct SpringParams {
    float inertia = 0.5f;      // I [kg*m^2], > 0
    float stiffness = 20.0f;   // k [N*m/rad], >= 0
    float damping = 0.0f;      // c [N*m*s/rad], >= 0
    float initialAngle = 1.0f; // theta0 [rad], applied on reset()
};

struct ProjectileParams {
    float mass = 1.0f;        // m [kg], > 0
    float speed = 12.0f;      // v0 [m/s]
    float launchAngle = 0.9f; // alpha [rad] above +x
    float gravity = 9.81f;    // g [m/s^2], > 0
};

// One plot sample. All fields are finite (see the divergence invariant above).
struct Sample {
    float t;               // sim time [s]
    float angle;           // library body theta [rad]
    float angularVelocity; // library body omega [rad/s]
    float energy;          // library spring energy [J]
    float ghostEnergy;     // explicit-Euler ghost energy [J]
    float projectileError; // |p_sim - p_exact| [m]
};

// Fixed-capacity ring of Samples. When full, push() overwrites the oldest one.
template <std::size_t N> class RingBuffer {
  public:
    static_assert(N > 0, "RingBuffer needs a nonzero capacity");

    void push(const Sample& s) {
        data_[head_] = s;
        head_ = (head_ + 1) % N;
        if (count_ < N) {
            ++count_;
        }
    }

    std::size_t size() const { return count_; }

    // i = 0 is the oldest sample, size() - 1 the newest.
    const Sample& operator[](std::size_t i) const {
        assert(i < count_);
        const std::size_t oldest = (head_ + N - count_) % N;
        return data_[(oldest + i) % N];
    }

    void clear() {
        head_ = 0;
        count_ = 0;
    }

    static constexpr std::size_t capacity() { return N; }

  private:
    std::array<Sample, N> data_{};
    std::size_t head_ = 0;  // next slot to write
    std::size_t count_ = 0; // number of valid samples
};

class PlaygroundModel {
  public:
    static constexpr int kMaxStepsPerFrame = 5000;
    static constexpr std::size_t kHistory = 600;          // samples kept for the plots
    static constexpr double kSampleInterval = 1.0 / 60.0; // [s] sim time between samples
                                                          // 600 * 1/60 s = 10 s of history
    struct AdvanceResult {
        int steps;   // steps taken by this call
        bool capped; // true when kMaxStepsPerFrame was hit and leftover time was dropped
    };

    // Parameters are sanitized, never asserted on: the GUI lets users type any value
    // (Ctrl+click on a slider), and the viz runs Debug, where a library assert would
    // abort the app. Non-finite fields fall back to the previous (or default) value;
    // finite out-of-range fields are clamped to the nearest valid value.
    static constexpr float kMinInertia = 1e-3f; // [kg*m^2]
    static constexpr float kMinMass = 1e-3f;    // [kg]
    static constexpr float kMinGravity = 1e-3f; // [m/s^2]

    explicit PlaygroundModel(SpringParams sp = {}, ProjectileParams pp = {}, float dt = 0.01f)
        : springParams_(sanitize(sp, SpringParams{})),
          projectileParams_(sanitize(pp, ProjectileParams{})) {
        setDt(dt);
        reset();
    }

    // t = 0; spring and ghost at theta0 with omega = 0; projectile relaunched with
    // the stored ProjectileParams; divergence flags and history cleared.
    void reset() {
        time_ = 0.0;
        accumulator_ = 0.0;

        applySpringCoefficients();
        spring_.angularPosition = springParams_.initialAngle;
        spring_.angularVelocity = 0.0f;
        spring_.clearTorque();
        ghostAngle_ = springParams_.initialAngle;
        ghostVelocity_ = 0.0f;

        activeProjectile_ = projectileParams_; // the launch this flight is compared against
        const ProjectileParams& pp = activeProjectile_;
        projectile_ = Particle(
            pp.mass, Vec2(0.0f, 0.0f),
            Vec2(pp.speed * std::cos(pp.launchAngle), pp.speed * std::sin(pp.launchAngle)));
        projectileTime_ = 0.0;
        landed_ = false;
        landingX_ = std::numeric_limits<float>::quiet_NaN();

        springDiverged_ = false;
        ghostDiverged_ = false;
        springDivergedAt_ = std::numeric_limits<double>::quiet_NaN();
        ghostDivergedAt_ = std::numeric_limits<double>::quiet_NaN();

        history_.clear();
        energyRef_ = springEnergy();
    }

    // Live: inertia, stiffness and damping take effect on the next step; the angle
    // is untouched (initialAngle is used on the next reset()). Resets the energy reference.
    void setSpringParams(const SpringParams& sp) {
        springParams_ = sanitize(sp, springParams_);
        applySpringCoefficients();
        energyRef_ = springEnergy();
    }

    // Stored only; reset() applies it. The flight in progress keeps using the launch
    // parameters it started with (exact solution, range, and gravity alike), so a
    // mid-flight change can't corrupt the comparison.
    void setProjectileParams(const ProjectileParams& pp) {
        projectileParams_ = sanitize(pp, projectileParams_);
    }

    // Live; keeps the accumulator. dt must be finite and > 0 [s]; anything else is
    // ignored and the previous dt kept (sanitized like the other params, never asserted:
    // a typed "nan" in the dt slider used to abort the Debug app).
    void setDt(float dt) {
        if (!(dt > 0.0f) || !std::isfinite(dt)) {
            return;
        }
        dt_ = dt;
    }

    // Adds `seconds` of wall time (already scaled by sim speed) and takes as many
    // whole dt steps as fit, carrying the remainder, up to kMaxStepsPerFrame.
    // Pushes a Sample when at least one step was taken and at least kSampleInterval of
    // sim time has passed since the last one. Sampling by sim time (not per frame) means
    // the kHistory samples always cover kHistory * kSampleInterval = 10 s of sim time,
    // even at 0.1x speed.
    // Non-finite or non-positive `seconds` is ignored (it would otherwise poison or
    // indebt the accumulator and stall stepping until reset()).
    AdvanceResult advance(double seconds) {
        if (!(seconds > 0.0) || !std::isfinite(seconds)) {
            return {0, false};
        }
        accumulator_ += seconds;
        const double dt = static_cast<double>(dt_);
        int steps = 0;
        while (accumulator_ >= dt && steps < kMaxStepsPerFrame) {
            stepAll();
            accumulator_ -= dt;
            ++steps;
        }
        bool capped = false;
        if (steps >= kMaxStepsPerFrame && accumulator_ >= dt) {
            accumulator_ = 0.0; // drop the backlog instead of freezing the frame
            capped = true;
        }
        // The 1e-9 s slack keeps float-dt rounding from skipping a sample that is due.
        if (steps > 0 &&
            (history_.size() == 0 || time_ - lastSampleTime_ >= kSampleInterval - 1e-9)) {
            pushSample();
        }
        return {steps, capped};
    }

    // Exactly one dt for both experiments; pushes one Sample; leaves the accumulator alone.
    void stepOnce() {
        stepAll();
        pushSample();
    }

    const SpringParams& springParams() const { return springParams_; }
    // The stored (pending) projectile params: what the next reset() will launch.
    const ProjectileParams& projectileParams() const { return projectileParams_; }

    // omega_n = sqrt(k/I) [rad/s]
    float naturalFrequency() const {
        return std::sqrt(springParams_.stiffness / springParams_.inertia);
    }

    // dt_crit [s]: the library's semi-implicit Euler step is unstable for dt >= dt_crit.
    // With a = k/I and b = c/I the step matrix has det 1 - b*dt and trace
    // 2 - b*dt - a*dt^2; the Jury criterion gives stability iff a*dt^2 + 2*b*dt < 4
    // (which also implies b*dt < 2). Solving for dt:
    //   dt_crit = 4 / (b + sqrt(b^2 + 4a))
    // This is 2/omega_n when c = 0, and 2/b when k = 0; +infinity when k = c = 0.
    // (Written in this rationalized form to avoid cancellation when a is small.)
    // Damping lowers the limit: at defaults with c = 5, dt_crit is 0.153 s, not 0.316 s.
    float stabilityLimit() const {
        const float a = springParams_.stiffness / springParams_.inertia;
        const float b = springParams_.damping / springParams_.inertia;
        const float denom = b + std::sqrt(b * b + 4.0f * a);
        if (!(denom > 0.0f)) {
            return std::numeric_limits<float>::infinity();
        }
        return 4.0f / denom;
    }

    // E = 0.5*I*omega^2 + 0.5*k*theta^2 [J], library body.
    float springEnergy() const {
        return energyOf(spring_.angularPosition, spring_.angularVelocity);
    }

    // Same formula on the explicit-Euler ghost [J].
    float ghostEnergy() const { return energyOf(ghostAngle_, ghostVelocity_); }

    // (E - E_ref) / E_ref, E_ref = energy at the last reset() or setSpringParams().
    // 0 when E_ref is below kMinEnergyRef (a relative drift of ~nothing is meaningless
    // and would overflow to inf) or when the result is not finite.
    float energyDrift() const {
        if (!(energyRef_ > kMinEnergyRef)) {
            return 0.0f;
        }
        const float drift = (springEnergy() - energyRef_) / energyRef_;
        return std::isfinite(drift) ? drift : 0.0f;
    }

    // Exact trajectory [m] of the current flight's launch:
    // x = v0 cos(a) t, y = v0 sin(a) t - g t^2 / 2.
    Vec2 projectileExact(float t) const {
        const ProjectileParams& pp = activeProjectile_;
        return Vec2(pp.speed * std::cos(pp.launchAngle) * t,
                    pp.speed * std::sin(pp.launchAngle) * t - 0.5f * pp.gravity * t * t);
    }

    // |p_sim - p_exact(projectileTime())| [m]. Frozen once the projectile has landed.
    float projectileError() const {
        return (projectile_.position - projectileExact(projectileTime())).length();
    }

    // R = v0^2 sin(2a) / g [m] of the current flight's launch.
    float exactRange() const {
        const ProjectileParams& pp = activeProjectile_;
        return pp.speed * pp.speed * std::sin(2.0f * pp.launchAngle) / pp.gravity;
    }

    // x [m] where the simulated path crossed y = 0, interpolated between the last two
    // positions. NaN until landed().
    float landingX() const { return landingX_; }

    double time() const { return time_; }
    float dt() const { return dt_; }
    float projectileTime() const { return static_cast<float>(projectileTime_); }

    const RotationalBody& spring() const { return spring_; }
    float ghostAngle() const { return ghostAngle_; }
    float ghostVelocity() const { return ghostVelocity_; }

    const Particle& projectile() const { return projectile_; }
    bool landed() const { return landed_; }

    bool springDiverged() const { return springDiverged_; }
    bool ghostDiverged() const { return ghostDiverged_; }
    // Sim time [s] at the end of the step that blew up (that step was rolled back). NaN if not
    // diverged.
    double springDivergedAt() const { return springDivergedAt_; }
    double ghostDivergedAt() const { return ghostDivergedAt_; }

    const RingBuffer<kHistory>& history() const { return history_; }

  private:
    static constexpr float kMaxAngle = 1e4f;           // [rad]
    static constexpr float kMaxAngularVelocity = 1e6f; // [rad/s]
    static constexpr float kMinEnergyRef = 1e-9f;      // [J]

    static float finiteOr(float value, float fallback) {
        return std::isfinite(value) ? value : fallback;
    }

    static SpringParams sanitize(const SpringParams& in, const SpringParams& prev) {
        SpringParams out;
        out.inertia = std::fmax(finiteOr(in.inertia, prev.inertia), kMinInertia);
        out.stiffness = std::fmax(finiteOr(in.stiffness, prev.stiffness), 0.0f);
        out.damping = std::fmax(finiteOr(in.damping, prev.damping), 0.0f);
        out.initialAngle = finiteOr(in.initialAngle, prev.initialAngle);
        return out;
    }

    // With mass > 0 and finite speed/angle/gravity the projectile can't go non-finite in
    // any flight the UI can produce, so it needs no divergence rollback of its own.
    static ProjectileParams sanitize(const ProjectileParams& in, const ProjectileParams& prev) {
        ProjectileParams out;
        out.mass = std::fmax(finiteOr(in.mass, prev.mass), kMinMass);
        out.speed = std::fmax(finiteOr(in.speed, prev.speed), 0.0f);
        out.launchAngle = finiteOr(in.launchAngle, prev.launchAngle);
        out.gravity = std::fmax(finiteOr(in.gravity, prev.gravity), kMinGravity);
        return out;
    }

    static bool blownUp(float angle, float angularVelocity) {
        return !std::isfinite(angle) || !std::isfinite(angularVelocity) ||
               std::fabs(angle) > kMaxAngle || std::fabs(angularVelocity) > kMaxAngularVelocity;
    }

    float energyOf(float angle, float angularVelocity) const {
        return 0.5f * springParams_.inertia * angularVelocity * angularVelocity +
               0.5f * springParams_.stiffness * angle * angle;
    }

    void applySpringCoefficients() {
        // springParams_ is sanitized, so these library asserts can't fire.
        spring_.setInertia(springParams_.inertia);
        damping_.coefficient = springParams_.damping;
    }

    void stepAll() {
        const double endTime = time_ + static_cast<double>(dt_);
        stepSpring(endTime);
        stepGhost(endTime);
        stepProjectile();
        time_ = endTime;
    }

    // Library code path: forces first, then integrate (integrate clears torque).
    void stepSpring(double endTime) {
        if (springDiverged_) {
            return;
        }
        const RotationalBody before = spring_;
        spring_.applyTorque(-springParams_.stiffness * spring_.angularPosition);
        damping_.apply(spring_);
        spring_.integrate(dt_);
        if (blownUp(spring_.angularPosition, spring_.angularVelocity)) {
            spring_ = before;
            springDiverged_ = true;
            springDivergedAt_ = endTime;
        }
    }

    // REFERENCE ONLY, NOT LIBRARY CODE. Explicit (forward) Euler on the same spring:
    // both updates use the old theta and omega. Its energy grows by about
    // (omega_n*dt)^2 per step, which is why the library uses semi-implicit Euler instead.
    void stepGhost(double endTime) {
        if (ghostDiverged_) {
            return;
        }
        const float th = ghostAngle_;
        const float w = ghostVelocity_;
        const float tau = -springParams_.stiffness * th - springParams_.damping * w;
        const float thNew = th + w * dt_;
        const float wNew = w + (tau / springParams_.inertia) * dt_;
        if (blownUp(thNew, wNew)) {
            ghostDiverged_ = true; // keep the pre-step (old) values
            ghostDivergedAt_ = endTime;
            return;
        }
        ghostAngle_ = thNew;
        ghostVelocity_ = wNew;
    }

    // Library code path. Stops for good once y < 0 after a step.
    void stepProjectile() {
        if (landed_) {
            return;
        }
        const Vec2 prev = projectile_.position;
        projectile_.applyForce(Vec2(0.0f, -activeProjectile_.gravity) * projectile_.mass);
        projectile_.integrate(dt_);
        projectileTime_ += static_cast<double>(dt_);

        const Vec2 cur = projectile_.position;
        if (cur.y < 0.0f) {
            landed_ = true;
            // prev.y >= 0 > cur.y, so the denominator is > 0.
            const float s = prev.y / (prev.y - cur.y);
            landingX_ = prev.x + s * (cur.x - prev.x);
        }
    }

    void pushSample() {
        history_.push(Sample{static_cast<float>(time_), spring_.angularPosition,
                             spring_.angularVelocity, springEnergy(), ghostEnergy(),
                             projectileError()});
        lastSampleTime_ = time_;
    }

    SpringParams springParams_;
    ProjectileParams projectileParams_; // pending: applied by the next reset()
    ProjectileParams activeProjectile_; // the current flight's launch
    float dt_ = 0.01f;                  // [s]

    double time_ = 0.0;        // [s]
    double accumulator_ = 0.0; // [s] wall time not yet stepped

    RotationalBody spring_{};
    AngularDamping damping_{};
    float energyRef_ = 0.0f; // [J]

    float ghostAngle_ = 0.0f;    // [rad]
    float ghostVelocity_ = 0.0f; // [rad/s]

    Particle projectile_{};
    double projectileTime_ = 0.0; // [s] flight time, frozen at landing
    bool landed_ = false;
    float landingX_ = std::numeric_limits<float>::quiet_NaN();

    bool springDiverged_ = false;
    bool ghostDiverged_ = false;
    double springDivergedAt_ = std::numeric_limits<double>::quiet_NaN();
    double ghostDivergedAt_ = std::numeric_limits<double>::quiet_NaN();

    RingBuffer<kHistory> history_;
    double lastSampleTime_ = 0.0; // [s] sim time of the newest sample (unused while empty)
};
