# Best Practices evidence

This is a factual list of repository evidence, not a badge claim. It does not
say that OpenSSF has awarded anything, that a third-party audit happened, that
certification applies, or that hardware was tested. `not hardware-tested` is
kept explicit. No secrets, keys, production endpoints, customer data, or
generated build output are listed.

## Project

- Repository: `https://github.com/laststate/latch`
- Protected default branch: `prod`
- Source version in `CMakeLists.txt` / `Cargo.toml`: `1.0.0-rc.2`
- License: Apache-2.0
- Public issue tracker, `SECURITY.md`, `SUPPORT.md`, `CODE_OF_CONDUCT.md`
- `CONTRIBUTING.md`, `AGENT.md`, `AGENTS.md`, `CODEOWNERS`, `CHANGELOG.md`,
  `docs/releases/`

## Build, tests, and CI

- C/CMake build: `CMakeLists.txt`, `CMakePresets.json`, `host-debug`,
  `host-release`, `host-msvc`, `host-commercial`, `cmake --build`, `ctest`,
  cross targets.
- C tests: `tests/`, `tests/test_*.c`, `tests/vectors/`, golden LEP vectors,
  malformed-input tests, `tools/check_test_vector.py`, `ctest`.
- Rust: `rust/latch`, `#![no_std]`, no allocation by default; `cargo fmt`,
  `cargo clippy --all-targets --all-features -D warnings`,
  `cargo test --all-targets`, `cargo test --doc`, `cargo check --all-features`,
  `no_std` `thumbv7em-none-eabihf`, `no_std` `riscv32imac-unknown-none-elf`,
  `cargo doc`, `cargo package --locked`, `cargo-deny`, `cargo-audit`,
  `check_safety_rust`. `link-c` and `link-c-libsodium` are test-only.
  `reviewed-crypto-provider` requires `acknowledge-reviewed-not-audited` and is
  not commercial-audited.
- Python/tools: `python tools/check_docs.py`, `check_test_vector.py`,
  `test_minify_sources.py`, `check_public_api.py`, `check_safety_c.py`,
  `check_safety_rust.py`, `check_release_metadata.py`,
  `check_project_readiness.py`, `check_hil_matrix.py`, `seed_fuzz_corpora.py`,
  `minify_sources.py`.
- CI: `.github/workflows/`; `required`, `CI-Tests`, `rust`,
  `security-providers`, `security-crypto`, `coverage`, `fuzz`, `CodeQL`,
  `gitleaks`, `sbom`, `scan-repository`, `actionlint`, `workflow-lint`,
  `verify-format`, `windows-msvc`, `ubuntu`, `macOS`, `warnings-as-errors`,
  `sanitizers`, `valgrind`, `cross`, `zephyr`, `mbedtls`, `libsodium`,
  `tls-cellular-socket`, `readiness`, `review`. `fail_ci_if_error` is used for
  Codecov where enabled; safety checks are not silenced with `|| true` or
  `continue-on-error`.
- Coverage: `coverage.yml`, `codecov.yml`, `tools/check_gcov_coverage.py`,
  `coverage-summary.json`, `coverage.info`, `artifacts/coverage-summary-*.json`;
  production gate `--min-line 93 --min-branch 80`; Codecov patch threshold `75`.
  `LCOV_EXCL` is not used to hide patch lines. Patch coverage is not `100%`.
- Fuzzing / dynamic analysis: `fuzz/`, `fuzz.yml`, `LS_BUILD_FUZZERS`,
  `tools/seed_fuzz_corpora.py`, libFuzzer, ClusterFuzzLite, `fuzz-lep`,
  `fuzz-compression`, `fuzz-aead`, `fuzz-stream`, `mutation.yml`, `redteam`,
  sanitizers, valgrind. Fuzzing does not prove absence of bugs.

## Security and supply chain

- SAST: CodeQL `c-cpp` + `actions`, `.clang-tidy`, `actionlint`,
  `Dangerous-Workflow`, `workflow-lint`.
- No hardcoded secrets: `.gitignore`, `secret-scan.yml`, `gitleaks`, `redteam`,
  `scan-repository`, `tools/check_safety_c.py`, `tools/check_safety_rust.py`,
  `SECURITY.md`, `AGENT.md`. Full git-history secret review is separate.
- Dependencies: `cargo-deny`, `cargo-audit`, `rust/latch/deny.toml`,
  `dependabot.yml`, `dependency-review.yml`, `osv.yml`, `Vulnerabilities`,
  SHA-pinned actions, `Pinned-Dependencies`. No advisory ignore, no `|| true`,
  no gate lowered.
- SBOM: `tools/generate_sbom.py`, `sbom.yml`, `dist/latch.spdx.json`, `sbom`
  workflow. Release SBOM publication is not claimed unless a release artifact
  contains it.
- Signed releases / provenance: GPG `.asc`, `sign-release.yml`, `release.yml`,
  `slsa.yml`, `actions/attest`, `reproducible.yml`,
  `docs/security/slsa-and-signed-releases.md`. `slsa.yml` and
  `sign-release.yml` scaffolding is not SLSA provenance; no `.intoto.jsonl`; no
  SLSA level claimed.
- Least privilege: workflow `permissions`, read-only permissions,
  `persist-credentials: false`, SHA-pinned actions. Host secrets are not visible
  in repo evidence.
- Crypto: `src/security/provider.c`, `src/security/sha256.c`,
  `src/security/aead.c`, `src/envelope/lep.c`, `docs/security/crypto-assurance.md`,
  `docs/security/audit-evidence.md`, `docs/security/provider-matrix.md`,
  `docs/security/known-gaps.md`, `docs/security/backlog.md`, `crypto-kat.*`,
  `provider_known_answer_test`, `ls_security_set_crypto_provider`,
  `ls_security_set_entropy_provider`, `ls_security_entropy_provider_ready`,
  `ls_security_random`, `ls_replay_accept`, `ls_secure_zero`,
  `LS_REQUIRE_EXTERNAL_CRYPTO_PROVIDER`, `LS_MIN_CRYPTO_ASSURANCE=3`,
  `LS_COMMERCIAL_PROFILE`, `host-commercial`, `reject_plaintext`,
  `allow_legacy_hmac=false`, no silent fallback, no fallback PRNG, no plaintext,
  replay, KAT, `not hardware-tested`, `builtin-unqualified`,
  `LS_CRYPTO_ASSURANCE_EXTERNAL_REVIEWED`,
  `LS_CRYPTO_ASSURANCE_EXTERNAL_AUDITED`, `not formally audited`, no second
  provider, no HSM, no persistent replay, no side-channel proof.
- Commercial profile: `LS_COMMERCIAL_PROFILE` sets
  `LS_REQUIRE_EXTERNAL_CRYPTO_PROVIDER=1`, `LS_MIN_CRYPTO_ASSURANCE=3`,
  `reject_plaintext`, no silent fallback, KAT at provider installation, audited
  entropy. It requires an externally-audited provider; it does not audit Latch.
  No FIPS, Common Criteria, PSA, production, external audit, certification, or
  audited Latch integration claim. Libsodium upstream audit does not audit
  Latch. RustCrypto is reviewed, not formally audited.
- `ports/libsodium` and `ports/mbedtls` are optional provider/transport adapters;
  upstream provider audit does not cover Latch integration, provisioning, key
  storage, or product use.

## Branch protection on `prod`

Current GitHub host settings, not working-tree claims:

- strict required status checks; required context `CI`
- `enforce_admins=true`
- required approvals `2`
- code-owner review required
- last-push approval required
- dismiss stale reviews
- conversation resolution required
- force pushes disabled
- branch deletion disabled

`mergeStateStatus=BLOCKED` or `reviewDecision=REQUIRED` when reviews are
missing. No `Bypass Rules`, no `--admin`, no force push, no branch-protection
change, no `PR -> prod` merge is claimed by this file.

## Not claimed

- OpenSSF Best Practices registration, answers, project id, badge, and ongoing
  maintenance are not done here.
- `Code-Review`, `CII-Best-Practices`, `Contributors`, and host-side review
  history are not granted by repo edits.
- Full git-history secret review is not proven.
- Independent audit is not performed; no audit, certification, FIPS, Common
  Criteria, PSA, SLSA, or external audit claim.
- `not hardware-tested`; no HIL, board revision, SDK, scenario, side-channel
  lab, power-loss hardware, secure-element, or production hardware evidence.
- SLSA provenance is not published; no `.intoto.jsonl`.
- Release SBOM publication is not claimed unless release artifacts contain it.
- Commercial profile still requires an externally-audited provider and evidence
  pack.
- `PR_BODY.md`, `known-gaps.md`, `backlog.md`, `provider-matrix.md`, and
  `not hardware-tested` residual honesty are preserved.
