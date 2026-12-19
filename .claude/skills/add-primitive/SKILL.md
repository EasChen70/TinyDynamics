---
name: add-primitive
description: Checklist and templates for adding a new type (math, physics, actuator, or sensor primitive) to TinyDynamics end-to-end — header, C++ test, CMake registration, README row, optional Python binding, and decision record. Use whenever creating a new header under include/td/ or binding an existing type to Python.
---

# add-primitive

Adding a type touches 4–8 places. Do every step in order; tick them off in your reply.

## 1. Header — `include/td/<layer>/<Type>.h`
- Layer: `math/` (pure value types), `physics/` (bodies, forces), `actuators/` (servo models),
  `sensors/` (rays, raycast, lidar).
- `#pragma once`, include only what you use, with paths like `"td/math/Vec2.h"`.
- Top-of-file comment in the style of `include/td/sensors/Ray.h`: what it is, **the invariant**, and
  *why* this design over the obvious alternative. Units in brackets: `[rad]`, `[s]`, `[m]`.
- If an invariant matters, enforce it in the type (private fields + getters, constructor check)
  rather than documenting "please don't" (see the Ray entry in DECISIONS.md).

## 2. C++ test — `tests/test_<snake_name>.cpp`
- Copy `templates/test_template.cpp`. Use `CHECK` from `tests/TestCheck.h`, never `assert`.
- One `void testX()` per behavior; `main()` prints `"  X... "` then `"PASS"` for each.
- Cover: the normal case, the invariant, a degenerate input (zero, empty, boundary), and units.
  For numerical code, also see the `physics-checks` Skill.

## 3. Register — `CMakeLists.txt`
- Add `<snake_name>` to the `TD_TESTS` list. Nothing else is needed.

## 4. README — the "What's Inside" table
- One row: header path, type name, one-line purpose.

## 5. Python binding (only if LookAt or a Python user needs it)
- `python/src/bind_<snake_name>.cpp` from `templates/bind_template.cpp`.
- Declare `void bind_<snake_name>(pybind11::module_& m);` in `python/src/bindings.h`.
- Call it in `python/src/module.cpp`.
- Export the name in `python/tinydynamics/__init__.py` (import + `__all__`).
- Test in `python/tests/test_<snake_name>.py`.
- Configuration fields `def_readwrite`; state `def_readonly` so Python can't bypass invariants.
- Remember: the module is Release, so asserts are gone — validate in the constructor or document it.

## 6. Decision record
- If the type introduces an invariant or rejects an obvious alternative, use the `decision-record` Skill.

## 7. Verify
- `py -3 .claude/skills/verify/scripts/verify.py --release` (add `--python` if you did step 5).
