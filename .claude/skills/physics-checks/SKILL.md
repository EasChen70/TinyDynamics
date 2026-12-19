---
name: physics-checks
description: Recipes for testing numerical and physical correctness in TinyDynamics — energy drift, convergence order under dt halving, degenerate inputs, symmetry/invariance, float precision, and Release-mode (asserts off) behavior. Use when writing or reviewing tests for integrators, bodies, forces, actuators, or raycasting, or when a change touches numerical code.
---

# physics-checks

Generic code review misses physics bugs: code can compile, pass example-based tests, and still
gain energy, converge at the wrong order, or misbehave at grazing angles. Pick the recipes that
apply to the change and write them as `CHECK`-based tests.

| Changed code | Minimum checks |
|---|---|
| Integrator / `integrate(dt)` | convergence order, energy or momentum drift, dt <= 0 contract |
| Force / torque / damping | sign and units, zero-input, applied-before-integrate ordering |
| Actuator (servo) | clamp at limits, rate limit, deadband edge, large dt |
| Geometry / raycast | rotation and translation invariance, parallel/collinear, grazing, origin-on-segment |
| Anything with an `assert` | Release behavior (assert gone) |

Full recipes with code: [references/recipes.md](references/recipes.md). Read only the sections you need:
1. Convergence order (dt halving)
2. Energy / momentum drift bound
3. Degenerate and boundary inputs
4. Invariance and symmetry
5. Float tolerance
6. Release mode (asserts compiled out)

Always run `verify --release` after adding these: several of them only matter when asserts are off.
