---
name: verify
description: Build and test TinyDynamics (C++ via CMake/CTest, optionally Release and the Python bindings) and get a short PASS/FAIL summary. Use after editing anything under include/, src/, tests/, python/, or CMakeLists.txt, before claiming a change works, and before committing.
---

# verify

Run the script; don't re-derive build commands.

```
py -3 .claude/skills/verify/scripts/verify.py            # Debug build + ctest (fast default)
py -3 .claude/skills/verify/scripts/verify.py --release  # also Release (asserts off, CHECK still on)
py -3 .claude/skills/verify/scripts/verify.py --python   # also rebuild wheel if stale + pytest
```

Paths are relative to the repo root; the script finds the root itself, so it also works in a worktree.

## When to use which flag
- Touched only C++ headers/tests: default.
- Touched anything with an `assert`, or numerical code: add `--release` (Python always runs Release).
- Touched `python/`, or a header that is bound to Python: add `--python`.
- Before a commit that changes behavior: `--release --python`.

## Reading the output
- One `PASS`/`FAIL` line per stage, then `VERIFY: OK|FAILED`. Exit code 0 = all passed.
- On failure the script prints up to 8 relevant lines (compiler errors or `CHECK failed: ... at file:line`).
  Open that file:line next; don't rerun the build to see more unless the excerpt is insufficient.
- `(rebuilt stale extension)` means the installed Python module was older than the sources and was reinstalled.
- `SKIP Python` inside a worktree is expected (no `.venv` there).
