# Known gaps (not closed by this branch)

Cheap closed now: pinned-provider CI (`security-providers.yml`, libsodium + mbedTLS matrix), `cargo-deny` + `cargo-audit`, provider matrix, `check_safety_rust`, raw `unsafe` FFI contracts, commercial gating rejecting `builtin-unqualified`/`EXTERNAL_REVIEWED`, no claim without test.

## Claim vs test
- No "audited provider" claim beyond **pinned libsodium + tested adapter + upstream audit reference**. `EXTERNAL_AUDITED` is policy; external audit of Latch integration not produced.
- `builtin-unqualified` is dev/constrained; commercial rejects. RustCrypto is `EXTERNAL_REVIEWED`, not audited; commercial rejects.
- `CRC32` is not authentication. LEP v1 unchanged.
- AEAD `event_id` is a keyed HKDF output over `(key, key_id, sequence, plaintext digest)`; it hides payload content, but equal key + sequence + payload yields equal `event_id`. That reveals payload equality under a repeated sequence, not content. Durable sequence/nonce persistence (deferred item 3) reduces this exposure.
- `host-commercial` filtered `latch-crypto-commercial-tests`; full non-commercial suite runs under `host-debug`; `LS_COMMERCIAL_PROFILE` full matrix not complete.
- `cargo test --all-features` locally requires `LATCH_C_LIB_DIR`; `link-c-libsodium` additionally requires `SODIUM_LIB_DIR` + `latch-crypto-libsodium` + libsodium to actually link the audited provider; CI `security-providers.yml` provides pinned libsodium.
- libsodium source hash pinned; local host did not compile libsodium; CI is the gate.

## Deferred (not blockers; funded/structural)
1. External paid crypto audit (integration + key lifecycle + Latch not just libsodium).
2. HSM/secure-element/key protection in RAM; HSM-wrapped AEAD; key ceremony; escrow; `ls_security_set_key` still RAM.
3. Persistent replay + durable nonce; `ls_envelope_replay_t` in-memory; `LS_NONCE_HISTORY_DEPTH=8`; `ls_secure_storage` single nonce; relay replay not durable across restart.
4. Side-channel lab (timing/cache/power); `ls_secure_zero` not proven against LTO; no `memset_s/explicit_bzero` proof.
5. Physical HIL; `not hardware-tested`; ESP32/Cortex-M/RISC-V/Zephyr/mbedTLS/secure element not hardware-qualified.
6. `Miri`, `cargo-fuzz`, `cargo-mutants`, sanitizers nightly; `check_safety_rust` not `cargo-deny` replacement; no `cargo-semver-checks`.
7. 295 C symbols; not 291/291 safe Rust; raw `ffi` security-sensitive `unsafe`; some raw `ls_secure_storage_*`/`ls_powerfail_*`/`ls_spool_*`/`ls_transport_reassembly_*`/`ls_ota_*` not safe-wrapped.
8. `ls_spool_*`, `ls_powerfail_*`, `ls_memory_storage_*`, `ls_flash_*`, `ls_board_*`, `ls_recipes`, `ls_transport_send_fragment*`, `ls_transport_reassembly_*`, `ls_storage_program`, `ls_ota_*` raw or not wrapped.
9. Go `x/crypto` reviewed not formally audited; `protocol/implementations/go` not audited; `relay/spec/lep-crypto.md` frozen; `protocol/spec/*` not changed.
10. `ls_transport_register`/`ls_storage_register` void; `RegistrationGuard` unregister not blocking C; no C thread-safe reentrancy proof.
11. Secure storage rotation/power-loss hardware proof; `ls_secure_storage_rotate_key` not HIL-tested.
12. `ls_security_set_policy` commercial rejects `reject_plaintext=false`; legacy HMAC dev only; no key versioning on wire; `key_id` public authenticated metadata.

## LEP v2 release residual (this RC)
- **Not hardware-tested.** Host-tested only; no physical HIL (no brownout rig, no
  RISC-V/Cortex-M silicon qualification, no ESP32 physical run for TLV23/24).
  TLV23 POWERFAIL_SEAL host-tested only (see registry note).
- **No independent audit.** No independent external security/crypto audit has
  been produced; commercial use rejects `builtin-unqualified`. See
  docs/audits/README.md. No audit is claimed.
- **Ordered merge / signed tag pending.** LEP v2 codegen + live E2E + semantic
  tests are implemented and verified locally; ordered merge + signed
  v2.0.0-rc.1 + Not-0x approval are tracked separately. LS-P1-004 closed with
  live E2E evidence pending ordered merge.
