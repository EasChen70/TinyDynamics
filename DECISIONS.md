# Decisions

## Ray direction is normalized at construction

**Context.** `Ray::pointAt(t)` returns `origin + direction * t`. `t` only equals
distance when `direction` has length 1. For example, with `direction = (2, 0)`,
a wall 3 m away is hit at `t = 1.5`. If Lidar reported that `t`, every reading
would be quietly off by the direction's length.

**Decision.** `Ray`'s constructor normalizes `direction`, and asserts if it is
zero. So `t` always means meters from `origin`.

**Alternative rejected.** Allow any length and have raycast convert with
`distance = t * direction.length()`. Every caller would have to remember the
conversion. A zero direction would also get through construction and only show
up as a missed hit or a 0/0 inside the intersection math.

**Consequences.**
- Raycast and Lidar can use `t` directly as range.
- A zero direction fails at the line that builds the bad ray.
- `Ray` is no longer an aggregate. `Ray{origin, dir}` still works, but it now
  calls the constructor. `Segment` stays a plain aggregate.
- `origin` and `direction` are private, with read-only getters. A public field
  would let `ray.direction = Vec2(2, 0)` break the invariant after
  construction. This is stricter than `Particle`, which only documents "use
  setMass()". Here the type itself enforces the rule.
- There is no default constructor, so `std::vector<Ray> rays(360)` won't
  compile. Build ray lists with `reserve` + `push_back`/`emplace_back`.
- The zero-direction assert is compiled out in Release (and the Python module
  is always Release). There, a zero direction quietly becomes `(0, 0)` and the
  ray hits nothing. Revisit this when `Lidar` gets Python bindings.

## The visualizer is opt-in and holds no physics

**Context.** The visualizer needs raylib, Dear ImGui, ImPlot and rlImGui, which
are downloaded and compiled on first configure (1-3 minutes). `verify`, the
pre-commit hook and `pip install .` all build the library, and none of them
should need a GPU, a network or a GUI toolkit. Separately, a scene that
re-implements a step (say, its own spring update) would show a plot that agrees
with itself but not with the library, so the picture could be wrong while every
test passes.

**Decision.** `TD_BUILD_VIZ` defaults to OFF in the root `CMakeLists.txt`, and
the app builds in its own `build-viz/` directory (Debug, `TD_BUILD_TESTS=OFF`).
Scenes only call the library. All state and stepping live in
`PlaygroundModel` (`viz/playground/PlaygroundModel.h`), which includes only
`td/` headers and the standard library; `PlaygroundScene` draws it. The one
hand-written integrator is the explicit-Euler ghost, labeled "reference only,
not library code".

**Alternative rejected.** Build the visualizer by default, or keep the stepping
inside the scene's `update()`. The first makes every `verify` run and every
Python install depend on four downloads and a window system. The second can
only be tested by opening a window, so the claims the plots make (library
energy drift 1.0% over 100 s at k = 2, ghost energy x54 over the same run,
error order 0.99996 when dt halves) would be checked by eye.

**Consequences.**
- `tests/test_playground_model.cpp` (AC1-AC9, R1-R5) runs inside `verify` in
  Debug and Release with no window; it adds the project's ninth test.
- The scene is a thin layer. A bug that shows up only in drawing is a scene
  bug; a wrong number is a model bug and gets a model test first.
- `viz/` adds the only dependencies outside this repo, pinned in
  `viz/CMakeLists.txt` (raylib 6.2, ImGui v1.92.7, ImPlot v1.1, rlImGui at one
  commit). A GUI break after a dependency bump is not caught by `verify`;
  check it with the `--preset ... --screenshot` smoke runs.
- The ghost's integrator is a second copy of the spring update. It must not
  be reused as library code, and it needs a revisit if the library's
  integrator changes.
- A new scene (servo, lidar) should follow the same split: model in a
  window-free header with tests, scene on top.

## Playground parameters are sanitized, not asserted

**Context.** Ctrl+click on an ImGui slider lets the user type a value instead
of dragging. The scene's sliders use `ImGuiSliderFlags_AlwaysClamp`, but that
is one layer in the GUI; the model can be driven by other callers (tests,
future scenes) and must not depend on it. The visualizer
runs Debug on purpose, where library asserts abort the whole app:
`RotationalBody::setInertia(0)` would kill the window mid-experiment. In
Release, where asserts are compiled out, the same input is worse: inertia 0
divides by zero and puts NaN or Inf into the history that the plots read. The
critic review in `0808dc0` reproduced both paths.

**Decision.** `PlaygroundModel` sanitizes `SpringParams` and
`ProjectileParams` on entry (constructor, `setSpringParams`,
`setProjectileParams`, `setDt`) and never asserts on them. A non-finite field
keeps the previous value (the default in the constructor); a finite
out-of-range field is clamped: inertia, mass and gravity to at least 1e-3,
stiffness, damping and speed to at least 0. `setDt` ignores a non-finite or
non-positive dt. `advance()` ignores non-finite or non-positive frame times.
The scene adds a second layer: every slider edit that yields a non-finite
value reverts to the value before the edit.

**Alternative rejected.** Assert on bad parameters, as the library does.
In Debug that turns a typo in a text field into a crash. In Release it does
nothing, and the plots then show NaN. Relying on the slider clamp alone
fails the same way for any caller that skips the slider.

**Consequences.**
- The model never holds a non-finite sample, in Debug or Release (test R2).
  `springParams()` and `projectileParams()` return the sanitized values, which
  can differ from what the caller passed.
- The slider clamp alone is not enough. ImGui's Ctrl+click text entry parses
  "nan", and `ImGuiSliderFlags_AlwaysClamp` leaves NaN untouched, so typing
  `nan` into the dt slider reached `setDt` and aborted the Debug app when
  `setDt` still asserted (found in review). Hence no asserts at all here, and
  the scene-side revert (test R6 covers `setDt`).
- Clamping hides the user's mistake. This is acceptable for a playground and
  wrong for a library: `RotationalBody` and `Particle` keep their asserts, and
  nothing here changes what Python callers get (Release, no asserts).
- The stability limit follows the sanitized values, so a clamped inertia of
  1e-3 gives a tiny dt_crit and an immediate divergence warning; that is the
  correct answer for that input.
