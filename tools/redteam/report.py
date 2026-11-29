# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/report.py
#
# Structured scenario results and JSON/Markdown report writers. Every
# hardware-like scenario is a host model and is reported as not
# hardware-tested.
#
# Heap-free, bounded, deterministic.

from __future__ import annotations

import datetime as dt
import json
import pathlib
from dataclasses import dataclass

PASS = "PASS"
FAIL = "FAIL"
SKIP = "SKIP"
STATUSES = (PASS, FAIL, SKIP)


@dataclass
class Result:
    """One named scenario outcome."""

    name: str
    status: str
    detail: str
    elapsed_ms: int = 0

    def to_dict(self) -> dict:
        return {
            "name": self.name,
            "status": self.status,
            "detail": self.detail,
            "elapsed_ms": self.elapsed_ms,
        }


@dataclass
class AttackCase:
    """A host-model attack case and the result the real C API must return."""

    name: str
    expected: str
    detail_host_model: bool = False


def summary(results) -> dict:
    """Count PASS/FAIL/SKIP results; unknown statuses are ignored."""
    counts = {"pass": 0, "fail": 0, "skip": 0}
    for result in results:
        status = str(getattr(result, "status", "")).lower()
        if status in counts:
            counts[status] += 1
    return counts


def _markdown(results, counts: dict, generated_at: str) -> str:
    lines = [
        "# Red-team simulation report",
        "",
        "> **not hardware-tested** — hardware-like scenarios are host models only.",
        "> No flashing, resets, fault injection, serial capture or network posting was performed.",
        "",
        f"Generated: {generated_at}",
        "",
        "| Scenario | Status | Detail |",
        "| --- | --- | --- |",
    ]
    for result in results:
        detail = str(getattr(result, "detail", "")).replace("|", "\\|").replace("\n", " ")
        lines.append(f"| {result.name} | {result.status} | {detail} |")
    lines += [
        "",
        "## Summary",
        "",
        f"- pass: {counts['pass']}",
        f"- fail: {counts['fail']}",
        f"- skip: {counts['skip']}",
        "",
        "## Unavailable tools / skipped scenarios",
        "",
    ]
    skipped = [result for result in results if str(getattr(result, "status", "")).lower() == "skip"]
    if skipped:
        for result in skipped:
            lines.append(f"- {result.name} — {result.detail or 'no reason given'}")
    else:
        lines.append("- none")
    lines.append("")
    return "\n".join(lines)


def write_report(results, json_path, md_path, generated_at=None) -> None:
    """Write report.json and report.md for a list of Result objects."""
    if generated_at is None:
        generated_at = dt.datetime.now(dt.timezone.utc).isoformat()
    counts = summary(results)
    payload = {
        "results": [result.to_dict() for result in results],
        "summary": counts,
        "generated_at": generated_at,
    }
    json_file = pathlib.Path(json_path)
    md_file = pathlib.Path(md_path)
    json_file.parent.mkdir(parents=True, exist_ok=True)
    md_file.parent.mkdir(parents=True, exist_ok=True)
    json_file.write_text(json.dumps(payload, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    md_file.write_text(_markdown(results, counts, generated_at), encoding="utf-8")
