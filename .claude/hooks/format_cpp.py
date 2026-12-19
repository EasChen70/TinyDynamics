"""PostToolUse hook: run clang-format on a C++ file Claude just edited or wrote.

Reads the hook JSON from stdin. Never blocks: a missing formatter or a formatting
error prints a note and exits 0, so an edit is never rolled back over style.
"""

import json
import shutil
import subprocess
import sys
from pathlib import Path

CPP_SUFFIXES = {".h", ".hpp", ".cpp", ".cc"}
VS_CLANG_FORMAT = Path(
    r"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\Llvm\x64\bin\clang-format.exe"
)


def clean_at_head(exe: str, path: Path) -> bool:
    """Ratchet: format only files that are new or already clang-format clean at HEAD.

    Most existing files predate .clang-format. Reformatting one on its first edit would bury
    the logic change in style noise, so those wait for a deliberate one-time format commit.
    """
    repo = subprocess.run(
        ["git", "-C", str(path.parent), "rev-parse", "--show-toplevel"],
        capture_output=True, text=True,
    )
    if repo.returncode:
        return True  # not in git: nothing to protect
    rel = path.resolve().relative_to(Path(repo.stdout.strip()).resolve()).as_posix()
    head = subprocess.run(
        ["git", "-C", repo.stdout.strip(), "show", f"HEAD:{rel}"], capture_output=True
    )
    if head.returncode:
        return True  # new file: format it
    check = subprocess.run(
        [exe, "--style=file", f"--assume-filename={path}", "--dry-run", "-Werror"],
        input=head.stdout, capture_output=True,
    )
    return check.returncode == 0


def main() -> int:
    try:
        payload = json.load(sys.stdin)
    except ValueError:
        return 0
    file_path = (payload.get("tool_input") or {}).get("file_path")
    if not file_path:
        return 0
    path = Path(file_path)
    if path.suffix.lower() not in CPP_SUFFIXES or not path.exists():
        return 0
    if ".venv" in path.parts or "build" in path.parts:
        return 0

    exe = shutil.which("clang-format") or (str(VS_CLANG_FORMAT) if VS_CLANG_FORMAT.exists() else None)
    if not exe:
        print("format_cpp: clang-format not found; skipped", file=sys.stderr)
        return 0

    if not clean_at_head(exe, path):
        print(f"format_cpp: {path.name} not clang-formatted at HEAD; left as-is", file=sys.stderr)
        return 0

    # --style=file picks up the repo's .clang-format from the file's directory upward.
    proc = subprocess.run([exe, "-i", "--style=file", str(path)], capture_output=True, text=True)
    if proc.returncode:
        print(f"format_cpp: clang-format failed on {path.name}: {proc.stderr.strip()}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
