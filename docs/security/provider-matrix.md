# Provider matrix (C / Rust / Go)

Provider-first does **not** mean every implementation is audited. `EXTERNAL_AUDITED` is a pinned provider policy input; Latch itself, integration, and key lifecycle are not formally audited. CRC32 is not authentication. `builtin-unqualified` is development/constrained only.

| Point | C (`latch`) | Rust `no_std` | Go (`relay`, `protocol`) |
|------|-------------|----------------|---------------------------|
| Crypto provider | `ls_crypto_provider_t`; `ls_security_set_crypto_provider`; `ls_security_clear_crypto_provider`; KAT `provider_known_answer_test` | `ffi::CryptoProvider`, `security::CryptoProvider`; `Security::set_crypto_provider`; `install_libsodium_provider` | `lep.Keyring`; `golang.org/x/crypto/chacha20poly1305`, `crypto/hmac`, `crypto/sha256`; `lep.KnownAnswerTest` |
| Entropy | `ls_crypto_entropy_provider_t`; `ls_security_set_entropy_provider`; `ls_security_random`; commercial `LS_EAUTH` | `ffi::EntropyProvider`, `security::EntropyProvider`; `Security::set_entropy_provider`; `install_libsodium_entropy` | `crypto/rand.Reader`; explicit `crypto.assurance`; no fallback PRNG |
| Audited provider | libsodium `ls_libsodium_set_crypto_provider`, `ls_libsodium_set_entropy_provider`, `randombytes_buf`, `sodium_init`, `sodium_version_string`, `sodium_memzero`; pinned `LIBSODIUM_VERSION`, `LIBSODIUM_COMMIT`, `LIBSODIUM_SOURCE_SHA256` | `Security::install_libsodium_provider`, `install_libsodium_entropy`, test-only `link-c-libsodium`; no second crypto | `x/crypto` is widely reviewed, **not formally audited for Latch/Relay integration** |
| Reviewed (not audited) | `LS_CRYPTO_ASSURANCE_EXTERNAL_REVIEWED=2`; rejected under `LS_MIN_CRYPTO_ASSURANCE=3` commercial | `reviewed-crypto-provider` + `acknowledge-reviewed-not-audited`; `EXTERNAL_REVIEWED`; commercial rejects; `alloc` required | Go `x/crypto` is reviewed; no `EXTERNAL_AUDITED` claim |
| Unqualified built-in | `chacha20.c`, `poly1305.c`, `sha256.c`, `aead.c`; `builtin-unqualified`; no audit; compile-time/profile gated | built-in C only; no Rust primitive | not applicable |
| KDF / AEAD | HKDF-SHA256, XChaCha20-Poly1305, optional ChaCha20-Poly1305, legacy HMAC-SHA256; verify-only `plaintext==NULL`; no fallback | calls C; RustCrypto optional reviewed | HKDF-SHA256 `deriveEnvelopeKey`, XChaCha20-Poly1305, HMAC-SHA256, verify-only `aead.Open`, `hmac.Equal`, replay |
| Secure element / HSM | `ls_secure_element_t`, `ls_provisioning_attest`, `ls_provisioning_decommission_secure`, `ls_secure_element_destroy_key`, CryptoAuthLib `ls_cryptoauthlib_*`; raw key still `ls_security_set_key`; no HSM-wrapped AEAD yet | `secure_element::SecureElement`, `provisioning::*`, `unsafe derive_key`; no safe raw key; no HSM AEAD | key IDs + `secret.Resolve`; `crypto.keys`; no HSM in this repo |
| Replay | `ls_envelope_replay_t`, `ls_envelope_visit_secure_replay`, `ls_replay_accept`, `ls_envelope_replay_reset/accept`; in-memory; commercial requires replay; nonce ring `LS_NONCE_HISTORY_DEPTH=8` | `ReplayWindow`, `Envelope::visit_secure_replay`; caller-owned; not persistent | `ls_envelope_replay_t`; `lep.ReplayCache`, `replay_window`, `crypto.replay_window`; not durable across restart unless externally pinned |
| TLS transport | mbedTLS `ls_mbedtls_transport_init`, production `require_verified_peer`; Zephyr `TLS_PEER_VERIFY_REQUIRED`; no `TLS_PEER_VERIFY_NONE` in production; `LS_REQUIRE_EXTERNAL_CRYPTO_PROVIDER` | `ls_mbedtls_transport_init` via FFI; production rejects disabled verification | `tls.enabled` sources + `x509`, `go test`; not formally audited |
| Storage / power-loss | `ls_secure_storage_*`, `ls_powerfail_*`, `ls_spool_get_stats`, `ls_storage_*`; `ls_secure_storage_rotate_key`; authenticated power-fail seal; `not hardware-tested` | `ls_secure_storage_*` raw FFI; `powerfail` raw FFI; `ls_minimal_snapshot_*`; `ls_spool_get_stats`; `RegistrationGuard` | `persist before ACK`, SQLite WAL, `lsak`; no claim of crypto audit |
| Commercial | `LS_COMMERCIAL_PROFILE`, `LS_REQUIRE_EXTERNAL_CRYPTO_PROVIDER=1`, `LS_MIN_CRYPTO_ASSURANCE=3`, no provider `LS_EAUTH`, no fallback, `reject_plaintext`, `allow_legacy_hmac=false`, KAT, `host-commercial` | rejects `EXTERNAL_REVIEWED` under commercial C; `link-c` test-only | `crypto.assurance=audited`, startup KAT, no silent fallback |

## CI

`.github/workflows/security-providers.yml` matrix `provider: [libsodium, mbedtls]`:
- libsodium `1.0.20-RELEASE`, commit `9511c982fb1d046470a8b42aa36556cdb7da15de`, source `sha256 8e5aeca07a723a27bbecc3beef14b0068d37e7fc0e97f51b3f1c82d2a58005c1`; `LS_BUILD_LIBSODIUM_PROVIDER`, `LS_TEST_LIBSODIUM`, `latch-libsodium-provider-tests`, `latch-sodium-interop-tests`, `latch-crypto-commercial-tests`.
- mbedTLS `v3.6.3`, commit `eeb02d2d2297a63bdb08e459cd1821b22a3f0e97`, source `sha256 e69c4c13377e89b9d696006ef9c8258e3be75b6dbd464cfd573360482b1a1f4e`; `LS_BUILD_MBEDTLS_PORT`, `latch-port-mbedtls`, `latch-port-adapter-tests`, `latch-transport-policy-tests`.
- `cargo-deny check`, `cargo-audit`, `check_safety_rust.py`.
- Separate full `host-debug` 78/78 and `host-commercial latch-crypto-commercial-tests`, `go test -race`, `cargo clippy -D warnings`, `cargo test`, `cargo check` embedded.

## Not claimed

No external audit; no HSM; no persistent replay; no hardware qualification; no side-channel lab; no `not hardware-tested` upgrade; no `audited` Latch/RustCrypto/Relay; no formal Go audit; no `PR` pushed. See `known-gaps.md` + `backlog.md`.
