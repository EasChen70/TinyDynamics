#include "TestCheck.h"
#include <cmath>
#include <cstddef>
#include <iostream>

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
    // Either outcome counts as growth: diverging is just growth past the bounds.
    CHECK(m.ghostDiverged() || m.ghostEnergy() > 2.0f * e0);
    if (m.ghostDiverged()) {
        std::cout << "(ghost diverged at t = " << m.ghostDivergedAt() << " s) ";
    } else {
        std::cout << "(ghost E: " << e0 << " -> " << m.ghostEnergy() << " J, x"
                  << m.ghostEnergy() / e0 << ", not diverged) ";
    }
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

    std::cout << "All PlaygroundModel tests passed.\n";

    return 0;
}
