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
from concurrent.futures import ThreadPoolExecutor, as_completed

_ROOT = pathlib.Path(__file__).resolve().parents[2]
if not __package__:  # allow `python tools/redteam/run_all.py ...`
    sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
    __package__ = "redteam"

from . import check_project, sim_crypto, sim_faults, sim_lep, sim_replay, sim_storage, sim_transport  # noqa: E402
from .report import FAIL, PASS, SKIP, Result, summary, write_report  # noqa: E402
from .runner import run_cmd  # noqa: E402
from .sim_lep import find_harness  # noqa: E402
from .ui import DEFAULT_TIMEOUT_S, UI, RowUI, adaptive_workers, base_parser, heavy_timeout  # noqa: E402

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
_STAGE_LABELS = ("check_project", "lep", "crypto", "replay", "storage", "transport", "faults")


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
            "-DLS_BUILD_REDTEAM=ON", "-DLS_BUILD_TESTS=ON",
            "-DCMAKE_BUILD_TYPE=Debug"]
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


class _StageUI(RowUI):
    """RowUI carrying the read-only flags that stage modules inspect."""

    def __init__(self, board, index: int, base: UI):
        super().__init__(board, index, base)
        self.no_color = bool(base.no_color)
        self.quiet = bool(base.quiet)


def _stage_outcome(results) -> tuple[str, str]:
    """Summarise one stage for its worker-board row."""
    if not results:
        return SKIP, "no results"
    counts = summary(results)
    status = FAIL if counts["fail"] else PASS if counts["pass"] else SKIP
    detail = (f"{counts['pass']} pass · {counts['fail']} fail"
              f" · {counts['skip']} skip")
    return status, detail


def _expected_stage_total(module) -> int | None:
    """Best-effort scenario count from a stage module, or None when unknown."""
    scenarios = getattr(module, "_SCENARIOS", None)
    if isinstance(scenarios, (list, tuple)):
        return len(scenarios)
    factory = getattr(module, "_scenarios", None)
    if callable(factory):
        try:
            return len(factory())
        except Exception:  # a private helper must not block the whole suite
            return None
    return None


def run_stages(ui, stages, workers: int, harness: str | None = None,
               timeout_s: float = DEFAULT_TIMEOUT_S,
               expected: dict[str, int | None] | None = None) -> list[Result]:
    """Run build/check first, then the read-only scenarios in parallel.

    ``check_project`` rebuilds ``build/redteam`` while every other stage reads
    the same tree (harness executable, CTest binaries). Running them together
    risks ETXTBSY on Linux and a locked .exe on Windows, so the build stage is
    a barrier; the scenario stages remain genuinely parallel.
    """
    labels = [label for label, _ in stages]
    collected: dict[int, list[Result]] = {}

    def invoke(board, index: int, label: str, stage) -> list[Result]:
        board.start(index)
        if expected is not None:
            board.set_expected(index, expected.get(label))
        try:
            results = list(stage(_StageUI(board, index, ui), harness, timeout_s))
        except Exception as exc:  # a broken stage must not hide siblings
            results = [Result(label, FAIL, f"{label}: {type(exc).__name__}: {exc}", 0)]
        board.finish(index, *_stage_outcome(results))
        return results

    with ui.board(len(labels), labels) as board:
        for index, (label, stage) in enumerate(stages):
            if label == "check_project":
                collected[index] = invoke(board, index, label, stage)
        concurrent = [(index, label, stage) for index, (label, stage) in enumerate(stages)
                      if label != "check_project"]
        pool = ThreadPoolExecutor(max_workers=max(1, int(workers)))
        try:
            futures = {}
            try:
                for index, label, stage in concurrent:
                    futures[pool.submit(invoke, board, index, label, stage)] = (index, label)
                for future in as_completed(futures):
                    index, _ = futures[future]
                    collected[index] = future.result()
            except KeyboardInterrupt:
                for future in futures:
                    future.cancel()
                raise  # the board context still closes and stops its ticker
        finally:
            pool.shutdown(wait=False, cancel_futures=True)
    results: list[Result] = []
    for index in range(len(stages)):
        results.extend(collected.get(index, []))
    return results


def _print_verbose_table(results) -> None:
    """Print one bounded table row per Result; only used outside --json."""
    headers = ("scenario", "status", "detail", "elapsed_ms")
    rows = [
        (str(item.name), str(item.status),
         str(item.detail).replace("|", "\\|").replace("\n", " ")[:_DETAIL_LIMIT],
         str(int(getattr(item, "elapsed_ms", 0))))
        for item in results
    ]
    widths = [len(header) for header in headers]
    for row in rows:
        for index, cell in enumerate(row):
            widths[index] = max(widths[index], len(cell))

    def line(cells) -> str:
        return "  " + " | ".join(cell.ljust(widths[i]) for i, cell in enumerate(cells))

    print(line(headers))
    print("  " + "-|-".join("-" * width for width in widths))
    for row in rows:
        print(line(row))


def main(argv: list[str] | None = None) -> int:
    parser = base_parser("Run all red-team simulations and write JSON + Markdown reports")
    parser.add_argument("--verbose", action="store_true",
                        help="print a final per-Result table (suppressed with --json)")
    parser.add_argument("--workers", type=int, default=None,
                        help="parallel stage workers (default: adaptive)")
    parser.add_argument("--strict", action="store_true",
                        help="fail when any scenario is SKIP (release gate)")
    args = parser.parse_args(argv)
    workers = adaptive_workers() if args.workers is None else max(1, args.workers)
    ui = UI(json=args.json, quiet=args.quiet, no_color=args.no_color)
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

    stage_calls = {
        "check_project": lambda stage_ui, _harness, timeout_s: check_project.run(stage_ui, timeout_s),
        "faults": lambda stage_ui, _harness, timeout_s: sim_faults.run(stage_ui, build_dir, timeout_s),
    }
    for label, module in _HARNESS_MODULES:
        stage_calls[label] = (lambda stage_ui, stage_harness, timeout_s, module=module:
                              _apply_skip_reason(module.run(stage_ui, stage_harness, timeout_s), reason))
    stages = [(label, stage_calls[label]) for label in _STAGE_LABELS]
    expected = {
        label: _expected_stage_total(module)
        for label, module in (
            ("check_project", check_project),
            *_HARNESS_MODULES,
            ("faults", sim_faults),
        )
    }
    try:
        results = run_stages(ui, stages, workers, harness=harness, timeout_s=args.timeout,
                             expected=expected)
    except KeyboardInterrupt:
        ui._echo("  interrupted — no report written")
        return 130

    counts = summary(results)
    payload = _write_reports(results, build_dir=build_dir, harness=harness)
    if args.json:  # stdout is exactly one JSON object; UI.finish would pollute it
        print(json.dumps(payload, indent=2, ensure_ascii=False))
    else:
        ui.finish(results)
        if args.verbose and not args.quiet:
            _print_verbose_table(results)
    if args.strict and counts["skip"]:
        skipped = [item.name for item in results if item.status == SKIP]
        message = f"strict mode: {counts['skip']} SKIP result(s): {', '.join(skipped)}"
        if args.json:  # keep stdout a single JSON object
            payload["strict_error"] = message
            print(json.dumps(payload, indent=2, ensure_ascii=False))
        else:
            ui.fail(message)
        return 1
    return 0 if counts["fail"] == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
