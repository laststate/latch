# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/sim_replay.py
#
# Replay-window attack simulation. Drives the real C replay acceptor with
# bounded ASCII sequence lists and checks the returned result token.
#
# No keys, captured memory or device access are involved. In-window reordering
# is accepted by design; the out-of-order case is a stale sequence outside the
# 64-slot window. A PASS requires the real C API token to equal the expected
# token, not merely that the process survived.
#
# Heap-free, bounded, deterministic.

from __future__ import annotations

import json
import os
import pathlib
import sys
import tempfile
import time
from dataclasses import dataclass

# Allow `python tools/redteam/sim_replay.py ...` as well as `python -m ...`.
if not __package__:
    sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
    __package__ = "redteam"

from .report import AttackCase, FAIL, PASS, Result, SKIP, summary
from .runner import run_cmd
from .sim_lep import RESULT_TOKEN, find_harness
from .ui import UI, base_parser

MODE = "replay"

_EXPECTED = {
    "fresh": "OK",
    "duplicate": "EAUTH",
    "out-of-order": "EAUTH",
    "wraparound": "OK",
    "window-boundary-63": "OK",
    "window-boundary-64": "EAUTH",
    "in-window-reorder": "OK",
}


def classify_replay(case: str) -> AttackCase:
    """Return the host-model attack case and the token the C API must return."""
    try:
        expected = _EXPECTED[case]
    except KeyError:
        raise ValueError(f"unknown replay case: {case}") from None
    return AttackCase(case, expected, True)


@dataclass(frozen=True)
class _Scenario:
    name: str
    data: bytes
    expected: str
    mode: str = MODE


def _scenarios() -> tuple[_Scenario, ...]:
    # Expectations are stated independently of classify_replay() so the host
    # model and the scenario matrix cannot drift together unnoticed.
    # "out-of-order" is stale by 99 (> 64) sequence slots; a single-step
    # reorder is inside the window and is intentionally accepted by the C API.
    return (
        _Scenario("fresh", b"1", "OK"),
        _Scenario("duplicate", b"5 5", "EAUTH"),
        _Scenario("out-of-order", b"100 1", "EAUTH"),
        _Scenario("wraparound", b"4294967295 0 1", "OK"),
        _Scenario("window-boundary-63", b"100 37", "OK"),
        _Scenario("window-boundary-64", b"100 36", "EAUTH"),
        _Scenario("in-window-reorder", b"100 99", "OK"),
    )


def run(ui: UI, harness: str | None, timeout_s: float) -> list[Result]:
    """Run every replay attack case against the real harness; SKIP if absent."""
    path = find_harness(harness)
    results: list[Result] = []
    with tempfile.TemporaryDirectory(prefix="latch-redteam-replay-") as directory:
        for index, scenario in enumerate(_scenarios()):
            started = time.monotonic()
            classified = classify_replay(scenario.name)
            if (classified.name, classified.expected) != (scenario.name, scenario.expected):
                status, detail = FAIL, (f"host model mismatch: classified as {classified.name}/"
                                        f"{classified.expected}, expected {scenario.name}/"
                                        f"{scenario.expected}")
            elif path is None:
                status, detail = SKIP, "harness unavailable; not hardware-tested"
            else:
                input_path = os.path.join(directory, f"{index:02d}-{scenario.name}.txt")
                with open(input_path, "wb") as stream:
                    stream.write(scenario.data)
                command = run_cmd([path, scenario.mode, input_path], timeout_s=timeout_s)
                match = RESULT_TOKEN.search(command.stdout)
                token = match.group(1) if match else None
                if command.timed_out:
                    status, detail = FAIL, f"harness timed out after {timeout_s:g}s"
                elif command.rc != 0:
                    status, detail = FAIL, (f"harness exited {command.rc}: "
                                            f"{command.stderr.strip() or 'no stderr'}")
                elif token is None:
                    status, detail = FAIL, "harness printed no RESULT token"
                elif token != scenario.expected:
                    status, detail = FAIL, f"expected {scenario.expected}, got {token}"
                else:
                    status, detail = PASS, f"harness returned {token} (host model; not hardware-tested)"
            elapsed = int((time.monotonic() - started) * 1000)
            results.append(Result(scenario.name, status, detail, elapsed))
            if not ui.json:
                if status == PASS:
                    ui.ok(f"{scenario.name}: {detail}")
                elif status == FAIL:
                    ui.fail(f"{scenario.name}: {detail}")
                else:
                    ui.skip(f"{scenario.name}", detail)
    return results


def main(argv: list[str] | None = None) -> int:
    args = base_parser("Simulate replay-window attacks against the real C API").parse_args(argv)
    ui = UI(json=args.json, quiet=args.quiet, no_color=args.no_color)
    results = run(ui, args.harness, args.timeout)
    counts = summary(results)
    if args.json:
        print(json.dumps({"results": [item.to_dict() for item in results], "summary": counts},
                         indent=2))
    else:
        ui.finish(results)
    return 1 if counts["fail"] else 0


if __name__ == "__main__":
    sys.exit(main())
