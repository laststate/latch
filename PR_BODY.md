# Rust-first Latch + provider-first crypto

## Behavior changed

- `no_std` Rust `laststate-latch` safe facade + raw `unsafe extern "C"` FFI over the shared compact C core. No second crypto implementation. Commercial rejects `builtin-unqualified` and `EXTERNAL_REVIEWED`.
- C additive `ls_crypto_entropy_provider_t` + `ls_security_set_entropy_provider` / clear / ready. libsodium `ls_libsodium_set_crypto_provider` / `ls_libsodium_set_entropy_provider`. Commercial `LS_EAUTH`, no fallback. KAT expanded. HMAC scratch zeroized. Nonce ring critical section. TLS production peer verification. Replay-checked visitor in production. `host-commercial`.
- Relay `crypto.assurance`, startup `lep.KnownAnswerTest`, derived key zeroization, replay; Go `x/crypto` reviewed not audited.
- Tooling: `check_safety_rust.py`, `check_safety_c`, `check_public_api`, `check_test_vector`, `check_release_metadata`, `check_docs`, `minify_sources`, `cargo-deny`, `cargo-audit`, `security-providers.yml`, `rust.yml`, `quality.yml`.
- Docs: `provider-matrix.md`, `known-gaps.md`, `backlog.md`, `crypto-assurance.md`, `audit-evidence.md`, `/security`.

## Checks run (this work)

- `cmake --preset host-debug` + `cmake --build --preset host-debug` + `ctest --preset host-debug`: **78/78**.
- `cmake --preset host-commercial` + `latch-crypto-commercial-tests`: PASS.
- `cargo fmt --check`, `cargo clippy --all-targets --all-features -- -D warnings`, `cargo test`, `cargo test --all-features`, `cargo test --test link_c --features link-c`, `cargo check thumbv7em-none-eabihf`, `cargo check riscv32imac-unknown-none-elf`, `cargo package`.
- `cargo test --all-features` locally needs `LATCH_C_LIB_DIR`; `link-c-libsodium` emits `latch-crypto-libsodium` + `sodium` only when `SODIUM_LIB_DIR` is set with pinned libsodium; CI `security-providers.yml` provides pinned libsodium.
- `python tools/check_safety_c.py`, `check_safety_rust.py`, `check_test_vector.py`, `check_docs.py`, `check_release_metadata.py`, `check_public_api.py`, `test_minify_sources.py`, `check_public_api` **295**.
- `go test -race ./...`.
- `git diff --check`.
- **Not run locally**: pinned-libsodium/mbedTLS CI jobs (added, not executed on host), `cargo-deny`, `cargo-audit`, `cargo-Miri`, `cargo-fuzz`, `cargo-mutants`, external audit, hardware HIL. `not hardware-tested`.

## Compatibility / power-loss / security / footprint

- LEP v1 wire unchanged; `relay/spec/lep-crypto.md` frozen; `protocol/` unchanged. `ls_crypto_provider_t` unchanged; entropy additive. C `ls_transport_register`/`ls_storage_register` void preserved. `ls_default_config` `ls_result_t`, `ls_config_validate` `size_t`, `ls_diagnose` `size_t`.
- Power-loss unchanged: `ls_secure_storage`, `ls_powerfail`, spool; no gate lowered; `reject_plaintext`, no fallback; `not hardware-tested`. No key/captured memory/endpoint added. `Key` zeroized; no `Debug`. Raw `unsafe`.
- Footprint: `no_std` no-alloc default; `reviewed-crypto-provider` requires `alloc`; `host-commercial`; `minify_sources` includes `.rs`. No new default Cargo dependency.
- Security risk closed in code/tests; not proof of audit. **`PR -> prod` requires review.** No push/publish from this worktree. No claim beyond tests.

## Residual honesty (not closed; see `docs/security/known-gaps.md` + `backlog.md`)

1. No external audit. `EXTERNAL_AUDITED` pinned libsodium + upstream reference, not Latch/integration/key-lifecycle audit. RustCrypto `EXTERNAL_REVIEWED`, not audited. Go `x/crypto` reviewed, not formally audited.
2. libsodium pinned CI added; **not executed on this host**; source pin `1.0.20-RELEASE`, commit `9511c982fb1d046470a8b42aa36556cdb7da15de`, sha256 `8e5aeca07a723a27bbecc3beef14b0068d37e7fc0e97f51b3f1c82d2a58005c1`; mbedTLS `v3.6.3`, commit `eeb02d2d2297a63bdb08e459cd1821b22a3f0e97`, sha256 `e69c4c13377e89b9d696006ef9c8258e3be75b6dbd464cfd573360482b1a1f4e`.
3. `cargo-deny` + `cargo-audit` added; not run here. `check_safety_rust` not full `cargo-Miri`/`cargo-fuzz`/`cargo-mutants`.
4. Not 295/295 safe Rust; raw `unsafe` `ls_secure_storage_*`, `ls_powerfail_*`, `ls_spool_*`, `ls_transport_reassembly_*`, `ls_ota_*`, `ls_minimal_snapshot_*`, `ls_transport_*`, `ls_secure_element_*`. `RegistrationGuard` not C-blocking. `ls_security_set_key` still RAM. No HSM AEAD.
5. No persistent replay/nonce. No side-channel proof. No HIL/`not hardware-tested`. No `host-commercial` full matrix.
6. Backlog issues: `docs/security/backlog.md`. Provider matrix: `docs/security/provider-matrix.md`.
