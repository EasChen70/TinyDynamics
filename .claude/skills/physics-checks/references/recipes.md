# Physics check recipes

All snippets use `CHECK` from `tests/TestCheck.h` and the real APIs in `include/td/`.
Semi-implicit (symplectic) Euler: `v += a*dt; x += v*dt;` — first order globally, but bounded
energy error for oscillators (no secular drift).

## 1. Convergence order (dt halving)

If the method has order p, halving dt divides the error by about 2^p. Measure it instead of trusting it.

```cpp
// Free fall from rest for T = 1 s; exact x(T) = -g T^2 / 2.
float errorFor(float dt) {
    Particle p(1.0f);
    int steps = static_cast<int>(1.0f / dt + 0.5f);
    for (int i = 0; i < steps; ++i) {
        p.applyForce(Vec2(0.0f, -9.81f) * p.mass);
        p.integrate(dt);
    }
    float exact = -0.5f * 9.81f;
    return std::fabs(p.position.y - exact);
}

void testFirstOrderConvergence() {
    float e1 = errorFor(0.01f), e2 = errorFor(0.005f);
    float order = std::log2(e1 / e2);
    CHECK(order > 0.8f && order < 1.2f);   // first order
}
```

Pitfalls: choose dt so float rounding is far below truncation error (don't go below ~1e-4 with float);
make `steps * dt` land exactly on T.

## 2. Energy / momentum drift bound

For a conservative system (spring, pendulum), semi-implicit Euler keeps energy bounded. Explicit
Euler grows it. A test that runs many periods and bounds |E - E0| / E0 catches a swapped update order.

```cpp
// Undamped rotational spring: tau = -k * angularPosition. E = 0.5*I*w^2 + 0.5*k*angularPosition^2.
void testSpringEnergyBounded() {
    const float I = 0.5f, k = 2.0f, dt = 0.01f;
    RotationalBody b(I, 1.0f, 0.0f);
    auto energy = [&] { return 0.5f*I*b.angularVelocity*b.angularVelocity + 0.5f*k*b.angularPosition*b.angularPosition; };
    const float e0 = energy();
    float worst = 0.0f;
    for (int i = 0; i < 100000; ++i) {          // ~ 1000 s, many periods
        b.applyTorque(-k * b.angularPosition);
        b.integrate(dt);
        worst = std::fmax(worst, std::fabs(energy() - e0) / e0);
    }
    CHECK(worst < 0.02f);                        // bounded, no secular growth
}
```

With damping: CHECK energy is non-increasing every step (`energy() <= previous + 1e-6f`).
Field names match `include/td/physics/RotationalBody.h` and `Particle.h` as of this writing.

## 3. Degenerate and boundary inputs

- `dt <= 0`: `integrate()` asserts `dt > 0`. That is a Debug-only guard; decide and test what Release does (see section 6).
- Zero mass / inertia: what is the contract? Assert, clamp, or documented UB — test whichever it is.
- Zero vector: `Vec2(0,0).normalized()` and anything built on it (e.g. `Ray` asserts in Debug).
- Limits: servo target exactly at `minAngle`/`maxAngle`, error exactly equal to the deadband.
- Large dt: rate-limited actuator must not overshoot the target in one step.

## 4. Invariance and symmetry

Physics doesn't care where the origin is or which way the axes point. Rotate or translate the
whole scene and the scalar results must match.

```cpp
// Raycast range must be unchanged when ray + segments are rotated by the same angle.
// (When Raycast exists.) for theta in {0.3, 1.0, 2.5}: CHECK(nearly(rangeRotated, range)).
```

Also: mirror symmetry (a scene and its mirror image give mirrored readings), time reversal for
undamped systems (integrate forward N steps, negate velocity, integrate N steps, return near start).

For geometry specifically: parallel ray and segment, collinear overlap, hit exactly at a segment
endpoint, ray origin lying on the segment, grazing angles (~1e-4 rad).

## 5. Float tolerance

- Use a relative + absolute tolerance: `|a-b| <= atol + rtol*|b|`. Pure absolute tolerances break
  at large magnitudes; pure relative ones break near zero.
- Reasonable defaults for float: `atol = 1e-5`, `rtol = 1e-5` for single operations; looser after
  long integrations. Use `Vec2::nearlyEqual` where it exists.
- When in doubt, compute a reference with `double` and compare.

## 6. Release mode (asserts compiled out)

The Python module is always built Release. For every `assert` guarding an input:
1. Decide what Release should do (clamp, return a sentinel, quietly produce zero).
2. Document it in the header and DECISIONS.md (see the Ray zero-direction note).
3. Test the Release behavior with `CHECK` and run `verify --release`. A test that relies on an
   assert firing is a Debug-only test; say so in its name.
