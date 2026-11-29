# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/ui.py
#
# Zero-dependency console UI: brand-coloured header, Braille spinner,
# progress bar with rate/ETA and result lines. Animation and colour are
# suppressed by --json, --quiet, --no-color, CI and NO_COLOR.
#
# Heap-free, bounded, deterministic.

from __future__ import annotations

import argparse
import contextlib
import os
import sys
import threading
import time

FRAMES = ("◜", "◠", "◝", "◞", "◡", "◟")
PURPLE = "\x1b[38;2;119;87;247m"   # #7757F7
LILAC = "\x1b[38;2;208;123;250m"   # #D07BFA
RED = "\x1b[38;2;255;105;105m"
RESET = "\x1b[0m"
SUCCESS_MARK = "◆"
SPINNER_INTERVAL = 0.08
BAR_WIDTH = 20
DEFAULT_TIMEOUT_S = 30.0
HEAVY_TIMEOUT_S = 300.0  # cold CMake builds and Rust toolchains


def heavy_timeout(timeout_s: float) -> float:
    """Return a bound large enough for cold builds and Rust toolchains."""
    return max(float(timeout_s), HEAVY_TIMEOUT_S)


def available_memory_bytes() -> int | None:
    """Return currently available memory in bytes, or None when unknown."""
    if os.name == "posix":
        try:
            pages = os.sysconf("SC_AVPHYS_PAGES")
            page_size = os.sysconf("SC_PAGE_SIZE")
        except (AttributeError, OSError, ValueError):
            return None
        return int(pages) * int(page_size)
    if os.name == "nt":
        import ctypes

        class MemoryStatus(ctypes.Structure):
            _fields_ = [
                ("dwLength", ctypes.c_ulong),
                ("dwMemoryLoad", ctypes.c_ulong),
                ("ullTotalPhys", ctypes.c_ulonglong),
                ("ullAvailPhys", ctypes.c_ulonglong),
                ("ullTotalPageFile", ctypes.c_ulonglong),
                ("ullAvailPageFile", ctypes.c_ulonglong),
                ("ullTotalVirtual", ctypes.c_ulonglong),
                ("ullAvailVirtual", ctypes.c_ulonglong),
                ("ullAvailExtendedVirtual", ctypes.c_ulonglong),
            ]

        status = MemoryStatus()
        status.dwLength = ctypes.sizeof(MemoryStatus)
        try:
            if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)):
                return None
        except (AttributeError, OSError):
            return None
        return int(status.ullAvailPhys)
    return None


def adaptive_workers() -> int:
    """Return a bounded worker count adapted to CPU and available memory."""
    memory = available_memory_bytes()
    if memory is not None and memory < 512 * 1024**2:
        return 2
    return min(6, max(2, (os.cpu_count() or 2) // 2))


def _env_flag(name: str) -> bool:
    """Return True when an environment flag is present and enabled."""
    value = os.environ.get(name, "")
    return bool(value.strip()) and value.strip().lower() not in {"0", "false", "no", "off"}


def fmt_duration(ms: float) -> str:
    """Format a millisecond duration as a short human-readable string."""
    milliseconds = max(0, int(ms))
    if milliseconds < 1000:
        return f"{milliseconds}ms"
    seconds = milliseconds / 1000.0
    if seconds < 60:
        return f"{seconds:.1f}s"
    minutes, rest = divmod(int(seconds), 60)
    return f"{minutes}m{rest:02d}s"


class _SpinnerHandle:
    """Minimal handle yielded by UI.spinner() for text updates."""

    def __init__(self, text: str, state: dict | None = None):
        self._state = state if state is not None else {"text": text}

    def update(self, text: str) -> None:
        self._state["text"] = text

    set_text = update


class _Progress:
    """Callable progress tracker returned by UI.progress()."""

    def __init__(self, ui: "UI", total: int, label: str):
        self.ui = ui
        self.total = max(0, int(total))
        self.label = label
        self.current = 0
        self.started = time.monotonic()
        self.closed = False
        if self._visible():
            self._render()

    def _visible(self) -> bool:
        return self.ui._animated() and not self.ui.quiet

    def update(self, n: int | None = None) -> None:
        if self.closed:
            return
        if n is None:
            self.current += 1
        else:
            self.current = min(max(int(n), 0), self.total)
        if self._visible():
            self._render()

    step = update
    __call__ = update

    def close(self) -> None:
        if self.closed:
            return
        self.closed = True
        if self._visible():
            self._render()
            sys.stdout.write("\n")
            sys.stdout.flush()

    def __enter__(self) -> "_Progress":
        return self

    def __exit__(self, *exc) -> bool:
        self.close()
        return False

    def _render(self) -> None:
        if self.total:
            pct = min(100, int(self.current * 100 / self.total))
            filled = int(BAR_WIDTH * self.current / self.total)
        else:
            pct = 100
            filled = BAR_WIDTH
        bar = "█" * filled + "░" * (BAR_WIDTH - filled)
        elapsed = max(0.0, time.monotonic() - self.started)
        rate = self.current / elapsed if elapsed > 0.05 else 0.0
        eta = (self.total - self.current) / rate if rate > 0 else 0.0
        line = (
            f"  {self.label} |{bar}| {pct}% | {self.current}/{self.total}"
            f" · {rate:.1f}/s · ETA {fmt_duration(eta * 1000)}"
        )
        sys.stdout.write("\r" + self.ui._paint(line, PURPLE))
        sys.stdout.flush()


class UI:
    """Console output surface shared by every red-team script."""

    def __init__(self, json: bool = False, quiet: bool = False, no_color: bool = False):
        self.json = bool(json)
        self.quiet = bool(quiet)
        self.no_color = bool(no_color)
        self._ensure_utf8()

    @staticmethod
    def _ensure_utf8() -> None:
        """Braille/box characters must not crash on a cp1252 Windows console."""
        reconfigure = getattr(sys.stdout, "reconfigure", None)
        if reconfigure is None:
            return
        encoding = (sys.stdout.encoding or "").lower().replace("-", "")
        if encoding == "utf8":
            return
        try:
            reconfigure(encoding="utf-8", errors="replace")
        except (OSError, ValueError):
            pass

    def _animated(self) -> bool:
        if self.json or self.quiet or self.no_color:
            return False
        return not (_env_flag("NO_COLOR") or _env_flag("CI"))

    def _paint(self, text: str, color: str) -> str:
        if not self._animated():
            return text
        return f"{color}{text}{RESET}"

    @staticmethod
    def _echo(text: str) -> None:
        print(text, flush=True)

    def header(self, title: str) -> None:
        if self.quiet:
            return
        width = max(len(title) + 16, 40)
        rule = "─" * width
        label = f"  LATCH  ·  {title}"
        self._echo(self._paint(f"  ╭{rule}╮", PURPLE))
        self._echo(self._paint("  │" + label.ljust(width) + "│", LILAC))
        self._echo(self._paint(f"  ╰{rule}╯", PURPLE))

    @contextlib.contextmanager
    def spinner(self, text: str):
        """Show a Braille spinner while the wrapped block runs."""
        state = {"text": text}
        if not self._animated() or self.quiet:
            yield _SpinnerHandle(text, state)
            return
        stop = threading.Event()

        def loop() -> None:
            index = 0
            while not stop.is_set():
                line = f"  {FRAMES[index % len(FRAMES)]} {state['text']}"
                sys.stdout.write("\r" + self._paint(line, LILAC))
                sys.stdout.flush()
                index += 1
                stop.wait(SPINNER_INTERVAL)

        worker = threading.Thread(target=loop, name="redteam-spinner", daemon=True)
        worker.start()
        try:
            yield _SpinnerHandle(text, state)
        finally:
            stop.set()
            worker.join(timeout=1.0)
            sys.stdout.write("\r" + " " * (len(state["text"]) + 6) + "\r")
            sys.stdout.flush()

    def progress(self, total: int, label: str) -> _Progress:
        """Return a progress tracker; call update(n)/step() or use as a context."""
        return _Progress(self, total, label)

    def ok(self, msg: str) -> None:
        if self.quiet:
            return
        self._echo(self._paint(f"  {SUCCESS_MARK} {msg}", LILAC))

    def fail(self, msg: str) -> None:
        if self.quiet:
            return
        self._echo(self._paint(f"  ✗ {msg}", RED))

    def skip(self, msg: str, reason: str) -> None:
        if self.quiet:
            return
        self._echo(self._paint(f"  ⊘ {msg} — {reason}", PURPLE))

    def finish(self, results) -> None:
        counts = {"pass": 0, "fail": 0, "skip": 0}
        for result in results:
            status = str(getattr(result, "status", "")).lower()
            if status in counts:
                counts[status] += 1
        line = (
            f"  RESULT: {counts['pass']} pass · {counts['fail']} fail"
            f" · {counts['skip']} skip"
        )
        self._echo(self._paint(line, LILAC) if self._animated() else line)


def base_parser(description: str) -> argparse.ArgumentParser:
    """Shared argparse factory implementing the suite's flag contract."""
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument("--json", action="store_true", help="machine-readable output; no animation or colour")
    parser.add_argument("--quiet", action="store_true", help="print only the final result line")
    parser.add_argument("--no-color", action="store_true", help="disable ANSI colour and animation")
    parser.add_argument("--harness", default=None, help="path to the optional redteam-harness executable")
    parser.add_argument(
        "--timeout",
        type=float,
        default=DEFAULT_TIMEOUT_S,
        help="per-command timeout in seconds (build/Rust stages use at least 300)",
    )
    return parser
