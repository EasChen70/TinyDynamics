#include "TestCheck.h"
#include <cmath>
#include <cstddef>
#include <iostream>
#include <limits>

#include "playground/PlaygroundModel.h"

// Tests for viz/playground/PlaygroundModel.h, one per acceptance criterion
// (AC1-AC9 in the visualizer plan). Each test prints its measured value so a
// reviewer can see the margin, not just PASS.

namespace {

bool sampleFinite(const Sample& s) {
    return std::isfinite(s.t) && std::isfinite(s.angle) && std::isfinite(s.angularVelocity) &&
           std::isfinite(s.energy) && std::isfinite(s.ghostEnergy) &&
           std::isfinite(s.projectileError);
}

SpringParams undampedSoftSpring() {
    SpringParams sp;
    sp.inertia = 0.5f;
    sp.stiffness = 2.0f;
    sp.damping = 0.0f;
    return sp;
}

} // namespace

// AC1: undamped spring, semi-implicit Euler keeps energy bounded over 100 s.
void testEnergyBounded() {
    PlaygroundModel m(undampedSoftSpring(), {}, 0.01f);
    float worst = 0.0f;
    for (int i = 0; i < 10000; ++i) {
        m.stepOnce();
        worst = std::fmax(worst, std::fabs(m.energyDrift()));
    }
    CHECK(std::fabs(m.time() - 10000.0 * static_cast<double>(m.dt())) < 1e-9); // ~100 s
    CHECK(!m.springDiverged());
    CHECK(worst < 0.02f);
    std::cout << "(max |drift| = " << worst * 100.0f << "%) ";
}

// AC2: with damping c = 0.5, library energy never increases step to step.
void testDampingMonotone() {
    SpringParams sp;
    sp.damping = 0.5f;
    PlaygroundModel m(sp, {}, 0.01f);
    float previous = m.springEnergy();
    const float e0 = previous;
    float worstRise = -1e30f;        // largest E[n+1] - E[n] seen [J]
    for (int i = 0; i < 2000; ++i) { // 20 s, E falls by ~e^-20
        m.stepOnce();
        const float e = m.springEnergy();
        worstRise = std::fmax(worstRise, e - previous);
        CHECK(e <= previous + 1e-6f);
        previous = e;
    }
    CHECK(previous < 0.01f * e0); // and it actually decayed
    std::cout << "(largest step change = " << worstRise << " J, E: " << e0 << " -> " << previous
              << " J) ";
}

// AC3: same run as AC1, the explicit-Euler ghost gains energy (> 2x in 100 s).
void testGhostEnergyGrows() {
    PlaygroundModel m(undampedSoftSpring(), {}, 0.01f);
    const float e0 = m.ghostEnergy();
    for (int i = 0; i < 10000; ++i) {
        m.stepOnce();
    }
    // Strict: at these parameters the ghost must grow *measurably*, not diverge. A broken
    // ghost formula that produced NaN would diverge and must not pass this test.
    CHECK(!m.ghostDiverged());
    CHECK(m.ghostEnergy() > 2.0f * e0);
    std::cout << "(ghost E: " << e0 << " -> " << m.ghostEnergy() << " J, x" << m.ghostEnergy() / e0
              << ") ";
}

// AC4: the accumulator takes whole steps and carries the remainder.
// 0.25, 1.125 and 0.125 are exact in binary, so this checks logic, not rounding.
void testAccumulator() {
    PlaygroundModel m({}, {}, 0.25f);
    PlaygroundModel::AdvanceResult r = m.advance(1.125);
    CHECK(r.steps == 4);
    CHECK(!r.capped);
    CHECK(m.time() == 1.0);
    CHECK(m.history().size() == 1); // one sample per advance()

    r = m.advance(0.125); // 0.125 carried + 0.125 = one full step
    CHECK(r.steps == 1);
    CHECK(!r.capped);
    CHECK(m.time() == 1.25);
    CHECK(m.history().size() == 2);

    r = m.advance(0.1); // less than dt: no step, no sample
    CHECK(r.steps == 0);
    CHECK(m.history().size() == 2);
}

// AC5: the per-frame step cap drops the backlog instead of freezing.
void testStepCap() {
    PlaygroundModel m({}, {}, 1e-4f);
    PlaygroundModel::AdvanceResult r = m.advance(10.0);
    CHECK(r.steps == PlaygroundModel::kMaxStepsPerFrame);
    CHECK(r.steps == 5000);
    CHECK(r.capped);
    // dt is float, and 1e-4f != 1e-4, so the time is 5000 * double(1e-4f) (~0.49999999 s).
    // Compare against that exactly-representable target; the gap to a nominal 0.5 is
    // printed below and is far larger than 1e-9 by construction.
    const double expected = 5000.0 * static_cast<double>(m.dt());
    CHECK(std::fabs(m.time() - expected) < 1e-9);
    CHECK(std::fabs(m.time() - 0.5) < 1e-7); // nominal, at float-dt resolution

    r = m.advance(0.0); // backlog was dropped, so nothing is left to step
    CHECK(r.steps == 0);
    CHECK(!r.capped);
    std::cout << "(time = " << m.time() << " s, |time - 0.5| = " << std::fabs(m.time() - 0.5)
              << ", |time - 5000*dt| = " << std::fabs(m.time() - expected) << ") ";
}

// AC6: projectile error at t = 1 s is first order in dt.
float projectileErrorAtOneSecond(float dt, int steps) {
    PlaygroundModel m({}, {}, dt);
    for (int i = 0; i < steps; ++i) {
        m.stepOnce();
    }
    CHECK(!m.landed()); // default flight lasts ~1.9 s
    CHECK(std::fabs(m.projectileTime() - 1.0f) < 1e-4f);
    return m.projectileError();
}

void testProjectileFirstOrder() {
    const float e1 = projectileErrorAtOneSecond(0.01f, 100);
    const float e2 = projectileErrorAtOneSecond(0.005f, 200);
    CHECK(e1 > 0.0f && e2 > 0.0f);
    const float order = std::log2(e1 / e2);
    CHECK(order > 0.8f && order < 1.2f);
    std::cout << "(e(0.01) = " << e1 << " m, e(0.005) = " << e2 << " m, order = " << order << ") ";
}

// AC7: dt above dt_crit diverges, and history never stores NaN/Inf.
void testDivergence() {
    PlaygroundModel m({}, {}, 0.5f);
    CHECK(m.dt() > m.stabilityLimit()); // 0.5 > ~0.316
    int steps = 0;
    while (!m.springDiverged() && steps < 200) {
        m.stepOnce();
        ++steps;
    }
    CHECK(m.springDiverged());
    CHECK(std::isfinite(m.springDivergedAt()));
    // A few more steps after divergence must still only store finite samples.
    for (int i = 0; i < 20; ++i) {
        m.stepOnce();
    }
    const RingBuffer<PlaygroundModel::kHistory>& h = m.history();
    CHECK(h.size() == static_cast<std::size_t>(steps + 20));
    for (std::size_t i = 0; i < h.size(); ++i) {
        CHECK(sampleFinite(h[i]));
    }
    CHECK(std::isfinite(m.springEnergy()));
    std::cout << "(spring diverged after " << steps << " steps, t = " << m.springDivergedAt()
              << " s; ghost " << (m.ghostDiverged() ? "diverged" : "did not diverge") << ") ";
}

// AC8: reset() restores the initial state and clears flags and history.
void testReset() {
    PlaygroundModel m({}, {}, 0.5f); // unstable dt, so both flags and landing get set
    for (int i = 0; i < 50; ++i) {
        m.stepOnce();
    }
    CHECK(m.springDiverged() && m.ghostDiverged() && m.landed());
    CHECK(m.history().size() == 50);

    m.reset();
    const SpringParams& sp = m.springParams();
    const ProjectileParams& pp = m.projectileParams();
    CHECK(m.time() == 0.0);
    CHECK(m.spring().angularPosition == sp.initialAngle);
    CHECK(m.spring().angularVelocity == 0.0f);
    CHECK(m.ghostAngle() == sp.initialAngle);
    CHECK(m.ghostVelocity() == 0.0f);
    CHECK(m.projectile().position.nearlyEqual(Vec2(0.0f, 0.0f)));
    const Vec2 v0(pp.speed * std::cos(pp.launchAngle), pp.speed * std::sin(pp.launchAngle));
    CHECK(m.projectile().velocity.nearlyEqual(v0));
    CHECK(m.projectileTime() == 0.0f);
    CHECK(!m.landed());
    CHECK(std::isnan(m.landingX()));
    CHECK(!m.springDiverged());
    CHECK(!m.ghostDiverged());
    CHECK(std::isnan(m.springDivergedAt()));
    CHECK(std::isnan(m.ghostDivergedAt()));
    CHECK(m.history().size() == 0);
    CHECK(m.energyDrift() == 0.0f);
}

// AC9: stepOnce() advances exactly one dt and pushes exactly one sample.
void testSingleStep() {
    PlaygroundModel m;
    const double dt = static_cast<double>(m.dt());
    m.stepOnce();
    CHECK(m.time() == dt);
    CHECK(m.history().size() == 1);
    CHECK(m.history()[0].t == static_cast<float>(dt));
    m.stepOnce();
    CHECK(m.time() == dt + dt); // exact: doubling a double
    CHECK(m.history().size() == 2);
}

// ---- Regression tests from the critic review (R1-R5) ----

// R1: projectile params are applied on reset() only; the flight in progress keeps
// its launch (exact solution, range, and gravity).
void testProjectileParamsDeferred() {
    PlaygroundModel m({}, {}, 0.01f);
    for (int i = 0; i < 50; ++i) {
        m.stepOnce();
    }
    const float errBefore = m.projectileError();
    const float rangeBefore = m.exactRange();
    const float vyBefore = m.projectile().velocity.y;

    ProjectileParams changed;
    changed.speed = 30.0f;
    changed.gravity = 1.0f;
    m.setProjectileParams(changed);
    CHECK(m.projectileError() == errBefore);
    CHECK(m.exactRange() == rangeBefore);
    m.stepOnce();
    const float dvy = m.projectile().velocity.y - vyBefore;
    CHECK(std::fabs(dvy - (-9.81f * 0.01f)) < 1e-4f); // still the launch gravity

    m.reset(); // now applied
    CHECK(std::fabs(m.projectile().velocity.length() - 30.0f) < 1e-4f);
    std::cout << "(err held at " << errBefore << " m, dvy = " << dvy << ") ";
}

// R2: NaN, zero and negative parameters are sanitized: no assert fires (Debug), and
// history and derived values stay finite (Release).
void testParamsSanitized() {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    PlaygroundModel m({}, {}, 0.01f);

    SpringParams bad;
    bad.inertia = 0.0f;  // library asserts on this
    bad.stiffness = nan; // falls back to previous
    bad.damping = -0.5f; // would add energy
    m.setSpringParams(bad);
    CHECK(m.springParams().inertia >= PlaygroundModel::kMinInertia);
    CHECK(m.springParams().stiffness == 20.0f);
    CHECK(m.springParams().damping == 0.0f);

    ProjectileParams badP;
    badP.mass = 0.0f;
    badP.speed = nan;
    m.setProjectileParams(badP);
    m.reset();
    CHECK(m.projectileParams().mass >= PlaygroundModel::kMinMass);
    CHECK(m.projectileParams().speed == 12.0f);

    for (int i = 0; i < 300; ++i) {
        m.stepOnce();
    }
    for (std::size_t i = 0; i < m.history().size(); ++i) {
        CHECK(sampleFinite(m.history()[i]));
    }
    CHECK(std::isfinite(m.energyDrift()) && std::isfinite(m.projectileError()) &&
          std::isfinite(m.stabilityLimit()));
    std::cout << "(I clamped to " << m.springParams().inertia << ", all finite) ";
}

// R3: stabilityLimit() accounts for damping: just below it the spring stays bounded,
// just above it the spring diverges. Swept over the cases the critic reproduced.
void testStabilityLimitDamped() {
    struct Case {
        float inertia, stiffness, damping;
    };
    const Case cases[] = {
        {0.5f, 20.0f, 0.0f}, {0.5f, 20.0f, 1.0f}, {0.5f, 20.0f, 5.0f}, {0.05f, 0.0f, 5.0f}};
    for (const Case& c : cases) {
        SpringParams sp;
        sp.inertia = c.inertia;
        sp.stiffness = c.stiffness;
        sp.damping = c.damping;
        const float limit = PlaygroundModel(sp).stabilityLimit();
        CHECK(std::isfinite(limit) && limit > 0.0f);

        // Start from the default spring and take a few steps so the body is moving, then
        // switch to the case live. With k = 0 and omega = 0 nothing would ever move, so an
        // unstable mode would never be excited and the "above" check would pass vacuously.
        PlaygroundModel below({}, {}, 0.97f * limit);
        PlaygroundModel above({}, {}, 1.03f * limit);
        for (int i = 0; i < 3; ++i) {
            below.stepOnce();
            above.stepOnce();
        }
        CHECK(below.spring().angularVelocity != 0.0f);
        below.setSpringParams(sp);
        above.setSpringParams(sp);
        for (int i = 0; i < 3000; ++i) {
            below.stepOnce();
            above.stepOnce();
        }
        CHECK(!below.springDiverged());
        CHECK(above.springDiverged());
        std::cout << "(c=" << c.damping << ": " << limit << " s) ";
    }
    // Undamped: reduces to 2/omega_n. No stiffness and no damping: no limit.
    CHECK(std::fabs(PlaygroundModel().stabilityLimit() - 2.0f / std::sqrt(40.0f)) < 1e-6f);
    SpringParams free;
    free.stiffness = 0.0f;
    CHECK(std::isinf(PlaygroundModel(free).stabilityLimit()));
}

// R4: a tiny-but-nonzero energy reference can't make energyDrift() infinite.
void testEnergyDriftTinyReference() {
    SpringParams sp;
    sp.initialAngle = 1e-20f; // E_ref ~ 1e-39 J (denormal)
    PlaygroundModel m(sp, {}, 0.5f);
    for (int i = 0; i < 20; ++i) {
        m.stepOnce();
        CHECK(std::isfinite(m.energyDrift()));
    }
}

// R5: non-finite or non-positive frame time is ignored instead of stalling advance().
void testAdvanceIgnoresBadInput() {
    PlaygroundModel m({}, {}, 0.01f);
    CHECK(m.advance(std::numeric_limits<double>::quiet_NaN()).steps == 0);
    CHECK(m.advance(-5.0).steps == 0);
    CHECK(m.advance(std::numeric_limits<double>::infinity()).steps == 0);
    const int steps = m.advance(1.0).steps;
    CHECK(steps == 100 || steps == 99); // 1.0 / float(0.01) rounds either way
    std::cout << "(advance(1.0) after bad input took " << steps << " steps) ";
}

// R6: setDt sanitizes instead of asserting (a typed "nan" in the dt slider aborted the
// Debug app): NaN, inf, 0 and negative values are ignored and the previous dt kept.
void testSetDtSanitized() {
    PlaygroundModel m({}, {}, 0.01f);
    m.setDt(std::numeric_limits<float>::quiet_NaN());
    m.setDt(std::numeric_limits<float>::infinity());
    m.setDt(0.0f);
    m.setDt(-1.0f);
    CHECK(m.dt() == 0.01f);
    m.setDt(0.02f);
    CHECK(m.dt() == 0.02f);
}

// R7: history is sampled by sim time, so the 600 samples cover the plots' 10 s window at
// any sim speed (sampling per frame covered only ~6 s at 0.1x and ~1 s at dt = 1e-4).
void testHistoryCoversTenSeconds() {
    struct Case {
        float dt;
        double speed;
    };
    const Case cases[] = {{0.01f, 0.1}, {0.01f, 1.0}, {1e-4f, 0.1}, {0.01f, 4.0}};
    for (const Case& c : cases) {
        PlaygroundModel m({}, {}, c.dt);
        const double frame = c.speed / 60.0;
        // 60 s of sim time: enough to fill the history at every speed (4x: 900 frames).
        const int frames = static_cast<int>(60.0 / frame);
        for (int i = 0; i < frames; ++i) {
            m.advance(frame);
        }
        const RingBuffer<PlaygroundModel::kHistory>& h = m.history();
        const double span = h[h.size() - 1].t - h[0].t;
        CHECK(h.size() == PlaygroundModel::kHistory);
        CHECK(span >= 9.9);
        std::cout << "(" << c.speed << "x dt=" << c.dt << ": " << span << " s) ";
    }
}

int main() {
    std::cout << "Running PlaygroundModel tests...\n";

    std::cout << "  AC1 energy bounded... ";
    testEnergyBounded();
    std::cout << "PASS\n";

    std::cout << "  AC2 damping monotone... ";
    testDampingMonotone();
    std::cout << "PASS\n";

    std::cout << "  AC3 ghost grows... ";
    testGhostEnergyGrows();
    std::cout << "PASS\n";

    std::cout << "  AC4 accumulator... ";
    testAccumulator();
    std::cout << "PASS\n";

    std::cout << "  AC5 step cap... ";
    testStepCap();
    std::cout << "PASS\n";

    std::cout << "  AC6 convergence order... ";
    testProjectileFirstOrder();
    std::cout << "PASS\n";

    std::cout << "  AC7 divergence... ";
    testDivergence();
    std::cout << "PASS\n";

    std::cout << "  AC8 reset... ";
    testReset();
    std::cout << "PASS\n";

    std::cout << "  AC9 single step... ";
    testSingleStep();
    std::cout << "PASS\n";

    std::cout << "  R1 projectile params deferred... ";
    testProjectileParamsDeferred();
    std::cout << "PASS\n";

    std::cout << "  R2 params sanitized... ";
    testParamsSanitized();
    std::cout << "PASS\n";

    std::cout << "  R3 damped stability limit... ";
    testStabilityLimitDamped();
    std::cout << "PASS\n";

    std::cout << "  R4 drift with tiny reference... ";
    testEnergyDriftTinyReference();
    std::cout << "PASS\n";

    std::cout << "  R5 advance ignores bad input... ";
    testAdvanceIgnoresBadInput();
    std::cout << "PASS\n";

    std::cout << "  R6 setDt sanitized... ";
    testSetDtSanitized();
    std::cout << "PASS\n";

    std::cout << "  R7 history covers 10 s... ";
    testHistoryCoversTenSeconds();
    std::cout << "PASS\n";

    std::cout << "All PlaygroundModel tests passed.\n";

    return 0;
}
