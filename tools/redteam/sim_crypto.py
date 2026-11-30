# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/sim_crypto.py
#
# Crypto attack simulation. Drives the real C crypto/LEP entry points with
# fixed, bounded, attacker-shaped cases and checks the returned result token.
#
# No key material lives here: the optional C harness builds each authenticated
# envelope internally from its labelled TEST-ONLY KAT key. Python only sends an
# ASCII case name; a PASS requires the real C API token to equal the expected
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

# Allow `python tools/redteam/sim_crypto.py ...` as well as `python -m ...`.
if not __package__:
    sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
    __package__ = "redteam"

from .report import AttackCase, FAIL, PASS, Result, SKIP, summary
from .runner import run_cmd
from .sim_lep import RESULT_TOKEN, find_harness
from .ui import UI, base_parser

# Mode implemented by the C harness's KAT path. The plain `crypto` mode still
# accepts a binary LEP envelope; this mode generates the envelope in C so no
# key material has to cross into Python.
MODE = "crypto-kat"

_EXPECTED = {
    "verify-only": "OK",
    "tag-flip": "EAUTH",
    "wrong-key-id": "EAUTH",
    "nonce-reuse": "EAUTH",
    "rng-period-2": "EAUTH",
    "legacy-hmac": "OK",
    "legacy-hmac-tampered": "EAUTH",
    "plaintext": "EAUTH",
}


def classify_crypto(case: str) -> AttackCase:
    """Return the host-model attack case and the token the C API must return."""
    try:
        expected = _EXPECTED[case]
    except KeyError:
        raise ValueError(f"unknown crypto case: {case}") from None
    return AttackCase(case, expected, True)


@dataclass(frozen=True)
class _Scenario:
    name: str
    data: bytes
    expected: str
    mode: str = MODE


def _scenarios() -> tuple[_Scenario, ...]:
    # Expectations are stated independently of classify_crypto() so the host
    # model and the scenario matrix cannot drift together unnoticed.
    cases = (
        ("verify-only", "OK"),
        ("tag-flip", "EAUTH"),
        ("wrong-key-id", "EAUTH"),
        ("nonce-reuse", "EAUTH"),
        ("rng-period-2", "EAUTH"),
        ("legacy-hmac", "OK"),
        ("legacy-hmac-tampered", "EAUTH"),
        ("plaintext", "EAUTH"),
    )
    return tuple(_Scenario(name, name.encode("ascii"), expected) for name, expected in cases)


def run(ui: UI, harness: str | None, timeout_s: float) -> list[Result]:
    """Run every crypto attack case against the real harness; SKIP if absent."""
    path = find_harness(harness)
    results: list[Result] = []
    with tempfile.TemporaryDirectory(prefix="latch-redteam-crypto-") as directory:
        for index, scenario in enumerate(_scenarios()):
            started = time.monotonic()
            classified = classify_crypto(scenario.name)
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
    args = base_parser("Simulate crypto attacks against the real C API").parse_args(argv)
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
