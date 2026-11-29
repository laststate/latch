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
import pathlib
import shutil
import sys

_ROOT = pathlib.Path(__file__).resolve().parents[2]
if not __package__:  # allow `python tools/redteam/run_all.py ...`
    sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
    __package__ = "redteam"

from . import check_project, sim_crypto, sim_faults, sim_lep, sim_replay, sim_storage, sim_transport  # noqa: E402
from .report import FAIL, SKIP, Result, summary, write_report  # noqa: E402
from .runner import run_cmd  # noqa: E402
from .sim_lep import find_harness  # noqa: E402
from .ui import UI, base_parser, heavy_timeout  # noqa: E402

REPORT_JSON = pathlib.Path(__file__).with_name("report.json")
REPORT_MD = pathlib.Path(__file__).with_name("report.md")

_BUILD_DIR = "build/redteam"  # the only tree this suite may configure
_NO_TREE = "no CMake build tree containing the harness"
_DETAIL_LIMIT = 240
_HARNESS_MODULES = (
    ("lep", sim_lep),
    ("crypto", sim_crypto),
    ("replay", sim_replay),
    ("storage", sim_storage),
    ("transport", sim_transport),
)
_STAGE_COUNT = len(_HARNESS_MODULES) + 2  # whole-project check + fault models


def _with_disclaimer(payload: dict, *, build_dir: str | None = None,
                     harness: str | None = None) -> dict:
    """Add the global hardware disclaimer and build provenance to a payload."""
    result = dict(payload)
    result["not_hardware_tested"] = True
    if build_dir is not None:
        result["build_dir"] = build_dir
    if harness is not None:
        result["harness"] = harness
    return result


def _build_dir_from_harness(harness: str) -> str:
    """Walk up from a harness to the CMake build tree that produced it.

    Both single-config (harness at the tree root) and multi-config (harness in
    Debug/) layouts are supported. A harness outside any build tree yields a
    non-existent sentinel so fault scenarios SKIP instead of guessing a tree.
    """
    path = pathlib.Path(harness).resolve()
    for parent in (path.parent, *path.parents):
        if (parent / "CMakeCache.txt").is_file() or (parent / "CTestTestfile.cmake").is_file():
            try:
                return parent.relative_to(_ROOT).as_posix()
            except ValueError:
                return str(parent)
    return _NO_TREE


def _failure_text(text: str, default: str) -> str:
    lines = [line.strip() for line in text.splitlines() if line.strip()]
    line = next((item for item in lines if "error" in item.lower()),
                lines[-1] if lines else default)
    return line[:_DETAIL_LIMIT]


class HarnessArgumentError(ValueError):
    """A user-supplied --harness path did not resolve to an executable."""


def _configure_build(timeout_s: float) -> str:
    """Configure ONLY build/redteam, with the platform's default generator."""
    if shutil.which("cmake") is None:
        return "cmake not installed; cannot configure build/redteam"
    # Deliberately no -G: a clean Linux CI host uses CMake's default generator;
    # an existing Windows tree keeps its Visual Studio generator.
    argv = ["cmake", "-S", ".", "-B", _BUILD_DIR,
            "-DLS_BUILD_REDTEAM=ON", "-DLS_BUILD_TESTS=ON"]
    command = run_cmd(argv, cwd=_ROOT, timeout_s=timeout_s)
    if command.timed_out:
        return f"build/redteam configure timed out after {timeout_s:g}s"
    if command.rc != 0:
        return (f"build/redteam configure failed (rc={command.rc}): "
                f"{_failure_text(command.stderr or command.stdout, 'no output')}")
    return ""


def _build_harness(timeout_s: float) -> str:
    """Use or configure build/redteam, then build the harness target."""
    cache = _ROOT / _BUILD_DIR / "CMakeCache.txt"
    try:
        text = cache.read_text(encoding="utf-8", errors="replace") if cache.is_file() else ""
    except OSError:
        text = ""
    if "LS_BUILD_REDTEAM:BOOL=ON" not in text:
        error = _configure_build(timeout_s)
        if error:
            return error
    if shutil.which("cmake") is None:
        return "cmake not installed; cannot build build/redteam"
    argv = ["cmake", "--build", _BUILD_DIR, "--config", "Debug",
            "--target", "redteam-harness", "--parallel"]
    command = run_cmd(argv, cwd=_ROOT, timeout_s=timeout_s)
    if command.timed_out:
        return f"harness build timed out after {timeout_s:g}s"
    if command.rc != 0:
        return (f"harness build failed (rc={command.rc}): "
                f"{_failure_text(command.stderr or command.stdout, 'no output')}")
    return ""


def _prepare(explicit: str | None, timeout_s: float) -> tuple[str | None, str, str]:
    """Return (harness path, fault build dir, SKIP reason).

    The fault build dir is always derived from the harness actually used, so
    harness scenarios and fault models cannot come from different trees. Only
    build/redteam may be configured; build/host-debug is never touched.
    """
    if explicit is not None:
        path = find_harness(explicit)
        if path is None:
            raise HarnessArgumentError(f"explicit harness not found: {explicit}")
        return path, _build_dir_from_harness(path), ""

    harness = find_harness()
    if harness:
        return harness, _build_dir_from_harness(harness), ""

    error = _build_harness(timeout_s)
    if error:
        return None, _BUILD_DIR, f"harness unavailable: {error}; not hardware-tested"
    harness = find_harness()
    if harness:
        return harness, _build_dir_from_harness(harness), ""
    return None, _BUILD_DIR, (
        f"harness unavailable: redteam-harness not found in {_BUILD_DIR}; not hardware-tested"
    )


def _apply_skip_reason(results, reason: str):
    """Replace the generic harness SKIP detail with the exact discovery reason."""
    if reason:
        for result in results:
            if result.status == SKIP and "harness unavailable" in result.detail:
                result.detail = reason
    return results


def _write_reports(results, *, build_dir: str, harness: str | None) -> dict:
    """Write report.json/report.md and return the augmented JSON payload."""
    write_report(results, str(REPORT_JSON), str(REPORT_MD))
    payload = json.loads(REPORT_JSON.read_text(encoding="utf-8"))
    payload = _with_disclaimer(payload, build_dir=build_dir, harness=harness)
    REPORT_JSON.write_text(json.dumps(payload, indent=2, ensure_ascii=False) + "\n",
                           encoding="utf-8")
    return payload


def main(argv: list[str] | None = None) -> int:
    args = base_parser("Run all red-team simulations and write JSON + Markdown reports").parse_args(argv)
    ui = UI(json=args.json, quiet=args.quiet, no_color=args.no_color)
    stage_ui = UI(json=args.json, quiet=args.quiet or args.json, no_color=args.no_color)
    if not args.json:
        ui.header("red-team simulations")

    try:
        with ui.spinner("discovering build and harness") as handle:
            harness, build_dir, reason = _prepare(args.harness, heavy_timeout(args.timeout))
            handle.update(f"harness: {harness or 'unavailable'}")
    except HarnessArgumentError as exc:
        message = str(exc)
        results = [Result("harness-argument", FAIL, message, 0)]
        if args.json:  # even a usage error keeps stdout a single JSON object
            print(json.dumps({
                "results": [item.to_dict() for item in results],
                "summary": summary(results),
                "not_hardware_tested": True,
            }, indent=2, ensure_ascii=False))
        else:
            ui.fail(message)
            ui.finish(results)
        return 2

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
    payload = _write_reports(results, build_dir=build_dir, harness=harness)
    if args.json:  # stdout is exactly one JSON object; UI.finish would pollute it
        print(json.dumps(payload, indent=2, ensure_ascii=False))
    else:
        ui.finish(results)
    return 0 if counts["fail"] == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
