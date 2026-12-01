# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/sim_transport.py
#
# Transport and re-entrancy attack simulation. Drives the real stream framing,
# LSAK, fragment-reassembly and re-entrant-send entry points with fixed, bounded
# cases and checks the returned result token.
#
# No keys, captured memory, network or device access are involved. Python builds
# only attacker-shaped framing bytes and sends ASCII case names for the KAT
# cases; the optional C harness builds those frames and fragments internally.
# A PASS requires the real C API token to equal the expected token, not merely
# that the process survived.
#
# Heap-free, bounded, deterministic.

from __future__ import annotations

import json
import os
import pathlib
import struct
import sys
import tempfile
import time
import zlib
from dataclasses import dataclass

# Allow `python tools/redteam/sim_transport.py ...` as well as `python -m ...`.
if not __package__:
    sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
    __package__ = "redteam"

from .report import AttackCase, FAIL, PASS, Result, SKIP, summary
from .runner import run_cmd
from .sim_lep import RESULT_TOKEN, build_envelope, find_harness
from .ui import UI, base_parser

STREAM_MAGIC = b"LS"
STREAM_VERSION = 1
LSAK_MAGIC = b"LSAK"
LSAK_VERSION = 1
FRAME_MODE = "transport"
MODE = "transport-kat"

# Expectations are stated independently of classify_transport() so the host
# model and the scenario matrix cannot drift together unnoticed. They are the
# exact ls_result_t tokens returned by the real C entry points: the framing
# cases go through `transport`, the reassembly/re-entrancy cases through the
# additive `transport-kat` mode.
_EXPECTED = {
    "raw-deframe": "ECORRUPT",
    "cobs-deframe": "ECORRUPT",
    "latch-stream-deframe": "OK",
    "truncated-frame": "ECORRUPT",
    "oversized-length": "ENOSPACE",
    "lsak-valid": "OK",
    "lsak-tampered": "ECORRUPT",
    "lsak-forged-id": "OK",
    "duplicate-fragment": "OK",
    "conflicting-fragment": "ECORRUPT",
    "reentrant-send": "EBUSY",
}


def classify_transport(case: str) -> AttackCase:
    """Return the host-model attack case and the token the C API must return."""
    try:
        expected = _EXPECTED[case]
    except KeyError:
        raise ValueError(f"unknown transport case: {case}") from None
    return AttackCase(case, expected, True)


def _u32(value: int) -> bytes:
    return struct.pack("<I", value)


def _crc32(data: bytes) -> int:
    return zlib.crc32(data) & 0xFFFFFFFF


def build_frame(envelope: bytes) -> bytes:
    """Wrap a LEP envelope in one complete Latch Stream frame."""
    header = STREAM_MAGIC + bytes((STREAM_VERSION, 0)) + _u32(len(envelope))
    return header + envelope + _u32(_crc32(envelope))


def cobs_encode(data: bytes) -> bytes:
    """Encode data with the COBS convention used by serial ports (trailing 0)."""
    output = bytearray([0])  # placeholder for the first code byte
    code = 0
    code_index = 0
    for byte in data:
        if byte == 0:
            output[code_index] = code + 1
            code_index = len(output)
            output.append(0)
            code = 0
        else:
            output.append(byte)
            code += 1
            if code == 254:
                output[code_index] = code + 1
                code_index = len(output)
                output.append(0)
                code = 0
    output[code_index] = code + 1
    return bytes(output) + b"\x00"


@dataclass(frozen=True)
class _Scenario:
    name: str
    data: bytes
    expected: str
    mode: str


def _scenarios() -> tuple[_Scenario, ...]:
    # Expectations are written out here rather than read from _EXPECTED so a
    # drift between the classifier and the scenario matrix becomes a FAIL.
    envelope = build_envelope(struct.pack("<HH", 3, 4) + b"\x01\x02\x03\x04")
    frame = build_frame(envelope)
    lsak = LSAK_MAGIC + bytes((LSAK_VERSION, 1, 0, 0)) + _u32(7)
    return (
        _Scenario("raw-deframe", b"\x00" * 16, "ECORRUPT", FRAME_MODE),
        _Scenario("cobs-deframe", cobs_encode(frame), "ECORRUPT", FRAME_MODE),
        _Scenario("latch-stream-deframe", frame, "OK", FRAME_MODE),
        _Scenario("truncated-frame", frame[:-1], "ECORRUPT", FRAME_MODE),
        _Scenario("oversized-length", frame[:4] + _u32(0xFFFFFFFF) + frame[8:],
                  "ENOSPACE", FRAME_MODE),
        _Scenario("lsak-valid", lsak, "OK", FRAME_MODE),
        _Scenario("lsak-tampered", b"LXAK" + lsak[4:], "ECORRUPT", FRAME_MODE),
        # LSAK has no MAC: any 12-byte ACK with a valid magic is accepted,
        # including one carrying an attacker-chosen event id.
        _Scenario("lsak-forged-id",
                  LSAK_MAGIC + bytes((LSAK_VERSION, 1, 0, 0)) + _u32(0xDEADBEEF),
                  "OK", FRAME_MODE),
        _Scenario("duplicate-fragment", b"duplicate-fragment", "OK", MODE),
        _Scenario("conflicting-fragment", b"conflicting-fragment", "ECORRUPT", MODE),
        _Scenario("reentrant-send", b"reentrant-send", "EBUSY", MODE),
    )


def run(ui: UI, harness: str | None, timeout_s: float) -> list[Result]:
    """Run every transport attack case against the real harness; SKIP if absent."""
    path = find_harness(harness)
    results: list[Result] = []
    with tempfile.TemporaryDirectory(prefix="latch-redteam-transport-") as directory:
        for index, scenario in enumerate(_scenarios()):
            started = time.monotonic()
            classified = classify_transport(scenario.name)
            if (classified.name, classified.expected) != (scenario.name, scenario.expected):
                status, detail = FAIL, (f"host model mismatch: classified as {classified.name}/"
                                        f"{classified.expected}, expected {scenario.name}/"
                                        f"{scenario.expected}")
            elif path is None:
                status, detail = SKIP, "harness unavailable; not hardware-tested"
            else:
                suffix = "bin" if scenario.mode == FRAME_MODE else "txt"
                input_path = os.path.join(directory, f"{index:02d}-{scenario.name}.{suffix}")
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
    args = base_parser("Simulate stream, LSAK and re-entrancy attacks against the real C API").parse_args(argv)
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
