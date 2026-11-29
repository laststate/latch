# Red-team simulation suite — design

Date: 2026-11-29

## Intent

Turn the one-off white-box red-team pass into a repeatable, permanent suite
inside Latch. It must (a) check the whole project, (b) simulate attacks and
host-modeled hardware faults, (c) be runnable one script at a time *and* all at
once, and (d) look and behave like the CLI experience the user liked — without
adding a Node/TypeScript runtime dependency to a heap-free C11 repository.

## Goals

- Separate, independently runnable scripts under `tools/redteam/`, one per
  surface, plus `run_all.py` that chains them.
- A shared zero-dependency UI module: Braille spinner, progress bar with
  rate/ETA, `◆` success mark, Latch ASCII header, brand-tone color,
  `NO_COLOR`/`CI` handling, `--json` and `--quiet` contracts mirroring
  `cli/src/ui/*` behaviour (reimplemented, not imported).
- Structured results: each scenario returns PASS/FAIL/SKIP with a reason; the
  orchestrator emits `tools/redteam/report.json` and a Markdown summary.
- Host simulation of: malformed LEP, crypto/tag/nonce/key-id/verify-only,
  replay windows, spool/storage/power-loss/torn writes/wear leveling, stream
  and LSAK framing, transport re-entrancy, and arch fault-frame decoding
  (Cortex-M, RISC-V, Xtensa, Linux signal) via the existing host tests.
- Project-wide checks invoked by `run_all.py`: `check_docs.py`,
  `check_test_vector.py`, `check_safety_c.py`, `check_public_api.py`,
  `check_project_readiness.py`, build + `ctest`, and a pinned-action/secret
  hygiene scan.
- Deterministic and bounded: fixed seeds, timeouts, no network, no device
  access, no production keys or captured memory.

## Non-goals

- No physical HIL: no flashing, resets, brownout rails, fault injection,
  serial capture, network posting or publication. Every hardware-like result
  is a host model and is labelled `not hardware-tested`.
- No new runtime dependency in firmware, no changes to the fault path, no
  LEP/public-ABI/format changes, no weakening of a check or crypto rule.
- No reimplementation of the runtime in Python: Python drives a small C
  harness that calls the real C APIs.
- No claim of audit, certification, side-channel evaluation or production
  qualification.

## Anti-goals

- A single opaque "all green" number that hides SKIPs or fabricated evidence.
- Copying the CLI's TypeScript UI or its brand assets into this repo.
- Turning the suite into a fuzz replacement: libFuzzer/ASan remain complementary
  and are reported as unavailable when they are.

## Constraints

- Root `AGENT.md` and scoped `AGENTS.md` in `tools/`, `tests/`, `src/`, `arch/`
  apply. Read before editing those directories.
- Follow `.editorconfig`; Python scripts get the SPDX header used by existing
  `tools/*.py`; C harness gets the same header style as `tools/latch_dump.c`.
- A regression test must accompany any production-code change. The suite
  itself is tooling, so its self-checks live in a small deterministic test.
- Never weaken a gate to obtain green; SKIP is explicit and visible.

## Approaches considered

- **A — Python scripts + shared zero-dep UI + small C harness (chosen).**
  Each surface is its own script; one `run_all.py` chains them; a CMake option
  builds a C harness that invokes the real public APIs with attacker-shaped
  byte inputs. Trade-off: a new build target, but no new language runtime and
  full fidelity to the C code under test.
- **B — Import the CLI's TypeScript UI package.** Identical animation, but
  couples a C11 embedded repo to Node and to another repo's release cycle.
  Rejected by the constraints.
- **C — Bash/PowerShell only.** No dependencies, but no structured report,
  inconsistent across Windows/Linux, and no rich spinner. Rejected.

## Design

### Layout

```
tools/redteam/
  ui.py            # colors, spinner, progress, header, ◆, --json/--quiet
  report.py        # Result(type, name, status, detail), JSON+Markdown writer
  runner.py        # subprocess with timeout, cwd, env, captured output
  sim_lep.py       # malformed envelope matrix
  sim_crypto.py    # AEAD/HMAC verify-only, nonce/key-id/tag cases
  sim_replay.py    # sequence window and duplicate/out-of-order cases
  sim_storage.py   # torn writes, power-loss fail points, wear/mirror, spool
  sim_transport.py # stream deframe, LSAK, re-entrancy
  sim_faults.py    # host-model arch frame/snapshot decoding via CTest
  check_project.py  # docs/vectors/safety/API/readiness + secret hygiene
  run_all.py        # orchestrator; --all is the default
  redteam_harness.c # C11 harness: lep|crypto|replay|storage|transport subcommands
```

Every script supports `--json`, `--quiet`, `--no-color`, `--harness <path>`
and `--timeout <seconds>`; all default to bounded, deterministic behaviour.

### C harness

`tools/redteam/redteam_harness.c` is added to CMake behind
`-DLS_BUILD_REDTEAM=ON` (default OFF), producing `redteam-harness`. It includes
`laststate/*` public headers and, where fault-injection hooks are required,
`src/core/internal.h` exactly as existing tests do. Subcommands read a binary
input file and print one line `STATUS <code>`; no secrets, no network. Keys are
fixed, clearly labelled test-only KAT material of the same kind already present
in `tests/test_crypto_vectors.c`.

### UI contract

- Spinner uses Braille frames and a brand purple (`#D07BFA`) with `◆` on success,
  matching the CLI's feel; `NO_COLOR`, `CI=true` and `--no-color` disable it.
- `--json` suppresses spinner/colour and prints one JSON object with
  `results[]`, `summary`, `skipped[]`, and `generated_at`; `--quiet` prints only
  the final line.
- Failures never reformat output to look successful; SKIP keeps its reason.

### Build discovery in `run_all.py`

1. Try `cmake --preset host-debug`, build, `ctest --preset host-debug`.
2. If the preset's generator/compiler is unavailable, probe for VS BuildTools
   + bundled Ninja and configure a temporary build directory outside the repo
   (or under `build/` which is generated and never committed).
3. If no toolchain exists, harness scenarios report `SKIP` with the exact
   reason; pure-Python project checks still run. No fake PASS.

### Report and exit codes

- `report.json`: `{"results":[...],"summary":{"pass":n,"fail":n,"skip":n},"generated_at":...}`
- `report.md`: table of scenario, status, detail; explicit `not hardware-tested`
  banner; list of unavailable tools.
- Exit 0 only when `fail == 0`; SKIP does not fail the run but is printed in the
  final line and in both reports.

### CI

Add `.github/workflows/redteam.yml` running `python tools/redteam/run_all.py
--json` on push/PR affecting C source, tools/redteam, or the workflow. It must
not relax any existing gate; on failure it uploads `report.json`/`report.md`
as artifacts.

### Tests for the tooling

`tools/redteam/test_redteam_tools.py` (stdlib `unittest`) verifies: UI honours
`--json`/`--no-color`, report schema and counts, a failing scenario yields a
non-zero exit, a skipped scenario is preserved, and input files are bounded.

## Decisions settled during builder check

These are the implementer's calls, recorded so a builder need not guess.

### PASS oracle

PASS means the real C API produced the **expected result for that case**, not
merely that the process survived. Each scenario declares an expected `ls_result_t`
(or a required state transition). A crash, a wrong acceptance, or a wrong
rejection code is FAIL. SKIP is reserved for unavailable toolchains or a case
that is explicitly not host-modelable — never for a case we chose not to assert.

### Concrete attack matrix (source of cases)

The cases come from the one-off white-box pass in this conversation and from
`tests/test_*.c`, not from imagination. They include: the four findings just
fixed (NULL workspace on encrypted visits, provider verify-only NULL contract,
Rust tag-free parser documentation, power-fail CFSR→fault_address mix-up,
oversized spool config), plus the documented gaps from the attack-surface map:
secure/replay decode not fuzzed, provider dispatch, key_id mismatch, nonce
reuse rejection, spool/boot-state/wear corrupted images, stream reassembly and
LSAK sequencing, and Cortex-M frame validation. Each is a named scenario with
an expected result.

### Full-project check manifest

`check_project.py` and `run_all.py` run every check named in `AGENT.md` §3:
`check_docs.py`, `check_test_vector.py`, `check_minify_sources.py` (the script is
`test_minify_sources.py`), `check_safety_c.py`, `check_public_api.py`,
`check_project_readiness.py`, build + `ctest`, plus the Python stdlib tests in
`tools/test_*.py`, `check_hil_matrix.py`, `check_size.py`, packaging checks, and
Rust `cargo fmt/clippy/test`. Checks whose toolchain is absent report SKIP with
the exact reason; they are listed in the report, never silently omitted.

### Harness build

The harness is built in a **dedicated generated directory** (`build/redteam`)
via `cmake -S . -B build/redteam -DLS_BUILD_REDTEAM=ON -DLS_BUILD_TESTS=ON`.
The developer's `build/host-debug` is never reconfigured. `run_all.py` discovers
`--harness` first from an explicit flag, then `build/redteam`, then multi-config
paths (`Debug/redteam-harness.exe`), and otherwise marks harness scenarios SKIP.
The checked-in `host-debug` preset is unchanged.

### CI matrix

The workflow uses a single Ubuntu runner for the default job (fast, mirrors the
fuzz/security workflows) plus one Windows job that exercises the MSVC path and
the build-discovery fallback. macOS and cross/Zephyr builds stay in their
existing workflows; the suite reports them as out of scope rather than
claiming coverage it does not have.

### Hygiene scan

Scope is tracked files only (`git ls-files`), excluding `build/`, `artifacts/`,
`logs/`, `.git` and generated evidence. Allowlisted by design: 40-hex pinned
action SHAs in `.github/workflows/*`, 64-hex SHA-256 digests in
`api/public-api.json` and `hil/**/evidence/*.json`, and the fixed, clearly
labelled KAT key material in `tests/test_crypto_vectors.c` and the harness.
Everything else matching a credential pattern is FAIL. This avoids the 38
false positives found in the one-off scan without suppressing real findings.

### Architecture fault scope

Only the host-model fault cases that exist are run: Cortex-M, RV64, Xtensa and
Linux signal. The scenario is named `rv64`, not a generic `riscv`. RV32 has no
host fault test here and is reported as not covered; adding one would be a
production test change and is outside this tooling request.

### UI reference

`C:\Users\USER\LastState\cli` exists as a sibling repo and its `src/ui/spinner.ts`,
`progress.ts`, `banner.ts` and `brand.ts` are the reference for the look: frames
`◜◠◝◞◡◟`, purple `#7757F7`/`#D07BFA`, `◆` success, bar with rate/ETA, and
animation suppressed by `--json`/`--quiet`/`CI`/`NO_COLOR`. The Python module
reimplements this contract; it never imports or copies CLI code/assets.

## What is left to the builder

Small mechanics only: exact argparse flag names, the ASCII header art, scenario
order in `run_all.py`, and whether the Markdown report is echoed in verbose
mode. These do not change the architecture.
