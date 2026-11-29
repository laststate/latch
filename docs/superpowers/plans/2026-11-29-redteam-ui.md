# Red-team UI Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the colliding red-team progress bar with an adaptive parallel worker board: Braille rows with elapsed/ETA/verbose detail, `◆` completion, real thread parallelism scaled to the machine, and unchanged report/JSON semantics.

**Architecture:** `ui.py` gains `adaptive_workers()`, a `UI.board()` context manager that reserves one terminal row per worker and redraws with ANSI cursor control only on a TTY, and a `RowUI` adapter that turns each stage's `ok/fail/skip` output into its row's detail while swallowing `header/finish`. `run_all.py` dispatches the seven stages through a `ThreadPoolExecutor`, collects results by future, and flattens them in original stage order.

**Tech Stack:** Python 3.10+ stdlib only (`concurrent.futures`, `ctypes`, `os.sysconf`), no new dependencies.

**Spec:** `docs/superpowers/specs/2026-11-29-redteam-ui-design.md`

## Global Constraints

- Python 3.10+ standard library only; no third-party packages, no network, no device access.
- Worker names are a visual metaphor; docs must state they are not AI subagents.
- `max_workers = clamp(os.cpu_count() // 2, 2, 6)`; lower to 2 when available memory is under ~512 MiB. POSIX uses `os.sysconf("SC_AVPHYS_PAGES")`; Windows uses `ctypes` `GlobalMemoryStatusEx`.
- Animation uses Braille frames `◜◠◝◞◡◟` and `◆` success mark.
- Palette comes from `docs/assets/latch-card.svg`: primary `#F5F5F5`, secondary `#E8E8E8`, muted `#8B8B8B`, rules `#1F1F1F`/`#2E2E2E`, accent gradient `#6D4AFF → #A78BFA`, highlight `#C4B5FD`, deep accent `#4C3A8F`.
- `UI.header()` renders a card-style static header (no rounded `╭─╮` box): `LAST STATE / LATCH`, a bold `Latch` wordmark, a short gradient rule, `Crash evidence that survives reboot`, `C11 / LEP v1 / Apache-2.0`, and `FAULT ─ RETAIN ─ REBOOT ─ SPOOL ─ SEND`.
- ANSI cursor codes are emitted ONLY when `sys.stdout.isatty()` and animation is enabled (`--json`, `--quiet`, `--no-color`, `CI`, `NO_COLOR` all disable it). Non-TTY output must be plain lines.
- `--json` stdout remains exactly one JSON object; report order unchanged; exit 0 only when `fail == 0`; SKIP reasons unchanged.
- Stage modules (`check_project.py`, `sim_*.py`) are NOT modified.
- Root `AGENT.md` and scoped `AGENTS.md` apply; stage only task-owned files; never stage `.superpowers/`, `build/`, generated reports, or pre-existing uncommitted user work.

## Review Focus

1. A non-TTY or `--json` run must never emit ANSI cursor codes, or logs/CI break — pinned by Task 2's `test_board_non_tty_emits_no_cursor_codes`.
2. Concurrent writers must not pollute `--json` stdout, or the machine-readable contract breaks — pinned by Task 4's `test_json_stdout_is_single_object_with_parallel_stages`.
3. Results must be ordered by stage, not by completion, or the report becomes nondeterministic — pinned by Task 4's `test_parallel_results_keep_stage_order`.
4. The adaptive cap must stay within 2–6 and honor low memory, or the suite can overload a small machine — pinned by Task 1's `test_adaptive_workers_bounds_and_memory`.
5. Swallowing `header()`/`finish()` must not lose result data, or the board silently drops evidence — pinned by Task 2's `test_row_ui_routes_results_and_swallows_chrome`.

---

### Task 1: Adaptive worker count

**Files:**
- Modify: `tools/redteam/ui.py`
- Test: `tools/redteam/test_redteam_tools.py`

**Interfaces:**
- Consumes: nothing new.
- Produces: `adaptive_workers() -> int` in `tools/redteam/ui.py`; `available_memory_bytes() -> int | None`.

- [ ] **Step 1: Write the failing test**

```python
def test_adaptive_workers_bounds_and_memory(self):
    with unittest.mock.patch("tools.redteam.ui.os.cpu_count", return_value=16), \
         unittest.mock.patch("tools.redteam.ui.available_memory_bytes", return_value=8 * 1024**3):
        self.assertEqual(adaptive_workers(), 6)
    with unittest.mock.patch("tools.redteam.ui.os.cpu_count", return_value=2), \
         unittest.mock.patch("tools.redteam.ui.available_memory_bytes", return_value=8 * 1024**3):
        self.assertEqual(adaptive_workers(), 2)
    with unittest.mock.patch("tools.redteam.ui.os.cpu_count", return_value=16), \
         unittest.mock.patch("tools.redteam.ui.available_memory_bytes", return_value=256 * 1024**2):
        self.assertEqual(adaptive_workers(), 2)
```

- [ ] **Step 2: Run the test and verify it fails**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: FAIL — `adaptive_workers` undefined.

- [ ] **Step 3: Implement both functions in `ui.py`**

`available_memory_bytes()` returns `os.sysconf("SC_AVPHYS_PAGES") * os.sysconf("SC_PAGE_SIZE")` on POSIX and `GlobalMemoryStatusEx.ullAvailPhys` via `ctypes` on Windows, else `None`. `adaptive_workers()` returns 2 when memory is not `None` and below `512 * 1024**2`; otherwise `min(6, max(2, (os.cpu_count() or 2) // 2))`.

- [ ] **Step 4: Run the test and verify it passes**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: PASS (new test green, no regressions).

- [ ] **Step 5: Commit**

```bash
git add tools/redteam/ui.py tools/redteam/test_redteam_tools.py
git commit -m "feat(redteam): add machine-adaptive worker count"
```

### Task 2: Worker board and RowUI adapter

**Files:**
- Modify: `tools/redteam/ui.py`
- Test: `tools/redteam/test_redteam_tools.py`

**Interfaces:**
- Consumes: `adaptive_workers()` from Task 1, existing `UI`, `FRAMES`, `SUCCESS_MARK`.
- Produces: `UI.board(total: int, labels: Sequence[str]) -> _Board` (context manager) with `start(index)`, `update(index, detail: str)`, `finish(index, status: str, detail: str)`, `close()`; `RowUI(board: _Board, index: int, base: UI)` exposing `header()`, `ok()`, `fail()`, `skip()`, `finish()`, `spinner()`, `progress()` with a `json` attribute; `UI(stream=...)` injectable output stream.

- [ ] **Step 1: Write failing tests**

```python
def test_board_non_tty_emits_no_cursor_codes(self):
    stream = io.StringIO()  # isatty() -> False
    ui = UI(stream=stream)
    with ui.board(2, ["lep", "crypto"]) as board:
        board.start(0); board.update(0, "case 1/13"); board.finish(0, "PASS", "ok")
    self.assertNotIn("\x1b[", stream.getvalue())

def test_row_ui_routes_results_and_swallows_chrome(self):
    stream = io.StringIO()
    ui = UI(stream=stream, force_render=True)
    with ui.board(1, ["lep"]) as board:
        row = RowUI(board, 0, ui)
        row.header("noise"); row.finish([])
        row.ok("bad magic: PASS")
        board.finish(0, "PASS", "bad magic: PASS")
    text = stream.getvalue()
    self.assertNotIn("noise", text)
    self.assertIn("bad magic: PASS", text)

def test_header_echoes_latch_card(self):
    stream = io.StringIO()
    ui = UI(stream=stream, force_render=True)
    ui.header("red-team simulations")
    text = stream.getvalue()
    for token in ("LAST STATE / LATCH", "Latch", "Crash evidence that survives reboot",
                  "C11 / LEP v1 / Apache-2.0", "FAULT", "RETAIN", "REBOOT", "SPOOL", "SEND"):
        self.assertIn(token, text)
    self.assertNotIn("╭", text)
```

- [ ] **Step 2: Run the tests and verify they fail**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: FAIL — `board`/`RowUI`/`stream` undefined.

- [ ] **Step 3: Implement the board and card-style header**

Rewrite `UI.header()` to print the card-style static header described in Global Constraints using truecolor escapes (no `╭─╮`); it is suppressed under `quiet`/`json` as today. Keep it bounded (at most 8 lines).

`UI.__init__` accepts optional `stream` (default `sys.stdout`) and `force_render: bool = False`. `_Board` reserves one line per label, stores per-row `{frame, detail, done, total, started, status}`, and redraws under a `threading.Lock`: save cursor `\x1b7`, move up `n` rows `\x1b[{n}A`, write `\r` + padded row `\x1b8`. Row format: `  ◜ lep-worker · bad magic · 3/13 · 1.2s · ETA 0.4s · PASS`. `finish()` sets status and `◆`/`✗`/`⊘`; `close()` leaves final rows. When not `isatty()` and not `force_render`, emit one plain final line per row with no cursor codes. `RowUI.header/finish` are no-ops; `ok/fail/skip` call `board.update(index, msg)`; `spinner()`/`progress()` return inert handles delegating to `board.update`.

- [ ] **Step 4: Run the tests and verify they pass**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: PASS, including both new tests.

- [ ] **Step 5: Commit**

```bash
git add tools/redteam/ui.py tools/redteam/test_redteam_tools.py
git commit -m "feat(redteam): add worker board and row adapter"
```

### Task 3: Parallel orchestrator

**Files:**
- Modify: `tools/redteam/run_all.py`
- Test: `tools/redteam/test_redteam_tools.py`

**Interfaces:**
- Consumes: `adaptive_workers()`, `UI.board()`, `RowUI` from Tasks 1–2; existing stage `run(...)` functions.
- Produces: `run_stages(ui, stages, workers: int) -> list[Result]`; `main(argv=None) -> int` gains `--verbose` and `--workers N`.

- [ ] **Step 1: Write failing tests**

Define `fake_stage(index, delay)` in the test module: it returns a callable
`(ui, harness, timeout_s) -> list[Result]` that sleeps `delay` and returns
`[Result(f"s{index}", "PASS", "")]`.

```python
def test_parallel_results_keep_stage_order(self):
    stages = [fake_stage(i, delay=(0.3 if i == 0 else 0.0)) for i in range(3)]
    results = run_stages(UI(stream=io.StringIO()), stages, workers=3)
    self.assertEqual([r.name for r in results], ["s0", "s1", "s2"])

def test_json_stdout_is_single_object_with_parallel_stages(self):
    # patch stage modules' run() to trivial PASS results, call main(["--json"]),
    # capture stdout, then json.loads(the_whole_stdout) and assert summary.fail == 0
```

- [ ] **Step 2: Run the tests and verify they fail**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: FAIL — `run_stages` undefined.

- [ ] **Step 3: Implement parallel dispatch in `run_all.py`**

`stages` is a list of `(label, callable)`, one per stage in the canonical order `check_project, lep, crypto, replay, storage, transport, faults`. `run_stages` creates a board with the stage labels, wraps each callable's `ui` in a `RowUI`, submits all to `ThreadPoolExecutor(max_workers=workers)`, collects `(index, results)` from futures, then flattens by index. `main` uses `adaptive_workers()` unless `--workers N` is given; under `--json`/`--quiet` the board emits plain lines only. Add `--verbose` to print a final table of every `Result` (name, status, detail, elapsed_ms) to stdout only when not `--json`.

- [ ] **Step 4: Run tests and the real suite**

Run:
```bash
python -m unittest tools.redteam.test_redteam_tools -v
python tools/redteam/run_all.py --json
python tools/redteam/run_all.py --verbose
```
Expected: tests PASS; `--json` is one valid object with `fail: 0`; verbose run shows worker rows and the final table; both runs exit 0.

- [ ] **Step 5: Commit**

```bash
git add tools/redteam/run_all.py tools/redteam/test_redteam_tools.py
git commit -m "feat(redteam): run stages in parallel worker pool"
```

### Task 4: Documentation and final verification

**Files:**
- Modify: `docs/redteam-simulations.md`
- Test: `tools/redteam/test_redteam_tools.py`

**Interfaces:**
- Consumes: all of the above.
- Produces: docs describing adaptive parallelism, worker labels as metaphor, `--verbose`, and non-TTY behaviour.

- [ ] **Step 1: Write a failing documentation test**

```python
def test_docs_explain_parallel_workers_and_metaphor(self):
    text = docs_path.read_text(encoding="utf-8")
    self.assertIn("not AI subagents", text)
    self.assertIn("--verbose", text)
    self.assertIn("parallel", text)
```

- [ ] **Step 2: Run the test and verify it fails**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: FAIL — text missing.

- [ ] **Step 3: Update docs**

Add a short section: adaptive 2–6 threads by CPU/memory, worker rows and Braille/ETA, `◆`/`✗`/`⊘` status, `--verbose` table, and a plain statement that worker labels are a visual metaphor and **not AI subagents**. Keep the existing `not hardware-tested` statement intact.

- [ ] **Step 4: Run full verification**

Run:
```bash
python -m unittest tools.redteam.test_redteam_tools -v
python tools/check_docs.py
python tools/redteam/run_all.py --json
ctest --test-dir build/redteam -C Debug --output-on-failure
```
Expected: all PASS; suite `fail: 0`; CTest 60/60.

- [ ] **Step 5: Commit**

```bash
git add docs/redteam-simulations.md tools/redteam/test_redteam_tools.py
git commit -m "docs(redteam): document parallel worker board"
```
