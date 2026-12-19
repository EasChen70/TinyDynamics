"""PreToolUse hook: block `git commit` when the C++ tests fail.

Runs on every Bash/PowerShell tool call but returns immediately unless the command
is a git commit. Then it runs the verify Skill (Debug only, to stay fast). Exit code 2
blocks the tool call and feeds the summary on stderr back to Claude.
"""

import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VERIFY = ROOT / ".claude" / "skills" / "verify" / "scripts" / "verify.py"
# Matches `git commit`, `git -C dir commit`, `git -c k=v commit`; not `git commit-tree`.
GIT_COMMIT = re.compile(r"\bgit(?:\s+-[cC]\s+\S+)*\s+commit(?![-\w])")


def main() -> int:
    try:
        payload = json.load(sys.stdin)
    except ValueError:
        return 0
    command = (payload.get("tool_input") or {}).get("command") or ""
    if not GIT_COMMIT.search(command):
        return 0

    proc = subprocess.run(
        [sys.executable, str(VERIFY)], cwd=ROOT, capture_output=True, text=True, errors="replace"
    )
    if proc.returncode == 0:
        return 0
    print(
        "Commit blocked by .claude/hooks/precommit_verify.py: tests are failing.\n"
        + proc.stdout
        + "Fix the failures (or ask the user) before committing.",
        file=sys.stderr,
    )
    return 2


if __name__ == "__main__":
    sys.exit(main())
