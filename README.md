# TinyDynamics

**TinyDynamics** is a header-only C++17 library of lightweight physics primitives, plus a simulated **MG90S pan/tilt servo unit** used as the plant for [LookAt](../LookAt). The servo simulation is also available from Python through `pybind11`.

> **Units:** angles are in **radians** and time is in **seconds** throughout.

---

## What's Inside

Headers live in `include/td/`, grouped by layer: `math/`, `physics/`, `actuators/`.

| Header | Type | Purpose |
|---|---|---|
| `math/Vec2.h` / `math/Vec3.h` | `Vec2`, `Vec3` | Float vector math: arithmetic, length, normalize, dot, cross |
| `physics/Particle.h` | `Particle` | 2D point mass with force accumulation |
| `physics/RotationalBody.h` | `RotationalBody` | Single-axis rigid body with torque accumulation |
| `physics/Damping.h` | `AngularDamping` | Viscous damping torque (τ = −c·ω) for a `RotationalBody` |
| `actuators/ServoActuator.h` | `ServoActuator` | Kinematic MG90S model: rate-limited, clamped, with deadband |
| `actuators/PanTiltSim.h` | `PanTiltSim` | Two `ServoActuator`s combined into a pan/tilt unit |

**Simulation loop:** bodies collect forces or torques, then `integrate(dt)` advances state with semi-implicit Euler and clears them. Apply every force, damping included, *before* calling `integrate`.

---

## C++ Usage

Link the `tinydynamics` CMake target, or add `include/` to your include path:

```cmake
add_subdirectory(TinyDynamics)
target_link_libraries(my_app PRIVATE tinydynamics)
```

```cpp
#include "td/physics/Damping.h"
#include "td/actuators/PanTiltSim.h"
#include "td/physics/Particle.h"
#include "td/physics/RotationalBody.h"

// Point mass under gravity
Particle ball(2.0f);                       // 2 kg at the origin
for (int i = 0; i < 100; ++i) {
    ball.applyForce(Vec2(0.0f, -9.81f) * ball.mass);
    ball.integrate(0.01f);                 // integrate() clears forces
}

// Spinning body slowed by damping
RotationalBody wheel(0.5f, 0.0f, 10.0f);   // inertia, angle, angular velocity
AngularDamping drag(0.2f);
for (int i = 0; i < 100; ++i) {
    drag.apply(wheel);                     // apply torques before integrate()
    wheel.integrate(0.01f);
}

// Pan/tilt servo unit
PanTiltSim sim;
sim.setPanTarget(1.0f);                    // clamped to [0, π]
for (int i = 0; i < 100; ++i) sim.update(0.01f);
float pan = sim.panAngle();
```

Invalid inputs fail with `assert` in debug builds: non-positive mass, inertia or `dt`, a negative damping coefficient, or division by a near-zero scalar.

---

## Visualizer

![Physics playground, default preset after 300 frames](docs/images/viz-playground.png)

`td_viz` is a desktop app (raylib + Dear ImGui/ImPlot) with a **physics playground** that runs the library live while you change mass, stiffness, damping and the time step `dt`. It holds no physics of its own: it calls `RotationalBody`, `AngularDamping` and `Particle`.

* **A. Damped rotational spring** (`RotationalBody` + `AngularDamping`, τ = −k·θ). It shows E, drift, ω_n = √(k/I), the period, and the stability limit dt_crit = 4/(b + √(b² + 4a)) with a = k/I and b = c/I (0.3162 s at the defaults, 0.2702 s at c = 1). Past dt_crit the spring diverges: a red warning appears first, then a **DIVERGED** banner.
* **B. Projectile** (`Particle` under gravity) against the exact parabola, with the error plotted and the landing x compared with the exact range in mm. Mass, speed and angle apply on **R**; mass doesn't change the trajectory.
* **Explicit-Euler ghost** (faded orange): the same spring stepped with plain explicit Euler. Its energy climbs while the library's stays bounded, which is why the library uses semi-implicit Euler. It is labeled reference code, not library code.

The visualizer is **opt-in**. The default build, `ctest` and `pip install .` never download or compile raylib or ImGui.

### Build and run

PowerShell, from the repo root. It needs Visual Studio with the C++ workload, CMake, and internet access on the first configure (about 1-3 minutes; it downloads raylib, Dear ImGui, ImPlot and rlImGui). It uses its own build directory and Debug, so library asserts stay on.

```powershell
cmake -S . -B build-viz -DTD_BUILD_VIZ=ON -DTD_BUILD_TESTS=OFF
cmake --build build-viz --config Debug --target td_viz
.\build-viz\viz\Debug\td_viz.exe
```

It needs a GPU/driver with OpenGL 3.3; don't run it over Remote Desktop.

### Command-line flags

| Flag | Effect |
|---|---|
| `--preset default\|unstable\|damped` | Starting parameters. `unstable` is dt = 0.35 s at 4× speed; `damped` is c = 1. |
| `--frames N` | Quit after N frames, stepping a fixed 1/60 s each (deterministic, not wall time). |
| `--screenshot PATH` | Write the last frame as a PNG. Requires `--frames`. |
| `--size WxH` | Initial window size, at least 960x600 (default 1280x800). |

Unknown flags print usage and exit with code 2. A `--screenshot` run exits with code 1 if the PNG wasn't written: the window couldn't open (no OpenGL 3.3), it was closed before the last frame, or the path isn't writable.

### Smoke check (no clicking)

```powershell
$exe = ".\build-viz\viz\Debug\td_viz.exe"
& $exe --preset default  --frames 300 --screenshot "$env:TEMP\viz-default.png"
& $exe --preset unstable --frames 120 --screenshot "$env:TEMP\viz-unstable.png"
& $exe --preset damped   --frames 600 --screenshot "$env:TEMP\viz-damped.png"
```

Each run opens briefly, closes itself and exits with code 0 (`$LASTEXITCODE`). Open the PNGs:

* `viz-default.png`: arm mid-swing; the library energy line is nearly flat and the ghost's climbs.
* `viz-unstable.png`: red **DIVERGED at t = 3.500 s** banner on the spring; the projectile has already landed.
* `viz-damped.png`: arm at rest, theta near 0; the energy curve has decayed to about 0.

### Controls

Sliders: inertia I, stiffness k and damping c apply live; θ₀, mass, speed and angle apply on reset (marked `*` with "pending: press R"); dt and sim speed apply live. Ctrl+click a slider to type a value. Out-of-range or non-numeric values are clamped or ignored, so nothing aborts.

| Key | Action |
|---|---|
| **Space** | Pause / resume |
| **→** or **S** | Single step, one dt (while paused) |
| **R** | Reset (applies pending parameters) |
| **G** | Show / hide the ghost |
| **Esc** | Quit |

Keys are ignored while an ImGui field has keyboard focus. A "slower than real time" badge appears if a frame would need more than 5000 steps (for example dt = 1e-4 at 4×); the window stays responsive.

### Hands-on checklist (about 5 minutes)

Run `.\build-viz\viz\Debug\td_viz.exe`, then:

| # | Do | Expect |
|---|---|---|
| 1 | Watch for 10 s | Arm swings; library E stays within ±5%; ghost E rises; readouts ω_n ≈ 6.32, dt_crit ≈ 0.3162 |
| 2 | Press **G** twice | Ghost arm and energy line hide, then return |
| 3 | *Predict first:* what happens at dt = 0.30? Then set it | Stable but jagged (0.30 < 0.3162) |
| 4 | *Predict first:* what happens at dt = 0.35? Drag to it | Red warning immediately, then DIVERGED; the projectile keeps running |
| 5 | Set dt = 0.01, press **R** | Clean restart from t = 0 |
| 6 | Set damping c = 1 | Arm settles; E decays smoothly; dt_crit drops to 0.2702 s |
| 7 | dt = 0.1, **R**; then dt = 0.001, **R** | Gap to the dashed parabola and the landing error in mm shrink roughly in proportion to dt (first order) |
| 8 | Change mass, **R** | Trajectory is identical (mass cancels) |
| 9 | **Space**, then **→** three times | Sim time `t` rises by exactly 3·dt |
| 10 | Ctrl+click a slider, type digits including R and Space | Text goes into the field; no reset or pause |
| 11 | dt = 1e-4, speed 4× | Stays responsive; the badge may appear |
| 12 | Shrink the window to its minimum | Canvas and panels stay usable |
| 13 | **Esc** | Window closes |

### Troubleshooting

| Symptom | Fix |
|---|---|
| Configure fails while downloading | Check internet/proxy and rerun the same command; downloads resume |
| `td_viz.exe` not found | The Visual Studio generator puts it under the config folder: `build-viz\viz\Debug\` |
| Window opens black or closes at once | Needs OpenGL 3.3: update GPU drivers; avoid Remote Desktop |
| Numbers look wrong | Run `py -3 .claude/skills/verify/scripts/verify.py --release`; `playground_model` checks the model without a window |

---

## C++ Tests

```bash
cmake -S . -B build
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

* Tests use a `CHECK` macro (`tests/TestCheck.h`) instead of `assert`, so they also run in Release builds (`--config Release` / `-C Release`).
* To run one test directly: `build/Debug/test_pan_tilt_sim` (on Windows, `build\Debug\test_pan_tilt_sim.exe`).
* **To add a test:** create `tests/test_<name>.cpp`, then add `<name>` to `TD_TESTS` in `CMakeLists.txt`.

---

## Python Bindings

`PanTiltSim` and `ServoActuator` are exposed as the `tinydynamics` package. You need **Python 3.9+** and a C++ compiler.

```bash
pip install .            # library only
pip install ".[test]"    # plus pytest
```

```python
import tinydynamics as td

sim = td.PanTiltSim()

sim.set_pan_target(1.0)       # clamped to each servo's travel limits
sim.set_tilt_target(0.5)
sim.update(0.01)              # advance 10 ms

sim.pan_angle(), sim.tilt_angle()
sim.pan_velocity(), sim.tilt_velocity()

# Configuration is writable; simulation state is read-only.
sim.pan.max_angular_velocity = 5.0
sim.pan.angular_deadband = 0.02
```

Run the Python tests:

```bash
python -m pytest
```

**To bind a new type:** add `python/src/bind_<type>.cpp`, declare its function in `python/src/bindings.h`, call it from `module.cpp`, add the file to `python/CMakeLists.txt`, and export the name from `python/tinydynamics/__init__.py`.
