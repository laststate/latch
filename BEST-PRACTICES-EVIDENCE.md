# OpenSSF Best Practices Badge — evidence map (human review required)

This file is **repo-side evidence** for the [OpenSSF Best Practices Badge](https://www.bestpractices.dev/)
(formerly CII Best Practices), mapped to concrete artifacts in this repository.
It is **not** a claim that any criterion is satisfied, that a badge has been
earned, or that any audit has occurred.

Verified state at 2026-12-04 (`api.securityscorecards.dev`, Scorecard v5.7.0):

| Check | Score | Note |
|---|---:|---|
| Binary-Artifacts | 10 | no committed binaries |
| Dangerous-Workflow | 10 | no dangerous patterns |
| Dependency-Update-Tool | 10 | `dependabot.yml` |
| Fuzzing | 10 | `fuzz/`, libFuzzer + ClusterFuzzLite |
| License | 10 | Apache-2.0 |
| Maintained | 10 | recent activity |
| Packaging | 10 | release artifacts published |
| SAST | 10 | CodeQL `c-cpp` + `actions` |
| Security-Policy | 10 | `SECURITY.md` |
| Token-Permissions | 10 | least privilege, SHA-pinned actions |
| Vulnerabilities | 10 | 0 open Dependabot alerts |
| Branch-Protection | 9 | `prod`: 2 reviewers, codeowner, last-push approval, status check; `enforce_admins` not applied |
| Pinned-Dependencies | 9 | 3 `pipCommand` entries pending hash pinning |
| Signed-Releases | 8 | 2 releases signed with GPG (`.asc`); no SLSA provenance (`.intoto.jsonl`) |
| Code-Review | 0 | 2 of 27 changesets approved; needs human reviews |
| CII-Best-Practices | 0 | no badge registered yet; human submission pending |
| Contributors | 6 | solo maintainer |

`Code-Review` and `CII-Best-Practices` are **not** fixable from the working tree.
`Code-Review` needs real approvals by another human. `CII` calls
`bestpractices.dev/projects.json?url=<repo>`; registering and answering criteria
is a human action. No badge tier is claimed until bestpractices.dev grants one.

- **`+ human`:** every row marked `human` requires a named human maintainer to
  verify, attest, register, or retain evidence. Automation in this repository
  cannot grant it. **No badge tier is claimed. No audit is claimed.**

## Commercial profile / externally-audited provider note (not an audit claim)

Latch's **commercial profile** is `-DLS_COMMERCIAL_PROFILE=ON`
(`CMakeLists.txt`, `option(LS_COMMERCIAL_PROFILE "Fail closed unless an
externally-audited crypto provider is installed" OFF)`). When enabled it sets
`LS_REQUIRE_EXTERNAL_CRYPTO_PROVIDER=1` and `LS_MIN_CRYPTO_ASSURANCE=3` and
**fails closed** unless an **externally-audited crypto provider** is installed
and passes provider known-answer tests. See `src/security/provider.c`,
`docs/security/crypto-assurance.md`, `docs/security/audit-evidence.md`, and
`docs/security/compliance-checklist.md`.

**Important — not claiming an audit:**

- The **built-in** cryptographic backend reports **`builtin-unqualified`**. It
  has strong automated known-answer vectors, negative/tamper tests, sanitizer
  and fuzzing coverage — **but it is NOT externally audited** by this change or
  by this repository.
- The commercial profile does **not** itself constitute an audit. It requires
  the integrator to install an **externally-audited provider** and to record
  that provider's name, exact version, binary/source hashes, upstream audit
  reference (title, auditor, date, URL), known-answer-test logs, provisioning
  procedure, integration review note, and key-lifecycle statement per release
  (see `docs/security/audit-evidence.md` per-release evidence pack).
- The `ports/libsodium/` adapter inherits upstream **libsodium's** third-party
  audit; that covers libsodium itself, **not** Latch's integration,
  provisioning, key storage, or any product using Latch. See
  `docs/security/audit-evidence.md`.
- Independent audit of Latch's full integration and of any vehicle's key
  lifecycle has **not** been performed. `docs/security/audit-evidence.md`:
  "Independent audit ... has **not** been performed". `docs/SECURITY_AUDIT_REPORT.md`
  must be read with that disclaimer. **No FIPS, Common Criteria, PSA
  certification, or commercial/ externally-audited status is claimed.**
  `docs/security/crypto-assurance.md` and `SECURITY.md` say do not claim FIPS /
  Common Criteria / PSA certification based on this repository alone.
- `security-crypto.yml` exercises `LS_COMMERCIAL_PROFILE=ON` with
  `LS_BUILD_LIBSODIUM_PROVIDER=ON` as a build check; **passing that check is
  not an audit.**

## Evidence map (OpenSSF Best Practices "passing" criteria)

Legend: **repo** = artifact exists in repo; **CI** = enforced workflow; **test**
= executed check; **human** = requires human verification/attestation; **gap** =
not currently satisfied / honestly absent.

### Basics

| Criterion | Evidence in repo | Status |
|---|---|---|
| Project has a public description / homepage | `README.md`, `docs/`, `library.json`, `library.properties`, `idf_component.yml`, `CMakeLists.txt` `project(...)` | repo + human |
| Free / open source license | `LICENSE` (and `docs/` licensing notes); SPDX headers in sources; `tools/generate_sbom.py` `licenseDeclared`; repository itself is PUBLIC | repo + human |
| Public version-controlled source | `https://github.com/laststate/latch`, `prod` default branch, `CHANGELOG.md` | repo |
| Unique version numbering | `project(latch VERSION ...)`, `CHANGELOG.md`, `tools/check_release_metadata.py`, `docs/releases/`, `git tag` requirement in `release.yml`, `tests/test_release_metadata.py` | repo + CI + human |
| Release notes / changelog | `CHANGELOG.md`, `docs/releases/`, `.github/release.yml`, `CHANGELOG` conventions | repo + human |

### Change control

| Criterion | Evidence in repo | Status |
|---|---|---|
| Public issue tracker | GitHub Issues; `.github/ISSUE_TEMPLATE/`, `.github/pull_request_template.md`, `SUPPORT.md`, `CONTRIBUTING.md` | repo + human |
| Version control distributed | git; `prod` branch; `CONTRIBUTING.md`; `AGENT.md` | repo |
| Unique version per release; no re-use | `tools/check_release_metadata.py`, `release.yml` (`check_release_metadata.py --require-tag`), `tests/test_release_metadata.py`, `tools/check_release_qualification.py` | repo + CI + human |
| Maintained (recent activity) | commit history, `STALE`/`stale.yml`, `maintenance-pr.yml`, `workflow-health.yml`, `CHANGELOG.md` | repo + human |
| Branch protection on default | `prod`: 2 required reviewers, codeowner review, last-push approval, required status check; **Scorecard `Branch-Protection=9`; `enforce_admins` not applied**. Repository-host configuration, not settable from the working tree. | **host** + **partial** |

### Reporting

| Criterion | Evidence in repo | Status |
|---|---|---|
| Process for reporting vulnerabilities | `SECURITY.md` (private vulnerability reporting form `.../security/advisories/new`; do not open public issues with secrets/exploit details); `docs/security/`, `CODE_OF_CONDUCT.md` | repo + human |
| Vulnerability reports acknowledged / patched | `SECURITY.md`, `osv.yml`, `dependency-review.yml`, `Vulnerabilities` check, `docs/security/`, response process documented by maintainer | repo + human |
| No exposure of keys / secrets | `SECURITY.md`, `AGENT.md` (never commit keys/credentials), `.gitignore`, secret-scan workflow `secret-scan.yml`, `redteam.yml`, no secrets in repo; local tracked-file scan | repo + CI + test + human |
| `security@` / contact | `SECURITY.md` points to GitHub private vulnerability reporting; `SUPPORT.md`, `CODE_OF_CONDUCT.md`, `.github/ISSUE_TEMPLATE/config.yml` | repo + human |

### Quality

| Criterion | Evidence in repo | Status |
|---|---|---|
| Build system works | `CMakeLists.txt`, `CMakePresets.json`, `cmake/`, `docs/`, `cmake --preset host-debug|host-release|host-msvc`, `CI-Tests`, `reproducible.yml` | repo + CI + test |
| Test suite | `tests/`, `ctest`, `tests/test_*.c`, Python `tests/test_*.py`, `tools/check_docs.py`, `tools/check_test_vector.py`, `tests/vectors/`, `tests/test_minify_sources.py`, `python tools/check_docs.py`, `python tools/check_test_vector.py`, `python tools/test_minify_sources.py` | repo + test |
| `-Wall` / warnings as errors policy | `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`, `/W4`, `.clang-tidy`, `quality.yml`, `workflow-lint.yml`, `actionlint`, `Dangerous-Workflow`, `safety-c` | repo + CI + test |
| Static analysis | `codeql.yml` (CodeQL `c-cpp`, `actions`), `SAST`, `security-crypto.yml`, `.clang-tidy`, `tools/check_docs.py` | repo + CI + test |
| Dynamic analysis | `fuzz.yml` (libFuzzer `fuzz/`), `fuzz/`, `mutation.yml`, `redteam.yml`, `hil/`, sanitizers/valgrind in `security-crypto.yml`, `docs/security/mutation-assurance.md`, `artifacts/mutation-report*.json`, `Fuzzing=10` | repo + CI + test + human |
| Continuous integration | `ci.yml`, `required.yml`, `quality.yml`, `cross.yml`, `nightly.yml`, `CI-Tests`, `codecov.yml`, `coverage.yml` | repo + CI + human |
| `not hardware-tested` honesty | `AGENT.md`, `docs/`, `hil/`, `docs/security/`, no hardware evidence claimed; `not hardware-tested` convention | repo + human |
| Coding standards documented | `.clang-format`, `.clang-tidy`, `.editorconfig`, `CONTRIBUTING.md`, `AGENT.md`, `docs/ai/` | repo |

### Security

| Criterion | Evidence in repo | Status |
|---|---|---|
| Secure design / threat model | `docs/security-and-storage.md`, `docs/security/`, `SECURITY.md`, `docs/security/compliance-checklist.md`, `redteam.yml`, `docs/superpowers/specs/`, `AGENT.md` (untrusted-input parsing; no fallback PRNG; constant-time; power-loss) | repo + human |
| Crypto best practices; no weak crypto | `src/security/`, XChaCha20-Poly1305, HKDF-SHA-256, `docs/security/crypto-assurance.md`, `docs/security/`, `security-crypto.yml`, `LATCH` known-answer/negative tests; **no FIPS/CC/PSA claim; `builtin-unqualified`; commercial profile requires externally-audited provider (not an audit claim)** | repo + CI + test + human |
| No hardcoded secrets | `AGENT.md`, `SECURITY.md`, `.gitignore`, `secret-scan.yml`, scan | repo + CI + test + human |
| SAST + dependency scanning + pinning | `codeql.yml`, `Pinned-Dependencies`, SHA-pinned actions, `dependabot.yml`, `dependency-review.yml`, `osv.yml`, `Vulnerabilities`, `docs/security/` | repo + CI + test |
| SBOM | `tools/generate_sbom.py`, `release.yml` `dist/latch.spdx.json`, **`sbom.yml` syft `anchore/sbom-action` scaffolding**, `syft` local generation; not claiming release SBOM publication | repo + CI + scaffolding + human |
| Signed releases / SLSA | GPG signatures (`.asc`) are published on the two most recent releases; verified with `gpg --verify`. `Scorecard Signed-Releases=8`. `release.yml` `actions/attest`, signed annotated tag check, `reproducible.yml`, `docs/security/slsa-and-signed-releases.md`. **`slsa.yml` + `sign-release.yml` remain scaffolding; no `.intoto.jsonl` provenance, no SLSA level claimed.** | **repo + host + partial** |
| Least privilege CI | `permissions` on every workflow, SHA pinning, `read-all`, `persist-credentials: false`, `scorecard.yml`, `Dangerous-Workflow`, `Token-Permissions` | repo + CI + test |

### Analysis

| Criterion | Evidence in repo | Status |
|---|---|---|
| Fuzzing wired | `fuzz/` (`fuzz_lep`, `fuzz_compression`, `fuzz_aead`, `fuzz_stream`), `LS_BUILD_FUZZERS`, `fuzz.yml`, `tools/seed_fuzz_corpora.py`, `fuzz/AGENTS.md`, `Fuzzing=10`; **not removing `fuzz/`** | repo + CI + test |
| Test coverage tracked | `coverage.yml`, `codecov.yml`, `artifacts/coverage-summary-*.json`, `tests/`, `mutation` | repo + CI + human |
| Security issue handling | `SECURITY.md`, `osv.yml`, `dependency-review.yml`, `docs/security/`, `Code-Review`, `Branch-Protection`, `scorecard.yml` | repo + CI + human |
| Independent review / audit | **`docs/security/audit-evidence.md`: independent audit NOT performed; `docs/SECURITY_AUDIT_REPORT.md`; no audit claim** | **human** + **gap** |

## Human steps not performed here (and why)

1. **Register** the project at `https://www.bestpractices.dev/`, answer every
   criterion truthfully using this evidence map, add a
   `bestpractices.dev` project id / badge, and maintain it. `CII=0` today.
2. **Verify** no secret in full git history; retain `secret-scan.yml`; supply
   `GITLEAKS_LICENSE` (org) as a secret if used. Nothing is committed.
3. **Branch protection on `prod` is configured** (2 reviewers, codeowner,
   last-push approval, status check; force-push and deletion disabled).
   Scorecard `Branch-Protection=9`; `enforce_admins` is not applied and the
   `Pinned-Dependencies` pip hash pins are still pending. No gate was lowered.
4. **Release artifacts are signed with GPG** on the two most recent releases
   (`.asc` files, verified). Scorecard `Signed-Releases=8`. SLSA provenance is
   **not** published: no `.intoto.jsonl`, no SLSA level claimed.
5. **Code-Review:** require at least one non-author review on `prod`
   (`.github/CODEOWNERS`); review history is host-side. `Code-Review=0`
   currently. **Not claimed.**
6. **Commercial profile:** to actually run `LS_COMMERCIAL_PROFILE=ON` in a
   product, install and pin an **externally-audited** crypto provider, record
   the evidence pack in `docs/security/audit-evidence.md`. **This repository
   does not claim any audit; `builtin-unqualified`; nothing is claimed.**
7. **OpenSSF Scorecard `CII-Best-Practices`** is re-evaluated by Scorecard
   from the hosted badge; **not settable from the working tree; not claimed.**

## Summary (honest)

- Repo-side automated checks are strong (SAST/CodeQL, SHA-pinned actions,
  least-privilege, Dependabot, `SECURITY.md`, `CODEOWNERS`, no committed
  binaries/build outputs, `fuzz/`, SBOM, secret scanning), plus real GPG
  signatures on released artifacts and branch protection on `prod`.
- **CII-Best-Practices = 0** until a human registers and verifies.
  **Code-Review = 0** until another human approves changesets. No badge tier
  claimed. No audit claimed. No certification claimed.
