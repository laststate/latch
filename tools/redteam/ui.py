# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/ui.py
#
# Zero-dependency console UI: Latch-card header, worker board, Braille spinner,
# progress bar with rate/ETA and result lines. Cursor codes are emitted only
# on an interactive stream with animation enabled; --json, --quiet, --no-color,
# CI and NO_COLOR suppress them. UI(stream=..., force_render=True) is the
# deterministic test seam.
#
# Heap-free, bounded, deterministic.

from __future__ import annotations

import argparse
import contextlib
import os
import re
import shutil
import sys
import threading
import time
from collections.abc import Sequence

FRAMES = ("◜", "◠", "◝", "◞", "◡", "◟")
PURPLE = "\x1b[38;2;119;87;247m"   # #7757F7
LILAC = "\x1b[38;2;208;123;250m"   # #D07BFA
RED = "\x1b[38;2;255;105;105m"
RESET = "\x1b[0m"
# docs/assets/latch-card.svg identity: keep the console in the same palette.
PRIMARY = "\x1b[38;2;245;245;245m"     # #F5F5F5
SECONDARY = "\x1b[38;2;232;232;232m"   # #E8E8E8
MUTED = "\x1b[38;2;139;139;139m"       # #8B8B8B
RULE = "\x1b[38;2;46;46;46m"           # #2E2E2E
ACCENT_FROM = (109, 74, 255)            # #6D4AFF
ACCENT_TO = (167, 139, 250)             # #A78BFA
HIGHLIGHT = "\x1b[38;2;196;181;253m"   # #C4B5FD
BOLD = "\x1b[1m"
SUCCESS_MARK = "◆"
UNKNOWN_MARK = "?"
# Only an explicit 'case 3/13' marker is a counter; incidental fractions in a
# scenario detail (for example '3/4 of samples') are not.
_CASE_RE = re.compile(r"\bcase\s+(\d+)\s*/\s*(\d+)\b", re.IGNORECASE)
_ANSI_RE = re.compile(r"\x1b\[[0-9;]*[A-Za-z]|\x1b[78]")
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
        if pages < 0 or page_size < 0:  # SC_AVPHYS_PAGES can be -1 (unknown)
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


def _gradient(text: str, start: tuple[int, int, int], end: tuple[int, int, int],
              enabled: bool = True) -> str:
    """Return a short truecolor gradient rule, or plain text when disabled."""
    if not enabled or len(text) < 2:
        return text
    last = len(text) - 1
    parts = []
    for index, char in enumerate(text):
        mix = index / last
        rgb = tuple(round(a + (b - a) * mix) for a, b in zip(start, end))
        parts.append(f"\x1b[38;2;{rgb[0]};{rgb[1]};{rgb[2]}m{char}")
    return "".join(parts) + RESET


def _split_counter(detail: str) -> tuple[str, str, int | None]:
    """Pull an explicit 'case 3/13' counter out of a detail, if present."""
    match = _CASE_RE.search(detail)
    if match is None:
        return detail, "", None
    counter = f"{match.group(1)}/{match.group(2)}"
    lead = detail[:match.start()].rstrip(" ·:-")
    tail = detail[match.end():].lstrip(" ·:-")
    return " · ".join(part for part in (lead, tail) if part), counter, int(match.group(2))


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
            self.ui._write("\n")
            self.ui._flush()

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
        self.ui._write("\r" + self.ui._paint(line, PURPLE))
        self.ui._flush()


class _Board:
    """One reserved terminal line per worker, redrawn in place when interactive.

    Cursor codes are never emitted on a non-interactive stream; such a stream
    receives one plain final line per row when the board closes.
    """

    def __init__(self, ui: "UI", total: int, labels: Sequence[str]):
        self.ui = ui
        self.total = max(0, int(total))
        self.labels = [str(label) for label in labels]
        self._lock = threading.Lock()
        self._rows: list[dict] = [
            {
                "frame": FRAMES[0],
                "detail": "",
                "done": False,
                "count": 0,          # scenario result lines observed (ok/fail/skip)
                "expected": None,    # per-stage scenario total, when published
                "started": time.monotonic(),
                "status": "",
            }
            for _ in self.labels
        ]
        self._drawn = False
        self._closed = False
        self._stop = None
        self._ticker = None
        self._live_width = 0
        self._printed: set[int] = set()

    def __enter__(self) -> "_Board":
        with self._lock:
            if self.ui._interactive() and self._rows and not self._drawn:
                # Streaming mode: one live status line with \r, no cursor-up,
                # no save/restore, no blank lines to reserve. Legacy Windows
                # consoles handle this everywhere.
                self._drawn = True
                self._live_width = 0
                self._printed: set[int] = set()
        if self._drawn:
            # Keep Braille frames, elapsed time and ETA alive while a stage is
            # busy and emits no log lines; result callbacks alone are too rare.
            self._stop = threading.Event()
            self._ticker = threading.Thread(
                target=self._tick, name="redteam-board", daemon=True)
            self._ticker.start()
        return self

    def _tick(self) -> None:
        stop = self._stop
        while stop is not None and not stop.wait(SPINNER_INTERVAL):
            with self._lock:
                if self._closed or not self._drawn:
                    return
                self._draw_locked()

    def __exit__(self, *exc) -> bool:
        self.close()
        return False

    def start(self, index: int) -> None:
        self._set(index, frame=FRAMES[0], detail="", done=False, count=0,
                  status="", started=time.monotonic())

    def update(self, index: int, detail: str) -> None:
        self._set(index, detail=str(detail))

    def result(self, index: int, detail: str) -> None:
        """Record one scenario result line and advance the row's live count."""
        with self._lock:
            if self._closed or not 0 <= index < len(self._rows):
                return
            row = self._rows[index]
            row["detail"] = str(detail)
            row["count"] += 1
            if self.ui._interactive() and self._drawn:
                self._draw_locked()

    def set_expected(self, index: int, total: int | None) -> None:
        """Publish the known per-stage scenario total, or None when unknown."""
        with self._lock:
            if self._closed or not 0 <= index < len(self._rows):
                return
            self._rows[index]["expected"] = max(0, int(total)) if total is not None else None
            if self.ui._interactive() and self._drawn:
                self._draw_locked()

    def _clear_live_locked(self) -> None:
        if self._live_width:
            self.ui._write("\r" + " " * self._live_width + "\r")
            self._live_width = 0

    def finish(self, index: int, status: str, detail: str) -> None:
        with self._lock:
            if self._closed or not 0 <= index < len(self._rows):
                return
            self._rows[index].update(detail=str(detail), status=str(status).upper(), done=True)
            if self.ui._interactive() and self._drawn:
                # Completed stages become permanent, append-only lines. Only
                # the single live status line is ever rewritten with \r.
                self._clear_live_locked()
                self.ui._write(self._line(index, self._rows[index], colored=True) + "\n")
                self.ui._flush()
                self._printed.add(index)

    def close(self) -> None:
        with self._lock:
            if self._closed:
                return
            self._closed = True
            stop, ticker = self._stop, self._ticker
        # Never join while holding the lock: the ticker needs it to redraw.
        if stop is not None:
            stop.set()
        if ticker is not None:
            ticker.join(timeout=1.0)
        with self._lock:
            if self.ui.json or self.ui.quiet:
                return
            if self.ui._interactive() and self._drawn:
                self._clear_live_locked()
                for index, row in enumerate(self._rows):
                    if index not in self._printed:
                        self.ui._write(self._line(index, row, colored=True) + "\n")
                self.ui._flush()
            else:
                for line in self._lines_locked():
                    self.ui._write(line + "\n")
                self.ui._flush()

    def _set(self, index: int, **changes) -> None:
        with self._lock:
            if self._closed or not 0 <= index < len(self._rows):
                return
            self._rows[index].update(changes)
            if self.ui._interactive() and self._drawn:
                self._draw_locked()

    def _mark(self, row: dict) -> str:
        if row["done"]:
            return {"PASS": SUCCESS_MARK, "FAIL": "✗", "SKIP": "⊘"}.get(
                row["status"], UNKNOWN_MARK)
        elapsed = max(0.0, time.monotonic() - row["started"])
        row["frame"] = FRAMES[int(elapsed / SPINNER_INTERVAL) % len(FRAMES)]
        return row["frame"]

    def _line(self, index: int, row: dict, *, colored: bool) -> str:
        mark = self._mark(row)
        # A row must fit on one screen line: wrapping breaks the cursor-up
        # accounting used by the redraw. Clip the volatile detail, never the
        # fixed counter/ETA tail that carries the useful status.
        columns = shutil.get_terminal_size(fallback=(100, 24)).columns
        limit = max(12, columns - 60)
        raw_detail = str(row["detail"])
        if len(raw_detail) > limit:
            raw_detail = raw_detail[: max(0, limit - 1)] + "…"
        detail, explicit_counter, target = _split_counter(raw_detail)
        label = self.labels[index]
        if not label.endswith("-worker"):
            label += "-worker"
        count = int(row["count"])
        expected = row["expected"]
        observed = count
        if explicit_counter:
            observed = max(count, int(explicit_counter.split("/", 1)[0]))
        if explicit_counter:
            counter = explicit_counter
        elif expected and count <= expected:
            counter = f"{count}/{expected}"
        else:
            # No trustworthy total: report only what was actually observed.
            counter = f"{count} done"
        if target is None and expected and count <= expected:
            target = expected
        elapsed = max(0.0, time.monotonic() - row["started"])
        live_eta = bool(target and target > observed and observed > 0 and elapsed > 0.05)
        eta = (target - observed) * elapsed / observed if live_eta else 0.0
        elapsed_text = fmt_duration(elapsed * 1000)
        eta_text = f"ETA {fmt_duration(eta * 1000)}" if live_eta else "ETA --"
        status = f" · {row['status']}" if row["done"] and row["status"] else ""
        if not colored:
            return (f"  {mark} {label} · {detail or 'running'} · {counter} · "
                    f"{elapsed_text} · {eta_text}{status}")
        mark_color = (RED if row["status"] == "FAIL" else
                      PURPLE if row["status"] == "SKIP" else HIGHLIGHT)
        return (f"  {self.ui._paint(mark, mark_color)} {self.ui._paint(label, PRIMARY)}"
                f" · {self.ui._paint(detail or 'running', MUTED)} · {counter}"
                f" · {elapsed_text} · {eta_text}"
                + (f" · {self.ui._paint(row['status'], mark_color)}" if status else ""))

    def _lines_locked(self, *, colored: bool = False) -> list[str]:
        return [self._line(index, row, colored=colored)
                for index, row in enumerate(self._rows)]

    def _draw_locked(self) -> None:
        """Rewrite ONE live status line with \\r; never move the cursor up.

        Completed stages are appended as permanent lines by finish(). This
        mode works even in legacy Windows consoles that ignore cursor-up,
        erase-line or save/restore control sequences.
        """
        if not self._rows:
            return
        elapsed = max(0.0, time.monotonic() - self._rows[0]["started"])
        frame = FRAMES[int(elapsed / SPINNER_INTERVAL) % len(FRAMES)]
        done = sum(1 for row in self._rows if row["done"])
        parts = [f"{done}/{len(self._rows)} workers"]
        for index, row in enumerate(self._rows):
            if row["done"]:
                continue
            label = self.labels[index]
            if not label.endswith("-worker"):
                label += "-worker"
            counter = (f"{row['count']}/{row['expected']}" if row["expected"]
                       else f"{row['count']} done")
            parts.append(f"{label} {counter}")
        plain = f"  {frame} " + " · ".join(parts) + f" · {fmt_duration(elapsed * 1000)}"
        columns = max(20, shutil.get_terminal_size(fallback=(100, 24)).columns - 1)
        if len(plain) > columns:
            plain = plain[: columns - 1] + "…"
        pad = " " * max(0, self._live_width - len(plain))
        self.ui._write("\r" + plain + pad + "\r")
        self._live_width = len(plain)
        self.ui._flush()


class _RowHandle:
    """Inert spinner/progress handle; every update lands on one board row."""

    def __init__(self, board: _Board, index: int, text: str = "", total: int = 0):
        self.board = board
        self.index = index
        self.text = text
        self.total = max(0, int(total))
        self.current = 0
        self.json = bool(board.ui.json)

    def update(self, text: str | int | None = None) -> None:
        if text is None:
            self.current += 1
        elif isinstance(text, int) and not isinstance(text, bool):
            # Match _Progress.update(n): an explicit number sets the counter.
            # bool is an int subclass but is text here, never a case count.
            self.current = min(max(int(text), 0), self.total)
        else:
            self.text = str(text)
        detail = self.text
        if self.total:
            detail = f"{detail} · {self.current}/{self.total}".strip()
        self.board.update(self.index, detail)

    set_text = update
    step = update
    __call__ = update

    def close(self) -> None:
        return None

    def __enter__(self) -> "_RowHandle":
        return self

    def __exit__(self, *exc) -> bool:
        return False


class RowUI:
    """Stage-facing UI surface bound to one board row.

    Stages keep their own header/finish chrome, so those calls are no-ops and
    only the per-case detail is routed into the board.
    """

    def __init__(self, board: _Board, index: int, base: UI):
        self.board = board
        self.index = index
        self.base = base
        self.json = bool(base.json)

    def header(self, *args, **kwargs) -> None:
        return None

    def finish(self, *args, **kwargs) -> None:
        return None

    def ok(self, msg: str) -> None:
        self.board.result(self.index, msg)

    def fail(self, msg: str) -> None:
        self.board.result(self.index, msg)

    def skip(self, msg: str, reason: str = "") -> None:
        detail = f"{msg} — {reason}" if reason else msg
        self.board.result(self.index, detail)

    def spinner(self, text: str = "") -> _RowHandle:
        if text:
            self.board.update(self.index, text)
        return _RowHandle(self.board, self.index, text)

    def progress(self, total: int = 0, label: str = "") -> _RowHandle:
        return _RowHandle(self.board, self.index, label, total=total)


class UI:
    """Console output surface shared by every red-team script."""

    def __init__(self, json: bool = False, quiet: bool = False, no_color: bool = False,
                 stream=None, force_render: bool = False):
        self.json = bool(json)
        self.quiet = bool(quiet)
        self.no_color = bool(no_color)
        self._stream = stream
        self.force_render = bool(force_render)
        self._ensure_utf8()

    @property
    def stream(self):
        """Resolve lazily so redirect_stdout() after construction still works."""
        return sys.stdout if self._stream is None else self._stream

    def _ensure_utf8(self) -> None:
        """Braille/box characters must not crash on a cp1252 Windows console."""
        reconfigure = getattr(self.stream, "reconfigure", None)
        if reconfigure is None:
            return
        encoding = (getattr(self.stream, "encoding", "") or "").lower().replace("-", "")
        if encoding == "utf8":
            return
        try:
            reconfigure(encoding="utf-8", errors="replace")
        except (OSError, ValueError):
            pass

    def _write(self, text: str) -> None:
        self.stream.write(text)

    def _flush(self) -> None:
        flush = getattr(self.stream, "flush", None)
        if flush is not None:
            flush()

    def _interactive(self) -> bool:
        """Cursor codes need animation and a real terminal, or test injection."""
        if not self._animated():
            return False
        if self.force_render:
            return True
        return bool(getattr(self.stream, "isatty", lambda: False)())

    def _animated(self) -> bool:
        if self.json or self.quiet or self.no_color:
            return False
        return not (_env_flag("NO_COLOR") or _env_flag("CI"))

    def _paint(self, text: str, color: str) -> str:
        if not self._animated():
            return text
        return f"{color}{text}{RESET}"

    def _echo(self, text: str) -> None:
        self._write(text + "\n")
        self._flush()

    def header(self, title: str) -> None:
        """Static Latch-card header; quiet/json suppress it entirely."""
        if self.quiet or self.json:
            return
        animated = self._animated()
        separator = self._paint("─", RULE)
        pipeline = f" {separator} ".join(
            self._paint(node, HIGHLIGHT if node == "REBOOT" else MUTED)
            for node in ("FAULT", "RETAIN", "REBOOT", "SPOOL", "SEND")
        )
        lines = [
            "  " + self._paint("LAST STATE / LATCH", MUTED),
            "  " + self._paint("Latch", BOLD + PRIMARY) + "  "
            + _gradient("━━━━━━", ACCENT_FROM, ACCENT_TO, animated),
            "  " + self._paint("Crash evidence that survives reboot", SECONDARY),
            "  " + self._paint(title, MUTED) if title else "",
            "  " + self._paint("C11 / LEP v1 / Apache-2.0", MUTED),
            "  " + pipeline,
        ]
        for line in lines:
            if line:
                self._echo(line)

    def board(self, total: int, labels: Sequence[str]) -> _Board:
        """Return a worker board context manager with one row per label."""
        return _Board(self, total, labels)

    @contextlib.contextmanager
    def spinner(self, text: str):
        """Show a Braille spinner while the wrapped block runs."""
        state = {"text": text}
        if not self._animated() or self.quiet:
            yield _SpinnerHandle(text, state)
            return
        stop = threading.Event()
        stream = self.stream

        def loop() -> None:
            index = 0
            while not stop.is_set():
                line = f"  {FRAMES[index % len(FRAMES)]} {state['text']}"
                stream.write("\r" + self._paint(line, LILAC))
                stream.flush()
                index += 1
                stop.wait(SPINNER_INTERVAL)

        worker = threading.Thread(target=loop, name="redteam-spinner", daemon=True)
        worker.start()
        try:
            yield _SpinnerHandle(text, state)
        finally:
            stop.set()
            worker.join(timeout=1.0)
            stream.write("\r" + " " * (len(state["text"]) + 6) + "\r")
            stream.flush()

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
