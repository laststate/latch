# Red-team simulations

> **not hardware-tested** — every hardware-like scenario below is a deterministic
> host model. No flashing, resets, fault injection, serial capture, network
> posting, production keys or captured memory was involved. The `report.json`
> payload sets `not_hardware_tested: true` and the generated `report.md` repeats
> this disclaimer.

The suite lives in `tools/redteam/`. It uses only the Python standard library
(Python 3.10+) and an optional C harness built from checked-in source. It adds no
dependencies and changes no build gate: a missing tool or harness yields an
explicit `SKIP`, never a synthetic `PASS`.

## Run everything

From the repository root:

```sh
python tools/redteam/run_all.py --json
```

`run_all.py` runs the whole-project check, the five host-model simulators
(LEP, crypto, replay, storage, transport) and the fault-model stage in parallel.
Their results are collected and reported in that fixed order, so the reports
have a stable layout; see
[Parallel workers and console output](#parallel-workers-and-console-output).
It writes `tools/redteam/report.json` and `tools/redteam/report.md` on
every run and prints exactly one JSON object on stdout in `--json` mode. The
process exits `0` when no scenario has status `FAIL`, and `1` otherwise; `SKIP`
does not affect the exit code. An explicit `--harness` path that does not exist
is a usage error: it records `FAIL` and exits `2` instead of reporting a green
all-`SKIP` run.

### Regression dependencies

These cases assert production fixes, so a clean checkout must contain them:
`lep/null-workspace-encrypted` requires the NULL-workspace guard in
`ls_envelope_visit_secure()` and `ls_envelope_visit_secure_replay()` to return
`LS_EINVAL`; `powerfail-seal-cfsr` requires promotion to report
`fault_address == 0` rather than copying CFSR into an address field; and
`spool-cap-rejection` requires the compile-time check that
`LS_MAX_EVENT_SIZE` fits the 16-bit spool record length. Do not relax the
expected tokens when a fix is missing — land the fix instead.

The optional harness is discovered automatically. `run_all.py` uses only
`build/redteam`: it keeps an existing tree (including a Windows Visual Studio
tree), otherwise configures `build/redteam` with the platform's default CMake
generator and `-DLS_BUILD_REDTEAM=ON`. It never configures `build/host-debug`.
If no harness or usable build exists, scenarios `SKIP` with the exact error.
A harness can be pinned explicitly with `--harness` or the
`LATCH_REDTEAM_HARNESS` environment variable.

## Run one script

Each simulator and the whole-project check is independently executable and
accepts the same flags:

```sh
python tools/redteam/check_project.py --json
python tools/redteam/sim_lep.py --json
python tools/redteam/sim_crypto.py --json
python tools/redteam/sim_replay.py --json
python tools/redteam/sim_storage.py --json
python tools/redteam/sim_transport.py --json
python tools/redteam/sim_faults.py --json
```

Each prints one JSON object with `results` and `summary` under `--json` and
exits `1` only when it records a `FAIL`.

## Flags

| Flag | Meaning |
| --- | --- |
| `--json` | Machine-readable output: one JSON object, no animation or colour. |
| `--quiet` | Print only the final result line. |
| `--no-color` | Disable ANSI colour and animation. |
| `--harness PATH` | Use this `redteam-harness` executable instead of discovering one; a missing path is a `FAIL` usage error. |
| `--timeout SECONDS` | Per-command timeout, default `30`; cold builds, packaging and Rust stages use at least `300`. |
| `--workers N` | Set the number of parallel stage workers; default is adaptive (2–6 by CPU/memory). |
| `--strict` | Release gate: exit non-zero if any scenario is `SKIP`, even with no `FAIL`. |
| `--verbose` | Print a final per-scenario table (`scenario`, `status`, `detail`, `elapsed_ms`); suppressed with `--json` and with `--quiet` (`--quiet` wins). |

## Parallel workers and console output

`run_all.py` runs the whole-project check **first** as a barrier, then
dispatches the six read-only scenario stages in parallel through a bounded
`ThreadPoolExecutor`. The barrier prevents a rebuild of `build/redteam` from
racing the harness executable (ETXTBSY on Linux, locked `.exe` on Windows).
The default worker count is adaptive:
`min(6, max(2, cpu_count // 2))`, capped at `2` when less than 512 MiB of
memory is available, so it stays in the range **2–6 threads**. Pass
`--workers N` to override it (`N` is clamped to at least 1). Stages may finish
in any order, but results are reassembled in the fixed stage order before the
reports are written, so `report.json` and `report.md` do not change shape. An
exception in one stage is recorded as a `FAIL` for that stage and does not hide
its siblings.

While stages run, an interactive terminal keeps one live status line with a
Braille spinner frame, how many workers finished, each active worker's case
counter, elapsed time and an `ETA` estimate. The line is rewritten with a bare
carriage return — it never moves the cursor up, erases a line, or saves/restores
it, so it also works in legacy Windows consoles. When a stage finishes, its row
is appended as a permanent line labelled `<stage>-worker` (for example
`lep-worker`), ending with `◆` for `PASS`, `✗` for `FAIL` or `⊘` for `SKIP`.
The worker labels are a **visual metaphor: they are not AI subagents**. They
are Python threads running the same deterministic host-model code as a
single-worker run; no model, agent or external service is involved, and no
scenario gains authority from the animation.

The counter is the number of scenario result lines observed so far, not the
number of worker rows. When a stage publishes an expected scenario count (from
its checked-in scenario definitions) the row shows `n/total` and an `ETA` based
on measured throughput. When no total is published, the row honestly shows
`n done` and `ETA --`; it never substitutes the stage count for the case count.
An explicit `case n/m` marker in a detail is still recognised as a counter;
other fractions in a detail are not.

The host model cannot silently drift from the C headers: a unit test parses
`include/laststate/envelope.h` and `include/laststate/config.h` and asserts the
known flags (`LS_ENVELOPE_TRUNCATED` included), the highest assigned TLV and
`LS_MAX_EVENT_SIZE` match the Python constants. The LEP matrix exercises the
`TRUNCATED` flag and a genuinely oversized envelope (not only a forged length);
the replay matrix covers the exact 63/64-slot window boundaries and documents
that in-window reordering is accepted by design; the transport matrix includes
a forged LSAK to pin the unauthenticated-ACK threat boundary in a test.

`--verbose` adds a final table with one row per scenario giving `scenario`,
`status`, `detail` and `elapsed_ms`. It is ignored under `--json`, where stdout
remains exactly one JSON object, and under `--quiet`, which prints only the
final result line.

Output is deliberately benign when nobody is watching: only the `\r` live
status line is ever redrawn, and only on an interactive TTY with animation
enabled. Non-TTY streams (pipes, logs, CI) receive one plain final line per
worker without control codes. `--json`, `--quiet`, `--no-color`, `CI` and `NO_COLOR`
all suppress animation and ANSI colour; `--json` additionally suppresses the
header, worker board and final summary so its single JSON object is unmodified.
These presentation choices do not affect exit codes or status semantics.

## Status semantics

| Status | Meaning |
| --- | --- |
| `PASS` | The real command succeeded or the C API returned the expected result token. |
| `FAIL` | An unexpected token, command failure or timeout. A `FAIL` drives a nonzero exit. |
| `SKIP` | A tool, harness, artifact or board input was unavailable; the reason is recorded verbatim. A `SKIP` is never counted as a `PASS`. |

Scenario names and expected tokens are fixed in the Python host models and
checked independently of the C harness, so the two cannot drift together
unnoticed.

## Host-model limits

These simulations exercise parsing, framing, integrity and recovery logic on a
host. They are **not** evidence for a board, SDK revision, toolchain, timing
budget, power-supply behaviour or an independent security audit. An encrypted or
authenticated case uses test-only keys built inside the harness; no production
key material crosses into Python. Fault scenarios describe expected CPU fault
behaviour from host models rather than injecting faults into hardware. Every
hardware-like result therefore remains `not hardware-tested`, and CI treats the
suite as a regression check, not a qualification gate. See
[AGENT.md](../AGENT.md) for the project's hardware-evidence rule.

## CI

[redteam.yml](../.github/workflows/redteam.yml) runs the single `--json` command
with `--timeout 300` on one Ubuntu job and one Windows MSVC job using Python 3.13.
The Windows job
initializes the MSVC x64 developer environment with `vswhere.exe` and
`vcvarsall.bat` before running the suite, so the optional C harness is genuinely
compiled with MSVC instead of being skipped. Both jobs then assert that
`report.json` records a harness and that at least one harness-backed scenario
returned `PASS`; a job whose harness scenarios are all `SKIP` fails instead of
passing vacuously. The workflow does not change any existing workflow or gate.
When a job fails, it uploads exactly `tools/redteam/report.json` and
`tools/redteam/report.md` as job artifacts. No Windows-only paths are assumed:
artifact paths are repository-relative and the harness is discovered by
`run_all.py` at runtime.
