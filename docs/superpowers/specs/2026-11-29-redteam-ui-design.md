# Red-team UI — adaptive parallel workers (short design)

## Intent and why

The current `run_all.py` opens a `\r` progress bar while each stage calls
`ui.header()`/`ui.finish()` with plain `print()`, so lines collide (the user's
screenshot shows the `whole-project check` box on top of `0/7 · ETA 0ms`).
The user wants a professional CLI look like `../cli`, verbose live data,
Braille spinners with elapsed/ETA, and worker rows that feel like subagents
working — with **real** parallel execution adapted to the machine.

## Goals

- Replace the single progress bar with board of reserved terminal rows, one
  per worker, each showing `◜ worker · current case · n/total · elapsed · ETA · detail`,
  ending in `◆`.
- Execute the 7 stages concurrently via `ThreadPoolExecutor`, with
  `max_workers` adapted to CPU count and available memory: floor 2, ceiling 6.
- Keep verbose data: per-worker last detail line, plus a final per-Result table
  under `--verbose`.
- Preserve existing semantics exactly: expected-token PASS oracle, SKIP reasons,
  exit 0 only when `fail == 0`, report order unchanged, `--json` a single object.

## Non-goals

- Real AI subagents: worker names are a visual metaphor; docs say so.
- No new dependency (Python stdlib only), no change to CI gates or report schema.
- No change to security checks, expected tokens, or harness behaviour.

## Constraints

- `AGENT.md` and scoped `AGENTS.md` apply; stage only task-owned files.
- `--json`, `--quiet`, `CI`, `NO_COLOR` disable animation; non-TTY stdout must
  not emit ANSI cursor sequences.
- Tests must be deterministic with an injectable output stream.
- Visual identity comes from `docs/assets/latch-card.svg`, not the CLI rounded box: primary `#F5F5F5`, secondary `#E8E8E8`, muted `#8B8B8B`, rules `#1F1F1F`/`#2E2E2E`, accent gradient `#6D4AFF → #A78BFA`, highlight `#C4B5FD`, deep accent `#4C3A8F`, background `#070707` (terminal stays transparent).
- The static header echoes the card: `LAST STATE / LATCH` in muted monospace, a bold `Latch` wordmark, a short gradient accent rule, the tagline `Crash evidence that survives reboot`, the meta line `C11 / LEP v1 / Apache-2.0`, and a thin pipeline strip `FAULT ─ RETAIN ─ REBOOT ─ SPOOL ─ SEND` with the active node in `#C4B5FD`. No rounded `╭─╮` box.

## Approach chosen (A)

Adaptive thread pool + reserved-row board. Threads are correct here because
each stage already shells out to a subprocess; processes would add spawn and
pickle cost without isolation benefit.

Decisions made with the user:
- `max_workers = clamp(cpu_count // 2, 2, 6)`, lowered to 2 when available
  memory is under ~512 MiB. `os.cpu_count()` on all platforms; POSIX
  `os.sysconf("SC_AVPHYS_PAGES")`, Windows `ctypes` `GlobalMemoryStatusEx`.
- `UI.board(total, labels)` returns a context-managed board. Each worker gets
  one row; redraw uses `\x1b7` (save), `\x1b[{n}A` (move up), `\x1b8` (restore),
  only when `sys.stdout.isatty()` and animation is enabled. Otherwise the board
  emits one plain final line per stage (no cursor codes).
- Stages receive a small adapter so their `header()`/`finish()`/`ok()`/`fail()`/
  `skip()` calls update their own row instead of printing standalone lines.
- Results are collected by future and flattened in the original stage order,
  so `report.json`/`report.md` stay byte-compatible apart from content values.
- `--verbose` adds a final table with every `Result` (name, status, detail, ms).
- Worker labels are stage names (`check`, `lep`, `crypto`, `replay`, `storage`,
  `transport`, `faults`) with Braille frames and `◆` on completion.

Alternatives rejected: process pool (needless pickling/spawn cost), visual-only
sequential animation (contradicts the user's request for real parallelism).

## Files touched

`tools/redteam/ui.py`, `tools/redteam/run_all.py`,
`tools/redteam/test_redteam_tools.py`, `docs/redteam-simulations.md`.
The six stage modules stay UNCHANGED: they already accept a `UI`-like object,
and the new `RowUI` adapter swallows their `header()`/`finish()` calls while
routing their result lines into the worker row. This is a deliberate change
from the earlier file list — fewer files, smaller review surface.

## What is left to the builder

Exact frame table ordering, the final table column widths, and whether the
board auto-shrinks below 7 rows on a short terminal — these do not change the
architecture.
