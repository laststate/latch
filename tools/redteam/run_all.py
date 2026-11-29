# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/run_all.py
#
# Single-command red-team orchestrator. Discovers an optional C harness, runs
# the whole-project check and every host-model scenario in a fixed order,
# aggregates the results into report.json/report.md and prints one JSON object
# in --json mode. Hardware-like scenarios remain not hardware-tested; missing
# tools produce explicit SKIP reasons, never a fake PASS.
#
# Heap-free, bounded, deterministic.

from __future__ import annotations

import json
import os
import pathlib
import shutil
import sys

_ROOT = pathlib.Path(__file__).resolve().parents[2]
if not __package__:  # allow `python tools/redteam/run_all.py ...`
    sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
    __package__ = "redteam"

from . import check_project, sim_crypto, sim_faults, sim_lep, sim_replay, sim_storage, sim_transport  # noqa: E402
from .report import SKIP, Result, summary, write_report  # noqa: E402
from .runner import run_cmd  # noqa: E402
from .sim_lep import find_harness  # noqa: E402
from .ui import UI, base_parser  # noqa: E402

REPORT_JSON = pathlib.Path(__file__).with_name("report.json")
REPORT_MD = pathlib.Path(__file__).with_name("report.md")

_PRESET_BUILD = "build/host-debug"
_FALLBACK_BUILD = "build/redteam"
_DETAIL_LIMIT = 240
_HARNESS_MODULES = (
    ("lep", sim_lep),
    ("crypto", sim_crypto),
    ("replay", sim_replay),
    ("storage", sim_storage),
    ("transport", sim_transport),
)
_STAGE_COUNT = len(_HARNESS_MODULES) + 2  # whole-project check + fault models


def _with_disclaimer(payload: dict) -> dict:
    """Add the global hardware disclaimer to a report payload."""
    result = dict(payload)
    result["not_hardware_tested"] = True
    return result


def _failure_text(text: str, default: str) -> str:
    lines = [line.strip() for line in text.splitlines() if line.strip()]
    line = next((item for item in lines if "error" in item.lower()),
                lines[-1] if lines else default)
    return line[:_DETAIL_LIMIT]


def _try_preset(timeout_s: float) -> tuple[bool, str]:
    """Configure the host-debug preset; return (ok, exact failure reason)."""
    if shutil.which("cmake") is None:
        return False, "cmake not installed"
    command = run_cmd(["cmake", "--preset", "host-debug"], cwd=_ROOT, timeout_s=timeout_s)
    if command.timed_out:
        return False, f"preset host-debug timed out after {timeout_s:g}s"
    if command.rc != 0:
        text = command.stderr or command.stdout
        return False, (f"preset host-debug unavailable (rc={command.rc}): "
                       f"{_failure_text(text, 'no output')}")
    return True, ""


def _probe_toolchain() -> tuple[str, str | None] | None:
    """Find VS BuildTools + bundled Ninja or Ninja itself for a harness build."""
    ninja = shutil.which("ninja")
    if ninja:
        return "ninja on PATH", str(pathlib.Path(ninja).resolve().parent)

    program_files = os.environ.get("ProgramFiles(x86)") or os.environ.get("ProgramFiles") or ""
    if program_files:
        vswhere = (pathlib.Path(program_files) / "Microsoft Visual Studio" / "Installer"
                   / "vswhere.exe")
        if vswhere.is_file():
            found = run_cmd([str(vswhere), "-latest", "-products", "*",
                             "-property", "installationPath"], timeout_s=10)
            if found.rc == 0:
                for line in reversed(found.stdout.splitlines()):
                    root = pathlib.Path(line.strip())
                    if not root.is_dir():
                        continue
                    bundled = (root / "Common7" / "IDE" / "CommonExtensions"
                               / "Microsoft" / "CMake" / "Ninja")
                    if (bundled / "ninja.exe").is_file() or (bundled / "ninja").is_file():
                        return "VS BuildTools + bundled Ninja", str(bundled)

    cache = _ROOT / _FALLBACK_BUILD / "CMakeCache.txt"
    if cache.is_file():
        try:
            text = cache.read_text(encoding="utf-8", errors="replace")
        except OSError:
            text = ""
        if "CMAKE_GENERATOR:INTERNAL=Visual Studio" in text:
            return "existing VS BuildTools build/redteam configuration", None
    return None


def _configure_fallback(ninja_dir: str | None, timeout_s: float) -> str:
    """Configure build/redteam with the harness enabled; return an error or ''."""
    argv = ["cmake", "-S", ".", "-B", _FALLBACK_BUILD,
            "-DLS_BUILD_REDTEAM=ON", "-DLS_BUILD_TESTS=ON"]
    env = None
    cache = _ROOT / _FALLBACK_BUILD / "CMakeCache.txt"
    if not cache.is_file() and ninja_dir:
        argv += ["-G", "Ninja"]
        env = dict(os.environ, PATH=ninja_dir + os.pathsep + os.environ.get("PATH", ""))
    command = run_cmd(argv, cwd=_ROOT, timeout_s=timeout_s, env=env)
    if command.timed_out:
        return f"build/redteam configure timed out after {timeout_s:g}s"
    if command.rc != 0:
        return f"build/redteam configure failed (rc={command.rc}): {_failure_text(command.stderr or command.stdout, 'no output')}"
    return ""


def _build_harness(preset_ok: bool, ninja_dir: str | None, timeout_s: float) -> str:
    """Build only the harness target; return an error or ''."""
    if preset_ok:
        configure = run_cmd(["cmake", "--preset", "host-debug",
                             "-DLS_BUILD_REDTEAM=ON", "-DLS_BUILD_TESTS=ON"],
                            cwd=_ROOT, timeout_s=timeout_s)
        if configure.timed_out or configure.rc != 0:
            return (f"preset host-debug harness configure timed out after {timeout_s:g}s"
                    if configure.timed_out
                    else f"preset host-debug harness configure failed (rc={configure.rc}): "
                         + _failure_text(configure.stderr or configure.stdout, "no output"))
        argv = ["cmake", "--build", "--preset", "host-debug",
                "--target", "redteam-harness", "--parallel"]
    else:
        error = _configure_fallback(ninja_dir, timeout_s)
        if error:
            return error
        argv = ["cmake", "--build", _FALLBACK_BUILD, "--config", "Debug",
                "--target", "redteam-harness", "--parallel"]
    command = run_cmd(argv, cwd=_ROOT, timeout_s=timeout_s)
    if command.timed_out:
        return f"harness build timed out after {timeout_s:g}s"
    if command.rc != 0:
        return f"harness build failed (rc={command.rc}): {_failure_text(command.stderr or command.stdout, 'no output')}"
    return ""


def _prepare(explicit: str | None, timeout_s: float) -> tuple[str | None, str, str]:
    """Return (harness path, fault build dir, SKIP reason)."""
    if explicit:
        path = find_harness(explicit)
        if path:
            return path, _FALLBACK_BUILD, ""
        return None, _FALLBACK_BUILD, f"explicit harness not found: {explicit}; not hardware-tested"

    preset_ok, preset_note = _try_preset(timeout_s)
    build_dir = _PRESET_BUILD if preset_ok else _FALLBACK_BUILD
    harness = find_harness()
    if harness:
        return harness, build_dir, ""

    probe = _probe_toolchain()
    if probe is None:
        reason = f"harness unavailable: {preset_note}; VS BuildTools and bundled Ninja not found"
        return None, build_dir, reason + "; not hardware-tested"

    label, ninja_dir = probe
    error = _build_harness(preset_ok, ninja_dir, timeout_s)
    harness = (find_harness(os.path.join(_PRESET_BUILD, "redteam-harness")) if preset_ok
               else find_harness())
    if harness:
        return harness, build_dir, ""
    reason = f"harness unavailable: {preset_note}; {label} could not build it"
    if error:
        reason += f": {error}"
    return None, build_dir, reason + "; not hardware-tested"


def _apply_skip_reason(results, reason: str):
    """Replace the generic harness SKIP detail with the exact discovery reason."""
    if reason:
        for result in results:
            if result.status == SKIP and "harness unavailable" in result.detail:
                result.detail = reason
    return results


def _write_reports(results) -> dict:
    """Write report.json/report.md and return the augmented JSON payload."""
    write_report(results, str(REPORT_JSON), str(REPORT_MD))
    payload = json.loads(REPORT_JSON.read_text(encoding="utf-8"))
    payload = _with_disclaimer(payload)
    REPORT_JSON.write_text(json.dumps(payload, indent=2, ensure_ascii=False) + "\n",
                           encoding="utf-8")
    return payload


def main(argv: list[str] | None = None) -> int:
    args = base_parser("Run all red-team simulations and write JSON + Markdown reports").parse_args(argv)
    ui = UI(json=args.json, quiet=args.quiet, no_color=args.no_color)
    stage_ui = UI(json=args.json, quiet=args.quiet or args.json, no_color=args.no_color)
    if not args.json:
        ui.header("red-team simulations")

    with ui.spinner("discovering build and harness") as handle:
        harness, build_dir, reason = _prepare(args.harness, args.timeout)
        handle.update(f"harness: {harness or 'unavailable'}")

    results: list[Result] = []
    with ui.progress(_STAGE_COUNT, "red-team") as progress:
        results.extend(check_project.run(stage_ui, args.timeout))
        progress.update()
        for _, module in _HARNESS_MODULES:
            stage = module.run(stage_ui, harness, args.timeout)
            results.extend(_apply_skip_reason(stage, reason))
            progress.update()
        results.extend(sim_faults.run(stage_ui, build_dir, args.timeout))
        progress.update()

    counts = summary(results)
    payload = _write_reports(results)
    if args.json:  # stdout is exactly one JSON object; UI.finish would pollute it
        print(json.dumps(payload, indent=2, ensure_ascii=False))
    else:
        ui.finish(results)
    return 0 if counts["fail"] == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
