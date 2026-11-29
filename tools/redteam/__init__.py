# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/__init__.py
#
# Zero-dependency red-team simulation suite. Shared UI, report and runner
# primitives; scenario scripts are separate, independently runnable modules.
#
# Heap-free, bounded, deterministic.

from .report import AttackCase, Result, STATUSES, summary, write_report
from .runner import CommandResult, run_cmd
from .ui import UI, base_parser, fmt_duration

__all__ = [
    "UI",
    "base_parser",
    "fmt_duration",
    "Result",
    "AttackCase",
    "STATUSES",
    "summary",
    "write_report",
    "CommandResult",
    "run_cmd",
]
