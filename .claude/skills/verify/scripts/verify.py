"""Build and test TinyDynamics; print a short pass/fail summary.

Usage (from anywhere):
    py -3 .claude/skills/verify/scripts/verify.py [--release] [--python]

Stages:
    Debug     configure (if needed) + build + ctest, Debug config. Always runs.
    Release   same in Release (asserts compiled out; tests use CHECK so they still check).
    Python    reinstall the wheel into .venv only if C++/binding sources are newer than
              the installed extension, then run pytest.

Output is capped at ~20 lines so it can be pasted into an agent's context. Exit code
is 0 when every requested stage passed, 1 otherwise.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
BUILD = ROOT / "build"
VS_CMAKE = Path(
    r"C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE"
    r"\CommonExtensions\Microsoft\CMake\CMake\bin"
)
MAX_EXCERPT = 8


def find_tool(name: str) -> str | None:
    found = shutil.which(name)
    if found:
        return found
    candidate = VS_CMAKE / f"{name}.exe"
    return str(candidate) if candidate.exists() else None


def run(cmd: list[str], timeout: int = 900) -> tuple[int, str]:
    try:
        proc = subprocess.run(
            cmd, cwd=ROOT, capture_output=True, text=True, errors="replace", timeout=timeout
        )
    except subprocess.TimeoutExpired:
        return 124, f"timed out after {timeout}s: {' '.join(cmd)}"
    return proc.returncode, proc.stdout + proc.stderr


def excerpt(output: str, keys: tuple[str, ...]) -> list[str]:
    lines = [l.rstrip() for l in output.splitlines() if l.strip()]
    hits = [l for l in lines if any(k in l.lower() for k in keys)]
    chosen = hits or lines[-MAX_EXCERPT:]
    # De-duplicate while keeping order (MSBuild repeats errors in its summary).
    seen, out = set(), []
    for l in chosen:
        if l not in seen:
            seen.add(l)
            out.append("    " + l.strip()[:160])
    return out[:MAX_EXCERPT]


def cxx_stage(config: str, cmake: str, ctest: str) -> tuple[bool, list[str]]:
    if not (BUILD / "CMakeCache.txt").exists():
        code, out = run([cmake, "-S", ".", "-B", "build"])
        if code:
            return False, [f"FAIL {config}: configure"] + excerpt(out, ("error",))

    code, out = run([cmake, "--build", "build", "--config", config])
    if code:
        return False, [f"FAIL {config}: build"] + excerpt(out, ("error", "fatal"))

    code, out = run([ctest, "--test-dir", "build", "-C", config, "--output-on-failure"])
    summary = next((l.strip() for l in out.splitlines() if "tests passed" in l), "")
    if code:
        return False, [f"FAIL {config}: tests  ({summary})"] + excerpt(
            out, ("check failed", " at ", "failed", "***")
        )
    return True, [f"PASS {config}: {summary}"]


def newest_source_mtime() -> float:
    paths = [ROOT / "CMakeLists.txt", ROOT / "pyproject.toml", ROOT / "python" / "CMakeLists.txt"]
    for d in ("include", "python/src", "python/tinydynamics"):
        paths += [p for p in (ROOT / d).rglob("*") if p.is_file()]
    return max(p.stat().st_mtime for p in paths if p.exists())


def python_stage() -> tuple[bool, list[str]]:
    py = ROOT / ".venv" / "Scripts" / "python.exe"
    if not py.exists():
        py = ROOT / ".venv" / "bin" / "python"
    if not py.exists():
        return True, ["SKIP Python: no .venv here (e.g. inside a worktree)"]

    notes = []
    code, out = run([str(py), "-c", "import tinydynamics._core as c; print(c.__file__)"])
    installed = Path(out.strip().splitlines()[-1]) if code == 0 and out.strip() else None
    stale = installed is None or installed.stat().st_mtime < newest_source_mtime()
    if stale:
        code, out = run([str(py), "-m", "pip", "install", ".", "-q"], timeout=1800)
        if code:
            return False, ["FAIL Python: pip install ."] + excerpt(out, ("error",))
        notes.append("     (rebuilt stale extension)")

    code, out = run([str(py), "-m", "pytest", "-q", "-p", "no:cacheprovider"])
    last = next((l.strip() for l in reversed(out.splitlines()) if l.strip()), "")
    if code:
        return False, [f"FAIL Python: {last}"] + excerpt(out, ("error", "failed", "assert"))
    return True, [f"PASS Python: {last}"] + notes


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--release", action="store_true", help="also build and test Release")
    ap.add_argument("--python", action="store_true", help="also check the Python bindings")
    args = ap.parse_args()

    cmake, ctest = find_tool("cmake"), find_tool("ctest")
    if not cmake or not ctest:
        print("FAIL setup: cmake/ctest not found on PATH or in the VS 18 install")
        return 1

    ok, report = True, []
    configs = ["Debug"] + (["Release"] if args.release else [])
    for config in configs:
        passed, lines = cxx_stage(config, cmake, ctest)
        ok &= passed
        report += lines
        if not passed:
            break  # Release failing after Debug fails adds nothing.
    if args.python and ok:
        passed, lines = python_stage()
        ok &= passed
        report += lines

    print("\n".join(report[:19]))
    print("VERIFY: " + ("OK" if ok else "FAILED"))
    return 0 if ok else 1


if __name__ == "__main__":
    os.environ.setdefault("PYTHONIOENCODING", "utf-8")
    sys.exit(main())
