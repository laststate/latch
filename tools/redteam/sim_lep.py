# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/sim_lep.py
#
# Malformed LEP envelope attack simulation. Builds bounded, host-only
# envelope variants, classifies the expected C API result and drives the
# optional redteam-harness so the expectation is checked against real code.
#
# No keys, captured memory or device access are involved. Encrypted-envelope
# bytes below are structural filler only: the NULL-workspace guard is reached
# before authentication, so no test-only key material is needed here.
#
# Heap-free, bounded, deterministic.

from __future__ import annotations

import json
import os
import pathlib
import re
import struct
import sys
import tempfile
import time
import zlib
from dataclasses import dataclass

# Allow `python tools/redteam/sim_lep.py ...` as well as `python -m ...`.
if not __package__:
    sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
    __package__ = "redteam"

from .report import AttackCase, FAIL, PASS, Result, SKIP, summary
from .runner import run_cmd
from .ui import UI, base_parser

MAGIC = b"LSTP"  # LS_MAGIC 0x5054534c, little endian
HEADER_SIZE = 24
VERSION = 1
FLAG_AUTHENTICATED = 1
FLAG_ENCRYPTED = 2
FLAG_AEAD = 4
FLAG_TRUNCATED = 8  # LS_ENVELOPE_TRUNCATED; common in production captures
KNOWN_FLAGS = FLAG_AUTHENTICATED | FLAG_ENCRYPTED | FLAG_AEAD | FLAG_TRUNCATED
SECURITY_METADATA_SIZE = 28
HMAC_SIZE = 32
AEAD_TAG_SIZE = 16
MAX_ASSIGNED_TLV = 23  # LS_TLV_POWERFAIL_SEAL; higher types are skippable
MAX_EVENT_SIZE = 512  # LS_MAX_EVENT_SIZE default in include/laststate/config.h
RESULT_TOKEN = re.compile(r"^\s*RESULT\s+([A-Z]+)\s*$", re.MULTILINE)

_ROOT = pathlib.Path(__file__).resolve().parents[2]
_DEFAULT_HARNESS = (
    "build/redteam/Debug/redteam-harness.exe",
    "build/redteam/redteam-harness.exe",
    "build/redteam/redteam-harness",
)


def _u32(value: int) -> bytes:
    return struct.pack("<I", value)


def _crc32(data: bytes) -> int:
    return zlib.crc32(data) & 0xFFFFFFFF


def _overhead(flags: int) -> int:
    if flags & FLAG_ENCRYPTED:
        return HEADER_SIZE + SECURITY_METADATA_SIZE + 4 + AEAD_TAG_SIZE
    return HEADER_SIZE + 4 + (HMAC_SIZE if flags & FLAG_AUTHENTICATED else 0)


def _tlv(type_id: int, value: bytes) -> bytes:
    return struct.pack("<HH", type_id, len(value)) + value


def build_envelope(payload: bytes, *, flags: int = 0, magic: bytes = MAGIC,
                   version: int = VERSION, declared_length: int | None = None,
                   type_id: int = 1) -> bytes:
    """Build a structurally bounded LEP v1 envelope with valid CRCs."""
    header = bytearray(HEADER_SIZE)
    header[0:4] = magic
    header[4] = version
    header[5] = type_id
    header[6] = 1
    header[7] = flags
    header[8:12] = _u32(1)
    header[12:16] = _u32(0)
    header[16:20] = _u32(len(payload) if declared_length is None else declared_length)
    header[20:24] = _u32(_crc32(header[:20]))
    metadata = bytes(SECURITY_METADATA_SIZE) if flags & FLAG_ENCRYPTED else b""
    body = metadata + payload
    trailer = bytes(AEAD_TAG_SIZE if flags & FLAG_ENCRYPTED
                    else HMAC_SIZE if flags & FLAG_AUTHENTICATED else 0)
    return bytes(header) + body + _u32(_crc32(body)) + trailer


def encrypted_envelope() -> bytes:
    """Structurally valid encrypted envelope for the NULL-workspace guard case."""
    flags = FLAG_AUTHENTICATED | FLAG_ENCRYPTED | FLAG_AEAD
    return build_envelope(_tlv(3, b"ciphertext-placeholder"), flags=flags)


def classify_lep(data: bytes) -> AttackCase:
    """Classify a malformed LEP envelope as a named case with its expected token.

    Mirrors the C validation order (magic, version, flags, length, CRCs,
    TLV walk) so the host model states which result the real API must return.
    """
    if len(data) < HEADER_SIZE + 4:
        return AttackCase("truncation", "ECORRUPT", True)
    if data[:4] != MAGIC:
        return AttackCase("bad-magic", "ECORRUPT", True)
    if data[4] < VERSION or data[4] > VERSION:
        return AttackCase("bad-version", "ECORRUPT", True)

    flags = data[7]
    encrypted = (flags & FLAG_ENCRYPTED) != 0
    aead = (flags & FLAG_AEAD) != 0
    if (flags & ~KNOWN_FLAGS) != 0 or encrypted != aead or (aead and not (flags & FLAG_AUTHENTICATED)):
        return AttackCase("bad-flags", "ECORRUPT", True)

    overhead = _overhead(flags)
    if len(data) < overhead:
        return AttackCase("truncation", "ECORRUPT", True)
    declared = struct.unpack_from("<I", data, 16)[0]
    available = len(data) - overhead
    if declared > available:
        if declared >= 0x40000000:
            return AttackCase("length-overflow", "ECORRUPT", True)
        return AttackCase("truncation", "ECORRUPT", True)
    if declared < available:
        return AttackCase("length-overflow", "ECORRUPT", True)

    header_crc = struct.unpack_from("<I", data, 20)[0]
    if header_crc != _crc32(data[:20]):
        return AttackCase("bad-header-crc", "ECORRUPT", True)
    crc_offset = HEADER_SIZE + (SECURITY_METADATA_SIZE if encrypted else 0) + declared
    payload_crc = struct.unpack_from("<I", data, crc_offset)[0]
    if payload_crc != _crc32(data[HEADER_SIZE:crc_offset]):
        return AttackCase("bad-payload-crc", "ECORRUPT", True)

    if (flags & FLAG_TRUNCATED) and not encrypted:
        return AttackCase("truncated-flag", "OK", True)
    if encrypted:
        return AttackCase("null-workspace-encrypted", "EINVAL", True)

    offset = HEADER_SIZE
    end = crc_offset
    zero_length = False
    unknown = False
    while offset < end:
        if end - offset < 4:
            return AttackCase("oversized-tlv-length", "ECORRUPT", True)
        type_id, length = struct.unpack_from("<HH", data, offset)
        offset += 4
        if type_id == 0:
            return AttackCase("zero-tlv-type", "ECORRUPT", True)
        if length > end - offset:
            return AttackCase("oversized-tlv-length", "ECORRUPT", True)
        if length == 0:
            zero_length = True
        if type_id > MAX_ASSIGNED_TLV:
            unknown = True
        offset += length
    if unknown:
        return AttackCase("unknown-skippable-tlv", "OK", True)
    if zero_length:
        return AttackCase("zero-length-tlv", "OK", True)
    if len(data) > MAX_EVENT_SIZE:
        return AttackCase("oversized-real-envelope", "OK", True)
    return AttackCase("valid-envelope", "OK", True)


@dataclass(frozen=True)
class _Scenario:
    name: str
    data: bytes
    expected: str
    mode: str = "lep"


def _scenarios() -> tuple[_Scenario, ...]:
    valid_payload = _tlv(3, b"\x01\x02\x03\x04")
    valid = build_envelope(valid_payload)
    crc_offset = HEADER_SIZE + len(valid_payload)
    bad_payload_crc = _u32(struct.unpack_from("<I", valid, crc_offset)[0] ^ 1)
    return (
        _Scenario("truncation", valid[:-6], "ECORRUPT"),
        _Scenario("bad-magic", b"XXXX" + valid[4:], "ECORRUPT"),
        _Scenario("bad-version", valid[:4] + b"\x02" + valid[5:], "ECORRUPT"),
        _Scenario("bad-flags", valid[:7] + b"\x80" + valid[8:], "ECORRUPT"),
        _Scenario("truncated-flag", build_envelope(valid_payload, flags=FLAG_TRUNCATED), "OK"),
        _Scenario("length-overflow", valid[:16] + _u32(0xFFFFFFFF) + valid[20:], "ECORRUPT"),
        _Scenario("bad-header-crc",
                  valid[:20] + _u32(struct.unpack_from("<I", valid, 20)[0] ^ 1) + valid[24:],
                  "ECORRUPT"),
        _Scenario("bad-payload-crc",
                  valid[:crc_offset] + bad_payload_crc + valid[crc_offset + 4:], "ECORRUPT"),
        _Scenario("zero-tlv-type", build_envelope(_tlv(0, b"\x01")), "ECORRUPT"),
        _Scenario("oversized-tlv-length", build_envelope(struct.pack("<HH", 3, 0xFFFF)), "ECORRUPT"),
        _Scenario("zero-length-tlv", build_envelope(_tlv(3, b"")), "OK"),
        _Scenario("unknown-skippable-tlv", build_envelope(_tlv(0x2710, b"future-value")), "OK"),
        _Scenario("oversized-real-envelope",
                  build_envelope(_tlv(3, b"A" * (MAX_EVENT_SIZE + 64))), "OK"),
        _Scenario("null-workspace-encrypted", encrypted_envelope(), "EINVAL", "lep-null"),
        _Scenario("valid-envelope", valid, "OK"),
    )


def _first_file(candidates) -> str | None:
    for candidate in candidates:
        debug = os.path.join(os.path.dirname(candidate), "Debug", os.path.basename(candidate))
        for resolved in (candidate, candidate + ".exe", debug, debug + ".exe"):
            if os.path.isfile(resolved):
                return os.path.abspath(resolved)
    return None


def find_harness(path: str | None = None) -> str | None:
    """Resolve an explicit, environment or default harness path; None if absent."""
    if path:
        return _first_file((path, os.path.join(str(_ROOT), path)))
    configured = os.environ.get("LATCH_REDTEAM_HARNESS")
    if configured:
        return _first_file((configured, os.path.join(str(_ROOT), configured)))
    return _first_file(os.path.join(str(_ROOT), item) for item in _DEFAULT_HARNESS)


def run(ui: UI, harness: str | None, timeout_s: float) -> list[Result]:
    """Run every LEP attack case against the real harness; SKIP if it is absent."""
    path = find_harness(harness)
    results: list[Result] = []
    with tempfile.TemporaryDirectory(prefix="latch-redteam-lep-") as directory:
        for index, scenario in enumerate(_scenarios()):
            started = time.monotonic()
            classified = classify_lep(scenario.data)
            if (classified.name, classified.expected) != (scenario.name, scenario.expected):
                status, detail = FAIL, (f"host model mismatch: classified as {classified.name}/"
                                        f"{classified.expected}, expected {scenario.name}/"
                                        f"{scenario.expected}")
            elif path is None:
                status, detail = SKIP, "harness unavailable; not hardware-tested"
            else:
                input_path = os.path.join(directory, f"{index:02d}-{scenario.name}.bin")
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
    args = base_parser("Simulate malformed LEP envelopes against the real C parser").parse_args(argv)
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
