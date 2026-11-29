# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/sim_faults.py
#
# Host-model fault-frame simulation. Drives the existing host CTest binaries
# for Cortex-M, RV64, Xtensa and Linux signal fault capture, then reports one
# bounded Result per architecture. These are host models only: no flashing,
# reset, fault injection, serial capture or device access is performed, and
# every report states not hardware-tested.
#
# Heap-free, bounded, deterministic.

from __future__ import annotations

import datetime as dt
import json
import pathlib
import re
import sys
import time
from dataclasses import dataclass

# Allow `python tools/redteam/sim_faults.py ...` as well as `python -m ...`.
if not __package__:
    sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
    __package__ = "redteam"

from .report import FAIL, PASS, Result, SKIP, summary
from .runner import MISSING_RC, run_cmd
from .ui import UI, base_parser

CTEST_REGEX = "cortex-m|riscv64|xtensa|linux-signal"
DISCLAIMER = "not hardware-tested -- host models only"

_ROOT = pathlib.Path(__file__).resolve().parents[2]
_TEST_LINE = re.compile(r"Test\s+#\d+:\s+(\S+)")
_DURATION = re.compile(r"(\d+\.\d+)\s+sec")


@dataclass(frozen=True)
class _Scenario:
    """A reported architecture case and the exact CTest test that backs it."""

    name: str
    test_name: str


# RV64 is reported as "rv64", not a generic "riscv".
_SCENARIOS = (
    _Scenario("cortex-m", "latch-cortex-m-fault-tests"),
    _Scenario("rv64", "latch-riscv64-fault-tests"),
    _Scenario("xtensa", "latch-xtensa-fault-tests"),
    _Scenario("linux-signal", "latch-linux-signal-tests"),
)


def _resolve_build_dir(build_dir) -> pathlib.Path | None:
    """Resolve a build directory relative to the repository root."""
    path = pathlib.Path(str(build_dir))
    if not path.is_absolute():
        path = _ROOT / path
    return path if path.is_dir() else None


def _configuration(path: pathlib.Path) -> str | None:
    """Return the first configured build type for multi-config generators."""
    cache = path / "CMakeCache.txt"
    if not cache.is_file():
        return None
    try:
        text = cache.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return None
    for line in text.splitlines():
        if line.startswith("CMAKE_CONFIGURATION_TYPES:"):
            _, _, value = line.partition("=")
            configs = [item.strip() for item in value.split(";") if item.strip()]
            return configs[0] if configs else None
    return None


def _ctest_argv(path: pathlib.Path, config: str | None) -> list[str]:
    argv = ["ctest", "--test-dir", str(path)]
    if config:
        argv += ["-C", config]
    argv += ["-R", CTEST_REGEX, "--output-on-failure"]
    return argv


def _parse_ctest(text: str) -> dict[str, tuple[str, str]]:
    """Map each reported CTest name to (PASS/FAIL, human-readable status)."""
    found: dict[str, tuple[str, str]] = {}
    for line in text.splitlines():
        match = _TEST_LINE.search(line)
        if not match:
            continue
        tail = re.sub(r"^[\.\*]+", "", line[match.end():].strip()).strip()
        state = PASS if "Passed" in line else FAIL
        found[match.group(1)] = (state, tail or "ctest reported no status")
    return found


def _elapsed_ms(detail: str) -> int:
    match = _DURATION.search(detail)
    return int(float(match.group(1)) * 1000) if match else 0


def _skipped(ui: UI, results: list[Result], reason: str) -> list[Result]:
    """Record one SKIP per scenario when the host models cannot be run."""
    for scenario in _SCENARIOS:
        results.append(Result(scenario.name, SKIP, reason, 0))
        if not ui.json:
            ui.skip(scenario.name, reason)
    return results


def run(ui: UI, build_dir, timeout_s: float) -> list[Result]:
    """Run the host fault-frame CTest models; SKIP when they are unavailable."""
    results: list[Result] = []
    path = _resolve_build_dir(build_dir)
    if path is None:
        return _skipped(ui, results, f"build directory not found: {build_dir}; not hardware-tested")

    command = run_cmd(_ctest_argv(path, _configuration(path)), timeout_s=timeout_s)
    if command.rc == MISSING_RC:
        reason = f"ctest unavailable: {command.stderr.strip() or 'executable not found'}"
        return _skipped(ui, results, f"{reason}; not hardware-tested")
    if command.timed_out:
        reason = f"ctest timed out after {timeout_s:g}s"
        for scenario in _SCENARIOS:
            results.append(Result(scenario.name, FAIL, f"{reason}; not hardware-tested", 0))
            if not ui.json:
                ui.fail(f"{scenario.name}: {reason}")
        return results

    found = _parse_ctest(command.stdout + "\n" + command.stderr)
    for scenario in _SCENARIOS:
        entry = found.get(scenario.test_name)
        if entry is None:
            status, detail = FAIL, f"ctest did not report {scenario.test_name}; not hardware-tested"
        else:
            state, tail = entry
            status = state
            detail = (f"ctest {scenario.test_name}: {tail} (host model; not hardware-tested)"
                      if state == PASS
                      else f"ctest {scenario.test_name}: {tail}; not hardware-tested")
        elapsed = _elapsed_ms(entry[1]) if entry else 0
        results.append(Result(scenario.name, status, detail, elapsed))
        if not ui.json:
            if status == PASS:
                ui.ok(f"{scenario.name}: {detail}")
            elif status == FAIL:
                ui.fail(f"{scenario.name}: {detail}")
            else:
                ui.skip(scenario.name, detail)
    return results


def render_fault_report(results: list[Result]) -> str:
    """Render a Markdown report that always states not hardware-tested."""
    counts = summary(results)
    lines = [
        "# Host-model fault-frame simulation report",
        "",
        f"> **{DISCLAIMER}** -- fault frames were captured by host CTest models only.",
        "> No flashing, reset, hardware fault injection, serial capture or device access was performed.",
        "",
        f"Generated: {dt.datetime.now(dt.timezone.utc).isoformat()}",
        "",
        "| Case | Status | Detail |",
        "| --- | --- | --- |",
    ]
    for result in results:
        detail = str(result.detail).replace("|", "\\|").replace("\n", " ")
        lines.append(f"| {result.name} | {result.status} | {detail} |")
    lines += [
        "",
        "## Summary",
        "",
        f"- pass: {counts['pass']}",
        f"- fail: {counts['fail']}",
        f"- skip: {counts['skip']}",
        "",
    ]
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = base_parser("Simulate architecture fault frames via host CTest models")
    parser.add_argument("--build", default="build/redteam", help="CTest build directory")
    args = parser.parse_args(argv)
    ui = UI(json=args.json, quiet=args.quiet, no_color=args.no_color)
    results = run(ui, args.build, args.timeout)
    counts = summary(results)
    if args.json:
        print(json.dumps({
            "results": [item.to_dict() for item in results],
            "summary": counts,
            "disclaimer": DISCLAIMER,
            "not_hardware_tested": True,
        }, indent=2))
    else:
        ui.finish(results)
        print()
        print(render_fault_report(results))
    return 1 if counts["fail"] else 0


if __name__ == "__main__":
    sys.exit(main())
