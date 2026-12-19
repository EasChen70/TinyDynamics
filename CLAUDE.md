# TinyDynamics: notes for Claude

Header-only C++17 physics primitives plus a pybind11 module (`tinydynamics`) that `../LookAt`
uses as its pan/tilt plant. README.md is the user-facing doc; this file is operational facts.

## Build and test
- **Use the `verify` Skill**: `py -3 .claude/skills/verify/scripts/verify.py [--release] [--python]`.
  It prints a ≤20-line summary. Don't hand-roll g++ builds in the scratchpad.
- Manual equivalents (CMake 4.x on PATH, Visual Studio 18 multi-config generator, so `--config`/`-C` are required):
  - `cmake -S . -B build` → `cmake --build build --config Debug` → `ctest --test-dir build -C Debug --output-on-failure`
  - Release too: tests use `CHECK` (tests/TestCheck.h), which stays active under NDEBUG.
  - Python: `.venv/Scripts/python -m pip install .` then `.venv/Scripts/python -m pytest -q`.
    pytest tests the *installed* wheel, so reinstall after touching `include/` or `python/src/`
    (`verify --python` does this only when needed).
- `clang-format` is not on PATH; a PostToolUse hook formats edited C++ files using the VS LLVM copy.
  It only touches files that are new or already clean at HEAD (most existing files predate
  `.clang-format`), so don't hand-reformat old files inside a logic change.
- A PreToolUse hook blocks `git commit` while the Debug tests fail.

## Layout
- `include/td/{math,physics,actuators,sensors}/` — headers, grouped by layer.
- Tests: `tests/test_<name>.cpp` + add `<name>` to `TD_TESTS` in `CMakeLists.txt`.
- Bindings: `python/src/bind_<type>.cpp`, declare in `python/src/bindings.h`, call in
  `python/src/module.cpp`, export in `python/tinydynamics/__init__.py`, test in `python/tests/`.
- New type end-to-end: follow the `add-primitive` Skill.

## Invariants (break these and results are silently wrong)
- Angles are **radians**, time is **seconds**, everywhere.
- Apply every force/torque (damping included) **before** `integrate(dt)`; `integrate` clears them.
- Tests use `CHECK`, never `assert`.
- `assert` is compiled out in Release, and the Python module is always Release: don't rely on an
  assert to protect Python callers.
- Read `DECISIONS.md` before changing `sensors/` (e.g. `Ray` direction is always unit length, so `t` is meters).
- Record new invariants with the `decision-record` Skill.

## Visualizer
- Opt-in (`TD_BUILD_VIZ`, default OFF), own dir, never needed for `verify`:
  `cmake -S . -B build-viz -DTD_BUILD_VIZ=ON -DTD_BUILD_TESTS=OFF` →
  `cmake --build build-viz --config Debug --target td_viz` → `build-viz/viz/Debug/td_viz.exe`.
  Debug on purpose (library asserts stay on). First configure downloads raylib/imgui/implot/rlImGui.
- No physics in `viz/`: scenes only call the library. The explicit-Euler ghost in
  `viz/playground/PlaygroundModel.h` is the one labeled exception.
- `PlaygroundModel` is pure C++ (no raylib/imgui), tested by `tests/test_playground_model.cpp`
  (AC1-AC9, R1-R7; part of `verify`). It sanitizes params and dt instead of asserting (a typed
  "nan" in a slider aborted the Debug app): NaN keeps the previous value, out-of-range is clamped.
  History is sampled by sim time (1/60 s), so 600 samples always cover the plots' 10 s.
- Checking the GUI without a human: `td_viz --preset default|unstable|damped --frames N
  --screenshot out.png [--size WxH]`, then Read the PNG. Write PNGs outside the repo. Exits 0
  only if the PNG was written (1 if not: no window, closed early, unwritable); bad flags exit 2.
- Add a scene: subclass `viz/Scene.h`, push it in `viz/main.cpp`, keep its state in a window-free model.
- See DECISIONS.md ("visualizer is opt-in", "parameters are sanitized").

## Current state
- `sensors/Lidar.h`, `sensors/Raycast.h`, `src/sensors/*.cpp`, `viz/lidar_sandbox.cpp` are empty
  stubs on purpose (lidar sandbox in progress). Only `Ray` and `Segment` are implemented.
- The physics playground scene is the only visualizer scene so far (9 tests in `verify`).

## Agents
- `scout`: read-only research, returns a cited one-page brief.
- `critic`: adversarial verifier for physics/math/sensor changes; findings come with failing tests.
- `builder`: implements one well-specified task in a worktree; needs acceptance criteria.
- `scribe`: updates README/CLAUDE.md/DECISIONS.md from merged code; runs every command it documents.
- `/tutor`: learning mode (predict-then-run, explain-back). Only loads when invoked.
