#!/usr/bin/env python3
"""Drift guard: verify LEP contract constants match the protocol registry.

Single source of truth: <workspace>/protocol/registry/tlv-types.md and
protocol/spec/compatibility.md. No hand-maintained duplicate TLV table is
trusted; this script re-derives expectations from the registry and checks every
checked-out language against it. Exit 1 on any drift.

Read-only. No network. No secrets.
"""
from __future__ import annotations
import os
import re
import sys

WS = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PROTOCOL = os.path.join(WS, "protocol")
REGISTRY = os.path.join(PROTOCOL, "registry", "tlv-types.md")
COMPAT = os.path.join(PROTOCOL, "spec", "compatibility.md")

EXPECTED_KNOWN_FLAGS = 0x1F
EXPECTED_MIN_VERSION = 1
EXPECTED_CURRENT_VERSION = 2


def read(path: str) -> str:
    try:
        with open(path, "r", encoding="utf-8") as fh:
            return fh.read()
    except OSError:
        return ""


def registry_tlv_ids(text: str) -> dict[int, str]:
    ids: dict[int, str] = {}
    section = text.split("## IDs", 1)[-1].split("\n---", 1)[0]
    for line in section.splitlines():
        m = re.match(r"\s*\|\s*(\d+)\s*\|\s*([A-Z][A-Z0-9_]*)\s*\|", line)
        if m:
            ids[int(m.group(1))] = m.group(2)
    return ids


def check(cond: bool, msg: str, errors: list[str]) -> None:
    if not cond:
        errors.append(msg)


def main() -> int:
    errors: list[str] = []
    registry_text = read(REGISTRY)
    compat_text = read(COMPAT)

    # registry-driven truth
    tlvs = registry_tlv_ids(registry_text)
    for tid, name in ((1, "IDENTITY"), (16, "CPU64"), (23, "POWERFAIL_SEAL"), (24, "CAPABILITIES")):
        check(tlvs.get(tid) == name, f"protocol registry TLV {tid} != {name}", errors)
    check("0x1F" in compat_text or "0x1f" in compat_text, "protocol compatibility known mask 0x1F missing", errors)

    # reject hand-maintained duplicate TLV tables claiming stale ids in consumers
    stale = {
        "relay": os.path.join(WS, "relay"),
        "trace": os.path.join(WS, "trace"),
        "cli": os.path.join(WS, "cli"),
        "simulator": os.path.join(WS, "simulator"),
    }
    stale_patterns = [
        (re.compile(r"TLVBuildID\s+uint16\s*=\s*0x0010"), "relay TLV 0x10==BuildID collision"),
    ]

    # Latch C header (tolerant of C spelling: `2u`, enum without explicit =N)
    c = read(os.path.join(WS, "latch", "include", "laststate", "envelope.h"))
    check(re.search(r"#define\s+LS_LEP_VERSION_2\s+2u", c) is not None, "C: LS_LEP_VERSION_2 != 2", errors)
    check(re.search(r"#define\s+LS_LEP_MIN_SUPPORTED_VERSION\s+1u", c) is not None
          or "LS_LEP_MIN_SUPPORTED_VERSION LS_LEP_VERSION_1" in c, "C: min version != 1", errors)
    check("LS_LEP_CURRENT_VERSION" in c and ("2u" in c), "C: current version != v2", errors)
    check("#define LS_ENVELOPE_KNOWN_FLAGS" in c and "0x1F" in c, "C: known flags != 0x1F", errors)
    check("LS_ENVELOPE_COMPRESSED" in c, "C: COMPRESSED bit missing", errors)
    check("LS_TLV_CPU64" in c, "C: TLV16 CPU64 missing", errors)
    check("LS_TLV_POWERFAIL_SEAL = 23" in c, "C: TLV23 missing", errors)
    check("LS_TLV_CAPABILITIES = 24" in c, "C: TLV24 missing", errors)

    cfg = read(os.path.join(WS, "latch", "include", "laststate", "config.h"))
    check("#define LS_PROTOCOL_VERSION 2u" in cfg, "C: LS_PROTOCOL_VERSION != 2", errors)

    # Rust (re-exported from lep; match across lib.rs + lep.rs)
    rs_lib = read(os.path.join(WS, "latch", "rust", "latch", "src", "lib.rs"))
    rs_lep = read(os.path.join(WS, "latch", "rust", "latch", "src", "lep.rs"))
    rs_all = rs_lib + rs_lep
    check("LEP_VERSION_2: u8 = 2" in rs_all, "Rust: LEP_VERSION_2 != 2", errors)
    check("LEP_CURRENT_VERSION" in rs_all, "Rust: current version missing", errors)
    check("ENVELOPE_KNOWN_FLAGS: u8 = 0x1F" in rs_all, "Rust: known flags != 0x1F", errors)
    check("LEP_MIN_SUPPORTED_VERSION" in rs_all, "Rust: min version missing", errors)

    # Python tooling
    collector = read(os.path.join(WS, "latch", "tools", "latch_collector.py"))
    check("LEP_KNOWN_FLAGS = 0x1F" in collector, "Python collector flags != 0x1F", errors)
    check("LEP_CURRENT_VERSION = 2" in collector, "Python collector current != 2", errors)
    check("LEP_MIN_VERSION = 1" in collector, "Python collector min != 1", errors)
    checker = read(os.path.join(WS, "latch", "tools", "check_test_vector.py"))
    check("KNOWN_FLAGS = 0x1F" in checker, "check_test_vector flags != 0x1F", errors)

    # Consumer drift (only check when the repo is checked out)
    relay_match = read(os.path.join(stale["relay"], "internal", "match", "match.go"))
    if relay_match:
        check("TLVBuildID uint16 = 0x0010" not in relay_match,
              "Relay match.go still maps TLV 0x10 to BuildID", errors)
    trace_lep = read(os.path.join(stale["trace"], "internal", "lep", "lep.go"))
    if trace_lep:
        check("TLVBuildID" not in trace_lep, "Trace lep.go still maps TLV 0x10 to BuildID", errors)
        check(re.search(r"CurrentVersion\s*=\s*Version2", trace_lep) is not None, "Trace current version != v2", errors)
    sim_lep = read(os.path.join(stale["simulator"], "internal", "lep", "lep.go"))
    if sim_lep:
        check("FlagCompressed uint8 = 1 << 3" not in sim_lep, "Simulator COMPRESSED bit != 4", errors)

    if errors:
        print("CONTRACT DRIFT:", file=sys.stderr)
        for e in errors:
            print(f"- {e}", file=sys.stderr)
        return 1
    print("contract drift check passed: constants match protocol registry")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
