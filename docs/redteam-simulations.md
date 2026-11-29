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

`run_all.py` runs the whole-project check, then the five host-model simulators
(LEP, crypto, replay, storage, transport) and the fault-model stage, in a fixed
order. It writes `tools/redteam/report.json` and `tools/redteam/report.md` on
every run and prints exactly one JSON object on stdout in `--json` mode. The
process exits `0` when no scenario has status `FAIL`, and `1` otherwise; `SKIP`
does not affect the exit code.

The optional harness is discovered automatically. Where CMake presets work,
`run_all.py` configures and builds the `host-debug` preset and takes the harness
from that tree; otherwise it falls back to `build/redteam` with
`-DLS_BUILD_REDTEAM=ON`. A harness can be pinned explicitly with `--harness` or
the `LATCH_REDTEAM_HARNESS` environment variable.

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
| `--harness PATH` | Use this `redteam-harness` executable instead of discovering one. |
| `--timeout SECONDS` | Per-command timeout, default `30`. |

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
on one Ubuntu job and one Windows MSVC job using Python 3.13. The Windows job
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
