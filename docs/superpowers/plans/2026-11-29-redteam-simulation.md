# Red-team simulation suite Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a permanent, animated, zero-dependency red-team simulation suite to Latch — separate scripts runnable individually or together, checking the whole project and host-simulating attacks and hardware faults.

**Architecture:** Python stdlib scripts under `tools/redteam/` share a small UI/report/runner core and drive a C11 harness (`tools/redteam/redteam_harness.c`, built behind `-DLS_BUILD_REDTEAM=ON` into `build/redteam`) that calls the real C APIs. `run_all.py` orchestrates scenarios and project checks and writes JSON + Markdown reports; SKIP is explicit whenever a toolchain is unavailable.

**Tech Stack:** Python 3.10+ stdlib only; C11 harness via existing CMake; no Node/runtime dependencies; ANSI/Braille UI reimplemented from the CLI look.

**Spec:** `docs/superpowers/specs/2026-11-29-redteam-simulation-design.md`

## Global Constraints

- Root `AGENT.md` and scoped `AGENTS.md` in `src/`, `tests/`, `arch/`, `docs/`, `rust/` apply; no scoped guide exists in `tools/`.
- Python stdlib only; every new `.py` and `.c` starts with the same SPDX header used by existing `tools/*.py`.
- No network, no device access, no flashing/resets/fault injection, no production keys, no captured memory, no customer data.
- Fixed KAT key material is allowed only when labelled test-only and borrowed from `tests/test_crypto_vectors.c`.
- Every hardware-like result is a host model and must be labelled `not hardware-tested` in both reports and docs.
- Do not modify the fault path, public ABI, LEP format, or any existing gate. Never relax a check to obtain PASS.
- Do not reconfigure or commit generated build directories; use `build/redteam` only.
- Preserve the pre-existing uncommitted worktree changes; do not stage them with new work.
- `--json` suppresses animation and colour; `CI`, `NO_COLOR`, `--quiet`, `--no-color` behave as in the CLI.

## Review Focus

1. A scenario reports PASS when the C API actually accepted malformed input or returned the wrong code — pinned by Task 3's expected-`ls_result_t` assertions.
2. The hygiene scan fails a clean tree on pinned action SHAs, evidence digests or KAT keys — pinned by Task 8's allowlist test.
3. A missing compiler/toolchain silently becomes PASS — pinned by Task 9's SKIP-preservation test.
4. The harness lands in the developer's `build/host-debug` or generated files get staged — pinned by Task 2's CMake discovery test.
5. A host simulation is presented as hardware evidence — pinned by Task 7's `not hardware-tested` report assertion.

---

### Task 1: UI, report and runner core

**Files:**
- Create: `tools/redteam/ui.py`, `tools/redteam/report.py`, `tools/redteam/runner.py`, `tools/redteam/__init__.py`
- Test: `tools/redteam/test_redteam_tools.py`

**Interfaces:**
- Consumes: nothing.
- Produces: `UI(json: bool = False, quiet: bool = False, no_color: bool = False)` with `header(title)`, `spinner(text)` (context manager), `progress(total, label)`, `ok(msg)`, `fail(msg)`, `skip(msg, reason)`, `finish(results)`; `base_parser(description)` shared argparse factory; `fmt_duration(ms)`. `Result(name, status, detail, elapsed_ms=0)` with `to_dict()`, `summary(results)`, `write_report(results, json_path, md_path, generated_at)`; statuses `PASS`/`FAIL`/`SKIP`. `AttackCase(name: str, expected: str, detail_host_model: bool = False)`. `CommandResult(rc, stdout, stderr, timed_out)` and `run_cmd(argv, *, cwd=None, timeout_s=30, env=None) -> CommandResult`.

- [ ] **Step 1: Write failing tests for UI flags, report counts and runner timeout**

```python
class CoreTest(unittest.TestCase):
    def test_json_ui_emits_no_ansi(self):
        ui = UI(json=True)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            ui.ok("done")
        self.assertNotIn("\x1b[", out.getvalue())
        self.assertIn("◆", out.getvalue())

    def test_summary_counts_statuses(self):
        results = [Result("a", "PASS", ""), Result("b", "FAIL", "x"), Result("c", "SKIP", "no tool")]
        self.assertEqual(summary(results), {"pass": 1, "fail": 1, "skip": 1})

    def test_runner_timeout_is_recorded_not_raised(self):
        r = run_cmd([sys.executable, "-c", "import time; time.sleep(5)"], timeout_s=1)
        self.assertTrue(r.timed_out)
        self.assertNotEqual(r.rc, 0)
```

- [ ] **Step 2: Run the tests and verify they fail**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: FAIL with `ModuleNotFoundError: tools.redteam` (or missing names).

- [ ] **Step 3: Implement the three modules**

`ui.py`: Braille frames `◜◠◝◞◡◟`, purple `#7757F7`/`#D07BFA`, `◆` success mark; spinner thread with `0.08s` interval, disabled under json/quiet/CI/NO_COLOR; progress bar prints `|████░░| p% | n/total · rate · ETA`. `report.py`: dataclass + JSON/Markdown writers with a `not hardware-tested` banner in Markdown. `runner.py`: `subprocess.run` with `capture_output=True`, `text=True`, `timeout`, returning `CommandResult` with `timed_out=True` on `TimeoutExpired`.

- [ ] **Step 4: Run the tests and verify they pass**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: PASS (3 tests).

- [ ] **Step 5: Commit**

```bash
git add tools/redteam/__init__.py tools/redteam/ui.py tools/redteam/report.py tools/redteam/runner.py tools/redteam/test_redteam_tools.py
git commit -m "feat(redteam): add zero-dependency UI, report and runner core"
```

### Task 2: C harness and CMake option

**Files:**
- Create: `tools/redteam/redteam_harness.c`
- Modify: `CMakeLists.txt` (add `option(LS_BUILD_REDTEAM ... OFF)` and a target guarded by it)

**Interfaces:**
- Consumes: public headers `laststate/*`; `src/core/internal.h` for fault-injection hooks as existing tests do.
- Produces: executable `redteam-harness` in `build/redteam`; CLI `redteam-harness <lep|crypto|replay|storage|transport> <input-file>`; stdout line `RESULT <TOKEN>` where TOKEN is a `ls_result_t` name (e.g. `OK`, `EINVAL`, `EAUTH`, `ECORRUPT`, `ENOSPACE`, `ENOTSUP`); exit 0 when a result line was emitted, 2 on usage error.

- [ ] **Step 1: Write a failing test for the harness contract**

Add to `tools/redteam/test_redteam_tools.py`:

```python
def test_harness_prints_result_token(self):
    # The harness is optional in this test environment; when present it must
    # print a RESULT line and exit 0 for a valid subcommand.
    path = os.environ.get("LATCH_REDTEAM_HARNESS")
    if not path or not os.path.exists(path):
        self.skipTest("harness not built")
    with tempfile.NamedTemporaryFile() as f:
        f.write(b"not-a-lep-envelope")
        f.flush()
        r = run_cmd([path, "lep", f.name], timeout_s=10)
    self.assertEqual(r.rc, 0)
    self.assertRegex(r.stdout, r"RESULT [A-Z]+")
```

- [ ] **Step 2: Run the test and verify it skips cleanly**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: SKIP (no harness yet) — this is the intended pre-build state.

- [ ] **Step 3: Implement the harness**

Subcommands: `lep` → `ls_envelope_validate` + `ls_envelope_visit_secure` (NULL and non-NULL workspace paths); `crypto` → `ls_envelope_verify_auth` and `ls_envelope_decrypt_payload(..., NULL, 0, ...)`; `replay` → `ls_envelope_replay_accept` over sequences decoded from input; `storage` → `ls_spool_append` / `ls_powerfail_recover` with the existing fault-injection hooks; `transport` → stream deframe and `ls_lsak_parse`. Use the labelled test-only KAT key already in `tests/test_crypto_vectors.c`.

- [ ] **Step 4: Build the harness in the dedicated directory and run the contract test**

Run:
```bash
cmake -S . -B build/redteam -DLS_BUILD_REDTEAM=ON -DLS_BUILD_TESTS=ON
cmake --build build/redteam --parallel
LATCH_REDTEAM_HARNESS=build/redteam/redteam-harness python -m unittest tools.redteam.test_redteam_tools -v
```
Expected: the harness test runs (not skipped) and PASSes; `git status` shows no new file under `build/`.

- [ ] **Step 5: Commit**

```bash
git add CMakeLists.txt tools/redteam/redteam_harness.c tools/redteam/test_redteam_tools.py
git commit -m "feat(redteam): add optional C harness for attack simulations"
```

### Task 3: LEP attack simulation

**Files:**
- Create: `tools/redteam/sim_lep.py`
- Test: extend `tools/redteam/test_redteam_tools.py`

**Interfaces:**
- Consumes: `UI`, `Result`, `run_cmd`, harness path.
- Produces: `run(ui: UI, harness: str | None, timeout_s: float) -> list[Result]` and `classify_lep(data: bytes) -> AttackCase`.

- [ ] **Step 1: Write a failing oracle test**

```python
def test_lep_rejects_bad_magic(self):
    case = classify_lep(b"XXXX" + b"\0" * 32)
    self.assertIn(case.expected, {"EINVAL", "EAUTH", "ECORRUPT"})
```

- [ ] **Step 2: Run the test and verify it fails**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: FAIL — `classify_lep` undefined.

- [ ] **Step 3: Implement `sim_lep.py`**

Cases with expected result: truncation, bad magic, bad version, bad flags, length overflow, bad header CRC, bad payload CRC, zero/oversized TLV length, unknown skippable TLV, NULL workspace on encrypted envelope (`EINVAL`), valid envelope (`OK`). A PASS requires the expected token; any other token or timeout is FAIL.

- [ ] **Step 4: Run the scenario and the test**

Run:
```bash
python -m unittest tools.redteam.test_redteam_tools -v
python tools/redteam/sim_lep.py --harness build/redteam/redteam-harness --json
```
Expected: tests PASS; scenario JSON contains `fail: 0`.

- [ ] **Step 5: Commit**

```bash
git add tools/redteam/sim_lep.py tools/redteam/test_redteam_tools.py
git commit -m "feat(redteam): simulate malformed LEP envelopes"
```

### Task 4: Crypto and replay simulations

**Files:**
- Create: `tools/redteam/sim_crypto.py`, `tools/redteam/sim_replay.py`
- Test: extend `tools/redteam/test_redteam_tools.py`

**Interfaces:**
- Consumes: same as Task 3.
- Produces: `run(ui, harness, timeout_s) -> list[Result]` in each module, plus `classify_crypto(case: str) -> AttackCase` and `classify_replay(case: str) -> AttackCase`.

- [ ] **Step 1: Write failing tests for expected tokens**

```python
def test_crypto_tampered_tag_is_eauth(self):
    self.assertEqual(classify_crypto("tag-flip").expected, "EAUTH")

def test_replay_duplicate_is_eauth(self):
    self.assertEqual(classify_replay("duplicate").expected, "EAUTH")
```

- [ ] **Step 2: Run the tests and verify they fail**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: FAIL — names undefined.

- [ ] **Step 3: Implement both scenarios**

`sim_crypto.py`: verify-only decrypt with NULL output (`OK`), tag flip (`EAUTH`), wrong key_id (`EAUTH`), adjacent nonce reuse (`EAUTH`), legacy HMAC verification, plaintext rejection under default policy. `sim_replay.py`: fresh sequence (`OK`), duplicate (`EAUTH`), out-of-order (`EAUTH`), wraparound (`OK`). No key material in Python; all keys stay in the harness's labelled KAT constants.

- [ ] **Step 4: Run both scenarios and the tests**

Run:
```bash
python -m unittest tools.redteam.test_redteam_tools -v
python tools/redteam/sim_crypto.py --harness build/redteam/redteam-harness --json
python tools/redteam/sim_replay.py --harness build/redteam/redteam-harness --json
```
Expected: tests PASS; both reports have `fail: 0`.

- [ ] **Step 5: Commit**

```bash
git add tools/redteam/sim_crypto.py tools/redteam/sim_replay.py tools/redteam/test_redteam_tools.py
git commit -m "feat(redteam): simulate crypto and replay attacks"
```

### Task 5: Storage and power-loss simulation

**Files:**
- Create: `tools/redteam/sim_storage.py`
- Test: extend `tools/redteam/test_redteam_tools.py`

**Interfaces:**
- Consumes: same as Task 3.
- Produces: `run(ui, harness, timeout_s) -> list[Result]` and `classify_storage(case: str) -> AttackCase`.

- [ ] **Step 1: Write a failing test for torn-write classification**

```python
def test_torn_write_keeps_last_committed_image(self):
    self.assertEqual(classify_storage("torn-commit").expected, "OK")
    self.assertTrue(classify_storage("torn-commit").detail_host_model)
```

- [ ] **Step 2: Run the test and verify it fails**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: FAIL — `classify_storage` undefined.

- [ ] **Step 3: Implement the scenario**

Cases: partial record, CRC corruption, missing commit marker, corrupted wear candidate, mirror fallback, spool cap rejection, secure-storage adjacent nonce reuse, power-fail seal with seeded non-zero CFSR (assert `fault_address == 0`). Every result carries `detail_host_model = True`.

- [ ] **Step 4: Run the scenario and the test**

Run:
```bash
python -m unittest tools.redteam.test_redteam_tools -v
python tools/redteam/sim_storage.py --harness build/redteam/redteam-harness --json
```
Expected: tests PASS; report contains `not hardware-tested` and `fail: 0`.

- [ ] **Step 5: Commit**

```bash
git add tools/redteam/sim_storage.py tools/redteam/test_redteam_tools.py
git commit -m "feat(redteam): simulate torn writes and power-loss recovery"
```

### Task 6: Transport and re-entrancy simulation

**Files:**
- Create: `tools/redteam/sim_transport.py`
- Test: extend `tools/redteam/test_redteam_tools.py`

**Interfaces:**
- Consumes: same as Task 3.
- Produces: `run(ui, harness, timeout_s) -> list[Result]` and `classify_transport(case: str) -> AttackCase`.

- [ ] **Step 1: Write a failing test**

```python
def test_reentrant_send_is_e_busy(self):
    self.assertEqual(classify_transport("reentrant-send").expected, "EBUSY")
```

- [ ] **Step 2: Run the test and verify it fails**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: FAIL — `classify_transport` undefined.

- [ ] **Step 3: Implement the scenario**

Cases: raw/cobs/latch-stream deframe, truncated frame, oversized length, LSAK valid/tampered, duplicate fragment, re-entrant send. Each maps to an expected token from the real C API.

- [ ] **Step 4: Run the scenario and the test**

Run:
```bash
python -m unittest tools.redteam.test_redteam_tools -v
python tools/redteam/sim_transport.py --harness build/redteam/redteam-harness --json
```
Expected: tests PASS; `fail: 0`.

- [ ] **Step 5: Commit**

```bash
git add tools/redteam/sim_transport.py tools/redteam/test_redteam_tools.py
git commit -m "feat(redteam): simulate stream, LSAK and re-entrancy"
```

### Task 7: Host-model fault-frame simulation

**Files:**
- Create: `tools/redteam/sim_faults.py`
- Test: extend `tools/redteam/test_redteam_tools.py`

**Interfaces:**
- Consumes: `UI`, `Result`, `run_cmd`, a build directory path.
- Produces: `run(ui, build_dir, timeout_s) -> list[Result]` and `render_fault_report(results: list[Result]) -> str`.

- [ ] **Step 1: Write a failing report-label test**

```python
def test_fault_report_declares_not_hardware_tested(self):
    md = render_fault_report([Result("cortex-m", "PASS", "")])
    self.assertIn("not hardware-tested", md)
```

- [ ] **Step 2: Run the test and verify it fails**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: FAIL — `render_fault_report` undefined.

- [ ] **Step 3: Implement the scenario**

Run the existing CTest binaries matching `cortex-m|riscv64|xtensa|linux-signal` through `ctest --test-dir <build_dir> -R <regex> --output-on-failure`; parse the result per test. Name the RV64 case `rv64`. If no build directory exists, report SKIP with the exact reason. The Markdown/JSON output states `not hardware-tested`.

- [ ] **Step 4: Run the scenario and the test**

Run:
```bash
python -m unittest tools.redteam.test_redteam_tools -v
python tools/redteam/sim_faults.py --build build/redteam --json
```
Expected: tests PASS; all fault results PASS or SKIP; report contains `not hardware-tested`.

- [ ] **Step 5: Commit**

```bash
git add tools/redteam/sim_faults.py tools/redteam/test_redteam_tools.py
git commit -m "feat(redteam): simulate arch fault frames via host tests"
```

### Task 8: Whole-project check and hygiene scan

**Files:**
- Create: `tools/redteam/check_project.py`
- Test: extend `tools/redteam/test_redteam_tools.py`

**Interfaces:**
- Consumes: `UI`, `Result`, `run_cmd`.
- Produces: `run(ui, timeout_s) -> list[Result]`; `hygiene_scan(tracked_files: list[str]) -> list[Result]`.

- [ ] **Step 1: Write a failing allowlist test**

```python
def test_hygiene_allowlists_pinned_sha_and_kat(self):
    files = [".github/workflows/osv.yml", "tests/test_crypto_vectors.c"]
    results = hygiene_scan(files)
    self.assertTrue(all(r.status == "PASS" for r in results))
```

- [ ] **Step 2: Run the test and verify it fails**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: FAIL — `hygiene_scan` undefined.

- [ ] **Step 3: Implement the checks**

Run every check in `AGENT.md` §3 (`check_docs.py`, `check_test_vector.py`, `test_minify_sources.py`, `check_safety_c.py`, `check_public_api.py`, `check_project_readiness.py`, build + `ctest`), plus `tools/test_*.py`, `check_hil_matrix.py`, `check_size.py`, packaging checks and `cargo fmt/clippy/test` when available. Missing toolchains produce SKIP with the exact reason. `hygiene_scan` uses `git ls-files`, scans tracked files only, allowlists 40-hex pinned action SHAs in workflows, 64-hex digests in `api/public-api.json` and `hil/**/evidence/*.json`, and labelled KAT keys in tests/harness.

- [ ] **Step 4: Run the check and the test**

Run:
```bash
python -m unittest tools.redteam.test_redteam_tools -v
python tools/redteam/check_project.py --json
```
Expected: tests PASS; all available checks PASS, unavailable toolchains SKIP with reasons; hygiene has 0 FAIL.

- [ ] **Step 5: Commit**

```bash
git add tools/redteam/check_project.py tools/redteam/test_redteam_tools.py
git commit -m "feat(redteam): add whole-project check and hygiene scan"
```

### Task 9: Orchestrator and reports

**Files:**
- Create: `tools/redteam/run_all.py`
- Test: extend `tools/redteam/test_redteam_tools.py`

**Interfaces:**
- Consumes: `run()` from Tasks 3–8, `UI`, `write_report`, `summary`.
- Produces: `main(argv=None) -> int`; writes `tools/redteam/report.json` and `tools/redteam/report.md`.

- [ ] **Step 1: Write a failing SKIP-preservation test**

```python
from .report import Result, summary

def test_unavailable_harness_is_skipped_not_passed(self):
    results = [Result("lep", "SKIP", "harness not built")]
    self.assertEqual(summary(results)["skip"], 1)
    self.assertEqual(summary(results)["pass"], 0)
```

- [ ] **Step 2: Run the test and verify it fails**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: FAIL — `summary` not yet imported in that test module (or undefined).

- [ ] **Step 3: Implement `run_all.py`**

Try `cmake --preset host-debug`; on failure probe VS BuildTools + bundled Ninja and configure `build/redteam` with `-DLS_BUILD_REDTEAM=ON`; on failure mark harness scenarios SKIP. Run `check_project`, then scenarios in order lep, crypto, replay, storage, transport, faults. Animate with `UI.progress`/`UI.spinner`; aggregate; write both reports; exit 0 only when `fail == 0`.

- [ ] **Step 4: Run the full suite twice**

Run:
```bash
python -m unittest tools.redteam.test_redteam_tools -v
python tools/redteam/run_all.py
python tools/redteam/run_all.py --json
```
Expected: tests PASS; both runs exit 0; reports show explicit SKIP reasons for any unavailable tool; no generated file is tracked by git.

- [ ] **Step 5: Commit**

```bash
git add tools/redteam/run_all.py tools/redteam/test_redteam_tools.py
git commit -m "feat(redteam): add single-command orchestrator and reports"
```

### Task 10: CI, documentation and changelog

**Files:**
- Create: `.github/workflows/redteam.yml`, `docs/redteam-simulations.md`
- Modify: `CHANGELOG.md` (add an entry under `[Unreleased]`)
- Test: extend `tools/redteam/test_redteam_tools.py`

**Interfaces:**
- Consumes: `run_all.py` and its reports.
- Produces: documented commands and CI job.

- [ ] **Step 1: Write a failing documentation-accuracy test**

```python
def test_docs_state_host_model_not_hardware(self):
    text = open("docs/redteam-simulations.md", encoding="utf-8").read()
    self.assertIn("not hardware-tested", text)
    self.assertIn("run_all.py", text)
```

- [ ] **Step 2: Run the test and verify it fails**

Run: `python -m unittest tools.redteam.test_redteam_tools -v`
Expected: FAIL — file missing.

- [ ] **Step 3: Write the workflow and docs**

Workflow: Ubuntu and Windows MSVC jobs, Python 3.x, runs `python tools/redteam/run_all.py --json`, uploads `report.json`/`report.md` as artifacts on failure, changes no existing gate. Docs: how to run one script, how to run all, flag reference, status semantics, host-model limits, and an explicit `not hardware-tested` statement. Changelog: one concise `[Unreleased]` entry.

- [ ] **Step 4: Validate workflow syntax, docs and the full suite**

Run:
```bash
python -m unittest tools.redteam.test_redteam_tools -v
python tools/check_docs.py
python tools/redteam/run_all.py --json
```
Expected: tests PASS; docs check PASS; suite exit 0.

- [ ] **Step 5: Commit**

```bash
git add .github/workflows/redteam.yml docs/redteam-simulations.md CHANGELOG.md tools/redteam/test_redteam_tools.py
git commit -m "docs(redteam): document simulation suite and add CI workflow"
```
