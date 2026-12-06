# Backlog (funded / structural; not blocking merge)

Each item carries "cost if wrong". Not audit certification.

| # | Issue | Cost if wrong |
|---|-------|---------------|
| 1 | External paid crypto audit: Latch + provider integration + key lifecycle + Rust FFI + Relay | shipped crypto integration unaudited |
| 2 | HSM / secure element for `ls_security_set_key`, AEAD, `ls_secure_storage`, `ls_provisioning_attest`, `ls_secure_element_destroy_key` | key in RAM; no hardware root |
| 3 | Persistent replay + durable nonce: `ls_envelope_replay_t`, `ls_replay_accept`, `LS_NONCE_HISTORY_DEPTH`, `ls_secure_storage`, relay `replay_window` | replay across reboot/restart; nonce reuse |
| 4 | Side-channel lab + `ls_secure_zero` `memset_s`/`explicit_bzero` + no-LTO test | key material exposure/timing |
| 5 | Physical HIL: ESP32/Cortex-M/RISC-V/Xtensa/Zephyr/mbedTLS/secure element/secure storage | `not hardware-tested`; power-loss unproven |
| 6 | `cargo-deny` policy + `cargo-audit` + `cargo-semver-checks` + `cargo-Miri` + `cargo-fuzz` + `cargo-mutants` + sanitizers nightly | supply chain/UB/fuzz regressions |
| 7 | Safe Rust wrappers for remaining raw `ls_*` (`ls_spool`, `ls_powerfail`, `ls_memory_storage`, `ls_flash`, `ls_board`, `ls_ota`, `ls_transport_reassembly`, `ls_secure_storage_t`, `ls_minimal_snapshot` consumers) | `unsafe` misuse; no `check_safety_rust` safe-wrapper proof |
| 8 | `host-commercial` full matrix + libsodium `host-commercial` + `latch-crypto-commercial-tests` expansion + legacy HMAC profile-aware tests | commercial not fully tested |
| 9 | Protocol `encryption.md`/`signatures.md` reconcile; Go `x/crypto` audit status; `relay/spec/lep-crypto.md` frozen wire; `protocol/test-vectors` shared | cross-language misunderstanding; `CRC32` misread |
| 10 | Registration/backend threading contract: `ls_transport_register` void, `ls_storage_register` void, no C unregister blocking, reentrancy proof | data race; `RegistrationGuard` insufficient |
| 11 | `ls_ota` `ls_ota_backend_t.authenticate` trust store; signing key lifecycle; `ls_update_signing_key_id`; `ls_ota_stage_candidate` | unauthenticated firmware update |
| 12 | `ls_security_set_entropy_provider` operational proof; `randombytes_buf`; no `RDRAND` fallback; `ls_secure_element_random` | weak entropy/nonce |

Recommended PR order: pinned-provider CI first; then supply chain; then provider matrix docs; then raw `unsafe` gate; then backlog issues.
