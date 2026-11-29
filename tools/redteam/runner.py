# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/runner.py
#
# Bounded subprocess runner: captured text output, explicit timeout and
# no exception escaping to callers.
#
# Heap-free, bounded, deterministic.

from __future__ import annotations

import subprocess
from dataclasses import dataclass

TIMEOUT_RC = 124
MISSING_RC = 127


@dataclass
class CommandResult:
    """Captured result of one bounded command invocation."""

    rc: int
    stdout: str
    stderr: str
    timed_out: bool


def _as_text(value) -> str:
    if value is None:
        return ""
    if isinstance(value, bytes):
        return value.decode("utf-8", "replace")
    return str(value)


def run_cmd(argv, *, cwd=None, timeout_s: float = 30, env=None) -> CommandResult:
    """Run argv with captured text output; timeouts become CommandResult values."""
    try:
        completed = subprocess.run(
            list(argv),
            cwd=cwd,
            timeout=timeout_s,
            env=env,
            capture_output=True,
            text=True,
        )
        return CommandResult(completed.returncode, completed.stdout, completed.stderr, False)
    except subprocess.TimeoutExpired as exc:
        return CommandResult(TIMEOUT_RC, _as_text(exc.stdout), _as_text(exc.stderr), True)
    except OSError as exc:
        return CommandResult(MISSING_RC, "", str(exc), False)
