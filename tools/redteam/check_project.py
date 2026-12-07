# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/check_project.py
#
# Whole-project check runner and tracked-file hygiene scan. Runs the checks
# listed in AGENT.md section 3 plus packaging and toolchain checks, then scans
# tracked files for credential-like findings with a narrow, evidence-based
# allowlist. A check passes only when the real command succeeds; unavailable
# toolchains and artifacts produce SKIP with an explicit reason.
#
# Heap-free, bounded, deterministic.

from __future__ import annotations

import bisect
import json
import pathlib
import re
import shutil
import sys
import time
from dataclasses import dataclass

_ROOT = pathlib.Path(__file__).resolve().parents[2]
if not __package__:  # allow `python tools/redteam/check_project.py --json`
    sys.path.insert(0, str(_ROOT))
    __package__ = "tools.redteam"

from .report import FAIL, PASS, SKIP, Result, summary  # noqa: E402
from .runner import run_cmd  # noqa: E402
from .ui import UI, base_parser, heavy_timeout  # noqa: E402

_MAX_BYTES = 8 * 1024 * 1024
_DETAIL_LIMIT = 240
_BUILD_CANDIDATES = ("build/redteam",)  # the suite owns this tree; never touch host-debug
_SIZE_ARCHIVE = "build/arm-cortex-m4/liblatch.a"


@dataclass(frozen=True)
class _Finding:
    """One unallowlisted credential-like match in a tracked file."""

    path: str
    line: int
    kind: str
    match: str


# Ordered so the specific credential patterns are reported before the generic
# high-entropy hex fallback. Hex is the only pattern with an allowlist: real
# credential shapes are never suppressed by path or label.
_PATTERNS = (
    ("pem-private-key", re.compile(r"-----BEGIN (?:[A-Z ]+ )?PRIVATE KEY-----")),
    ("aws-access-key", re.compile(r"\b(?:AKIA|ASIA)[0-9A-Z]{16}\b")),
    ("github-token", re.compile(r"\bgh[pousr]_[A-Za-z0-9]{36,255}\b")),
    ("slack-token", re.compile(r"\bxox[baprs]-[A-Za-z0-9-]{10,}\b")),
    (
        "assigned-secret",
        re.compile(
            r"(?i)\b(?:api[_-]?key|access[_-]?key|secret|token|passwd|password|pwd|private[_-]?key)"
            r"\s*[:=]\s*['\"]?([A-Za-z0-9+/_=-]{16,})"
        ),
    ),
    ("hex", re.compile(r"\b[0-9A-Fa-f]{40,}\b")),
)

_COMMIT_FIELD = re.compile(r'"commit"\s*:\s*"')
_RELEASE_JSON = re.compile(r"(?:^|/)hil/releases/[^/]+\.json(?:\.example)?$")
_KAT_LABEL = re.compile(r"\bKAT\b|known[- ]?answer|test[- ]?vector|test[- ]?only|test key", re.IGNORECASE)
def _is_kat_location(norm: str, lines: list[str], line_no: int) -> bool:
    """Allow hex only in vector files or beside an explicit KAT/test label.

    Allowlisting whole source files would let a real 64-hex credential past
    the scanner; the label must travel with the value.
    """
    if norm.startswith("tests/vectors/") and norm.endswith(".hex"):
        return True
    if norm == "tests/vectors/crypto-kat.json":
        return True
    # Protocol conformance known-answer vectors, never real credentials.
    if norm.startswith("tests/protocol-vectors/") and norm.endswith(".hex"):
        return True
    for index in (line_no - 2, line_no - 1, line_no):  # 1-based line_no
        if 0 <= index < len(lines) and _KAT_LABEL.search(lines[index]):
            return True
    return False


def _allow_hex(path: str, lines: list[str], line_no: int, match: str) -> bool:
    """Return True for a hex string that is known-benign at this location."""
    norm = path.replace("\\", "/")
    length = len(match)
    line = lines[line_no - 1] if 0 < line_no <= len(lines) else ""

    # Pinned GitHub Action SHAs and sha256sum pins in workflow steps.
    if norm.startswith(".github/workflows/") and norm.endswith((".yml", ".yaml")):
        if length == 40 and re.search(
            r"\buses:\s*[^\s#]+@" + re.escape(match) + r"\b", line
        ):
            return True
        if "sha256sum" in line or "--hash=sha256:" in line:
            return True
        # public source-release pins (not credentials)
        if re.search(r"(?i)(?:SOURCE_SHA256|COMMIT)\s*:\s*\"?" + re.escape(match), line):
            return True

    # Public source-release pins and integrity checksums are not credentials.
    if (length == 40 or length == 64) and re.search(
        r"(?i)(?:\bcommit\b|\bsha256\b|\bchecksum\b)[^\n]*" + re.escape(match), line
    ):
        return True

    # SHA-256 digests in the public API manifest and HIL evidence records
    # (JSON records and their companion Markdown reports with SHA-256 lines).
    if norm == "api/public-api.json" and length == 64:
        return True
    if norm.startswith("hil/") and "/evidence/" in norm and length == 64:
        if norm.endswith(".json") or "sha-256" in line.lower() or "sha256" in line.lower():
            return True

    # Release commit SHAs and pip hash pins.
    if _RELEASE_JSON.search(norm) and length == 40 and _COMMIT_FIELD.search(line):
        return True
    if "requirements" in norm and norm.endswith(".txt") and "--hash=sha256:" in line:
        return True

    # Known-answer vectors and explicitly labelled test keys only. A bare
    # unlabelled hex string in a test file is a credential candidate, not a
    # KAT. Credential-shaped patterns above are never allowlisted anywhere.
    if _is_kat_location(norm, lines, line_no):
        return True

    # All-same-character placeholders are not credentials (e.g. 40 zeros).
    if len(set(match.lower())) == 1:
        return True
    return False


def _scan_text(path: str, text: str) -> list[_Finding]:
    """Find credential-like matches in one text blob, applying the allowlist."""
    starts = [0]
    for index, char in enumerate(text):
        if char == "\n":
            starts.append(index + 1)
    lines = text.splitlines()

    findings: list[_Finding] = []
    for kind, pattern in _PATTERNS:
        for found in pattern.finditer(text):
            position = found.start()
            line_no = bisect.bisect_right(starts, position)
            value = found.group(0)
            if kind == "hex" and _allow_hex(path, lines, line_no, value):
                continue
            findings.append(_Finding(path, line_no, kind, value))
    return findings


def hygiene_scan(tracked_files: list[str]) -> list[Result]:
    """Scan readable text files only; binary/oversized files are SKIP, never PASS."""
    results: list[Result] = []
    for path in tracked_files:
        started = time.monotonic()
        name = f"hygiene: {path}"
        try:
            raw = (_ROOT / path).read_bytes()
        except OSError as exc:
            results.append(Result(name, SKIP, f"unreadable: {exc}", _elapsed(started)))
            continue
        if len(raw) > _MAX_BYTES:
            results.append(
                Result(name, SKIP, f"oversized file not scanned ({len(raw)} bytes)", _elapsed(started))
            )
            continue
        if b"\x00" in raw:
            results.append(Result(name, SKIP, "binary file not scanned (NUL byte)", _elapsed(started)))
            continue
        findings = _scan_text(path, raw.decode("utf-8", "replace"))
        if findings:
            first = findings[0]
            detail = (
                f"{len(findings)} credential-like finding(s); "
                f"first {first.kind} at line {first.line}"
            )
            results.append(Result(name, FAIL, detail, _elapsed(started)))
        else:
            results.append(Result(name, PASS, "no unallowlisted secrets", _elapsed(started)))
    return results


def hygiene_result(results: list[Result], elapsed_ms: int = 0) -> Result:
    """Fold per-file hygiene results into ONE honest summary Result."""
    scanned = sum(1 for item in results if item.status in (PASS, FAIL))
    skipped = [item for item in results if item.status == SKIP]
    findings = [item for item in results if item.status == FAIL]
    detail = f"scanned={scanned} skipped={len(skipped)} findings={len(findings)}"
    status = FAIL if findings else PASS if scanned else SKIP
    if findings:
        detail += f"; first {findings[0].name}: {findings[0].detail}"
    elif skipped:
        detail += f"; first skip {skipped[0].name}: {skipped[0].detail}"
    if status == SKIP and not scanned:
        detail += "; no text files scanned"
    return Result("hygiene", status, detail[:_DETAIL_LIMIT], elapsed_ms)


def _elapsed(started: float) -> int:
    return max(0, int((time.monotonic() - started) * 1000))


def _tracked_files() -> list[str]:
    result = run_cmd(["git", "ls-files"], cwd=_ROOT, timeout_s=30)
    if result.rc != 0:
        return []
    return [line for line in result.stdout.splitlines() if line]


def _short(text: str) -> str:
    line = next((part.strip() for part in text.splitlines() if part.strip()), "")
    return line[:_DETAIL_LIMIT]


def _stdout_head(result) -> str:
    return _short(result.stdout) or _short(result.stderr) or "rc=0"


def _failure_detail(result) -> str:
    text = result.stderr or result.stdout
    lines = [part.strip() for part in text.splitlines() if part.strip()]
    # Include the diagnostic and its immediate context: CMake writes the
    # offending target on the following line, which a single-line detail
    # would hide. Keep the result bounded for JSON/markdown reports.
    first = next((index for index, line in enumerate(lines)
                  if "error" in line.lower()), len(lines) - 1 if lines else 0)
    detail = " | ".join(lines[first: first + 4]) if lines else "no output"
    return f"rc={result.rc}: {detail[:_DETAIL_LIMIT]}"


def _record(name: str, status: str, detail: str, started: float, ui: UI) -> Result:
    result = Result(name, status, detail, _elapsed(started))
    if status == FAIL:
        ui.fail(f"{name}: {detail}")
    elif status == SKIP:
        ui.skip(name, detail)
    else:
        ui.ok(f"{name}: PASS")
    return result


def _run_check(
    name: str,
    argv: list[str],
    ui: UI,
    timeout_s: float,
    *,
    skip_reason: str | None = None,
    cwd=None,
) -> Result:
    started = time.monotonic()
    if skip_reason:
        return _record(name, SKIP, skip_reason, started, ui)
    result = run_cmd(argv, cwd=cwd or _ROOT, timeout_s=timeout_s)
    if result.timed_out:
        return _record(name, FAIL, f"timed out after {timeout_s:g}s", started, ui)
    if result.rc != 0:
        return _record(name, FAIL, _failure_detail(result), started, ui)
    return _record(name, PASS, _stdout_head(result), started, ui)


def _find_build_dir() -> str | None:
    for candidate in _BUILD_CANDIDATES:
        if (_ROOT / candidate / "CTestTestfile.cmake").is_file():
            return candidate
    return None


def _ctest_summary(stdout: str) -> str:
    return next(
        (line.strip() for line in reversed(stdout.splitlines()) if "tests passed" in line.lower()),
        "build and ctest ok",
    )


def _configured_build_result(timeout_s: float) -> tuple[str, str]:
    """Build and test an already-configured tree; never configure here."""
    for tool in ("cmake", "ctest"):
        if shutil.which(tool) is None:
            return SKIP, f"{tool} not installed"
    build_dir = _find_build_dir()
    if build_dir is None:
        missing = _ROOT / _BUILD_CANDIDATES[0] / "CTestTestfile.cmake"
        return SKIP, f"no usable build/redteam tree: {missing} not found"

    build = run_cmd(
        ["cmake", "--build", build_dir, "--config", "Debug", "--parallel"],
        cwd=_ROOT,
        timeout_s=timeout_s,
    )
    if build.timed_out or build.rc != 0:
        detail = f"timed out after {timeout_s:g}s" if build.timed_out else _failure_detail(build)
        return FAIL, f"build: {detail}"
    tests = run_cmd(
        ["ctest", "--test-dir", build_dir, "-C", "Debug", "--output-on-failure", "--timeout", "120"],
        cwd=_ROOT,
        timeout_s=timeout_s,
    )
    if tests.timed_out or tests.rc != 0:
        detail = f"timed out after {timeout_s:g}s" if tests.timed_out else _failure_detail(tests)
        return FAIL, f"ctest: {detail}"
    return PASS, f"{build_dir}: {_ctest_summary(tests.stdout)[:_DETAIL_LIMIT]}"


def _build_check(ui: UI, timeout_s: float) -> Result:
    """Build and test only the existing build/redteam tree; never configure presets."""
    started = time.monotonic()
    status, detail = _configured_build_result(timeout_s)
    return _record("build+ctest", status, detail, started, ui)


def _packaging_check(ui: UI, timeout_s: float, build_dir: str | None) -> Result:
    started = time.monotonic()
    if shutil.which("cpack") is None:
        return _record("packaging", SKIP, "cpack not installed", started, ui)
    if build_dir is None:
        return _record("packaging", SKIP, "CPackConfig.cmake not found", started, ui)
    config = f"{build_dir}/CPackConfig.cmake"
    if not (_ROOT / config).is_file():
        return _record("packaging", SKIP, f"{config} not found", started, ui)

    package_dir = f"{build_dir}/packages"
    packed = run_cmd(
        ["cpack", "--config", config, "-C", "Debug", "-B", package_dir],
        cwd=_ROOT,
        timeout_s=timeout_s,
    )
    if packed.timed_out or packed.rc != 0:
        detail = f"timed out after {timeout_s:g}s" if packed.timed_out else _failure_detail(packed)
        return _record("packaging", FAIL, f"cpack: {detail}", started, ui)
    archives = sorted((_ROOT / package_dir).glob("laststate-latch-*.zip"))
    if not archives:
        return _record("packaging", FAIL, "cpack produced no zip archive", started, ui)
    archive = archives[-1]

    consumed = run_cmd(
        [
            sys.executable,
            "tools/test_cpack_archive.py",
            str(archive.relative_to(_ROOT)).replace("\\", "/"),
            "--consumer",
            "tests/package",
            "--config",
            "Debug",
        ],
        cwd=_ROOT,
        timeout_s=timeout_s,
    )
    if consumed.timed_out or consumed.rc != 0:
        detail = f"timed out after {timeout_s:g}s" if consumed.timed_out else _failure_detail(consumed)
        return _record("packaging", FAIL, f"archive consumer: {detail}", started, ui)
    return _record("packaging", PASS, f"archive consumer ok: {archive.name}", started, ui)


def run(ui: UI, timeout_s: float) -> list[Result]:
    """Run every available project check, then the tracked-file hygiene scan."""
    if ui.json:  # keep stdout machine-readable; results are emitted by main()
        ui = UI(json=True, quiet=True, no_color=ui.no_color)
    ui.header("whole-project check")
    results: list[Result] = []
    heavy = heavy_timeout(timeout_s)

    for name, script in (
        ("check-docs", "check_docs.py"),
        ("check-test-vector", "check_test_vector.py"),
        ("test-minify-sources", "test_minify_sources.py"),
        ("check-safety-c", "check_safety_c.py"),
        ("check-public-api", "check_public_api.py"),
        ("check-project-readiness", "check_project_readiness.py"),
        ("check-hil-matrix", "check_hil_matrix.py"),
        ("release-metadata", "check_release_metadata.py"),
    ):
        results.append(_run_check(name, [sys.executable, f"tools/{script}"], ui, timeout_s))

    build_dir = _find_build_dir()
    results.append(_build_check(ui, heavy))
    results.append(_packaging_check(ui, heavy, build_dir))

    size_reason = None if (_ROOT / _SIZE_ARCHIVE).is_file() else f"archive not found: {_SIZE_ARCHIVE}"
    results.append(
        _run_check(
            "size",
            [sys.executable, "tools/check_size.py", _SIZE_ARCHIVE],
            ui,
            heavy,
            skip_reason=size_reason,
        )
    )

    cargo_reason = "cargo not installed" if shutil.which("cargo") is None else None
    for name, cargo_argv in (
        (
            "cargo-fmt",
            ["cargo", "fmt", "--manifest-path", "rust/latch/Cargo.toml", "--", "--check"],
        ),
        (
            "cargo-clippy",
            ["cargo", "clippy", "--manifest-path", "rust/latch/Cargo.toml", "--all-targets", "--", "-D", "warnings"],
        ),
        ("cargo-test", ["cargo", "test", "--manifest-path", "rust/latch/Cargo.toml"]),
    ):
        results.append(_run_check(name, cargo_argv, ui, heavy, skip_reason=cargo_reason))

    started = time.monotonic()
    tracked = _tracked_files()
    if not tracked:
        results.append(_record("hygiene", SKIP, "git ls-files unavailable", started, ui))
    else:
        findings = hygiene_scan(tracked)
        summary_result = hygiene_result(findings, _elapsed(started))
        for result in findings:
            if result.status == FAIL:
                ui.fail(f"{result.name}: {result.detail}")
        if summary_result.status == SKIP:
            ui.skip(summary_result.name, summary_result.detail)
        else:
            ui.ok(f"hygiene: {summary_result.detail}")
        results.append(summary_result)

    if not ui.json:  # UI.finish bypasses quiet; never pollute --json stdout
        ui.finish(results)
    return results


def main(argv=None) -> int:
    parser = base_parser("Run all Latch checks and a tracked-file secret hygiene scan")
    args = parser.parse_args(argv)
    ui = UI(json=args.json, quiet=args.quiet, no_color=args.no_color)
    results = run(ui, args.timeout)
    if args.json:
        print(
            json.dumps(
                {"results": [r.to_dict() for r in results], "summary": summary(results)},
                indent=2,
                ensure_ascii=False,
            )
        )
    return 1 if any(r.status == FAIL for r in results) else 0


if __name__ == "__main__":
    raise SystemExit(main())
