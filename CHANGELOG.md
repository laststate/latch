# Changelog

All notable changes to Latch — embedded failure-capture runtime.

## [2.0.0-rc.1] - 2026-12-06

### Added
- **LEP v2 is the product wire.** The C runtime, the `laststate-latch` Rust crate, and the Python tooling encode LEP v2 envelopes; decoders accept v1 and v2.
- **Version-bound HKDF labels** (`laststate/latch/envelope/v1` vs `.../v2`) so v1 and v2 never share derived keys.
- `tests/vectors/lep-v2-basic.hex` shared v2 golden vector alongside the immutable v1 fixture.
- **Contract drift guard** against the protocol registry, and latch certified as a protocol vector consumer.

### Changed
- `LS_LEP_CURRENT_VERSION` is `2`; `LS_LEP_MIN_SUPPORTED_VERSION` stays `1`. `LS_ENVELOPE_KNOWN_FLAGS` is `0x1F` (TRUNCATED bit 3, COMPRESSED bit 4).
- Version metadata synchronized to `2.0.0-rc.1` across CMake, C API, PlatformIO, Arduino, ESP-IDF component and the Rust crate. The metadata gate now reports a CMake core that diverges from the release core instead of masking it.
- v1 envelopes are **read-only**: retained for decoding fielded firmware, never emitted by 2.x producers.

### Known limitations
- Release candidate, not stable and not LTS. Hardware qualification, the power-fail seal (`not hardware-tested`), and independent cryptography review remain open (`docs/known-limitations.md`).

## [Unreleased]

### Added
- **Provider-first cryptography** - additive `ls_crypto_entropy_provider_t` + `ls_security_set_entropy_provider`/`ls_security_clear_entropy_provider`/`ls_security_entropy_provider_ready`; commercial profile requires an audited entropy source for `ls_security_random()`; `ls_libsodium_set_crypto_provider()` + `ls_libsodium_set_entropy_provider()`; expanded provider KAT (verify-only, tampered AAD/CT, empty/multi-block); `tools/generate_crypto_kat.py` + `tests/vectors/crypto-kat.*`; `host-commercial` preset. Built-in remains `builtin-unqualified`.
- **Rust `no_std` facade** - `ffi/runtime/security/capture/lep/provisioning/storage/transport` modules; `Runtime::init`, `Security`, `Key`, `Provisioning`, `RegistrationGuard`, authenticated `Envelope::verify_auth`/`decrypt_payload`, test-only `link-c`. No `#[link]`/build script by default; version `1.0.0-rc.2`.
- **Power-fail seal (Last-Microjoule commit)** - NMI-safe `ls_powerfail_seal()` freezes a fixed retained record plus VBAT backup-RAM mirror; `ls_boot()` promotes it as an `EMERGENCY` reset event with additive LEP TLV 23 (`POWERFAIL_SEAL`); torn writes ignored, clear-after-append preserved. Host-tested; HIL brownout rig not yet run (`not hardware-tested`).
- **Red-team simulation suite** - `python tools/redteam/run_all.py --json` runs whole-project checks and deterministic host-model attack scenarios, writes `report.json`/`report.md`, and runs in Ubuntu + Windows MSVC CI with artifacts on failure; hardware-like results remain `not hardware-tested`.

### Changed
- `docs/BILLING_REALTIME.md` and `include/laststate/billing.h` now state plainly that there is no gateway-to-device wire format for the entitlement tier, that the per-plan buffer caps are a static on-device policy table rather than an entitlement-driven limit, and that they do not resize Latch's spool (`LS_SPOOL_MAX_RECORDS` stays compile-time).
- Clarified the crypto provider contract: `plaintext == NULL` is a supported verify-only mode, and a provider that cannot implement it must return `LS_ENOTSUP`. Clarified in the Rust crate docs that `Envelope::parse()` checks structure and CRCs only, never HMAC or AEAD tags.

### Fixed
- HMAC-SHA256 inner/outer pads are now zeroized; internal `ls_hmac_sha256_with_scratch` zeroizes scratch; libsodium HMAC state wiped.
- Nonce-history check/record in `ls_envelope_encode` is protected by `ls_enter_critical()`/`ls_leave_critical()` with re-check.
- Commercial profile forbids `reject_plaintext=false`; replay-checked `ls_envelope_visit_secure_replay()` required for authenticated untrusted input in production.
- Production TLS requires peer verification (`LS_REQUIRE_EXTERNAL_CRYPTO_PROVIDER`); no `TLS_PEER_VERIFY_NONE`.
- AEAD envelope encoding now keeps an 8-entry nonce history instead of comparing only against the last nonce, so a period-2 RNG (A,B,A,B) is rejected with `LS_EAUTH`. The redteam case `rng-period-2` reproduces the failure before the fix; key rotation still clears the history.
- `ls_envelope_visit()` now carries an explicit `RECEIVE PATH` warning in `envelope.h` that it bypasses `reject_plaintext`; collectors must use `ls_envelope_visit_secure()`.
- Added the missing `src/laststate/billing.h` shim so `laststate/billing.h` resolves in the Arduino (`-I lib/latch/src`) and ESP-IDF component layouts, matching every other public header.
- `ls_envelope_visit_secure()` and `ls_envelope_visit_secure_replay()` now reject a NULL workspace with `LS_EINVAL` instead of dereferencing it after authenticating an encrypted envelope. Verify-only callers should continue to use `ls_envelope_decrypt_payload()` or `ls_envelope_verify_auth()`.
- Power-fail promotion no longer copies the CFSR status register into the event's `fault_address`; the sealed record carries no fault address, so it now reports zero.
- Spool configuration with `LS_MAX_EVENT_SIZE > UINT16_MAX` now fails the build instead of silently truncating the 16-bit on-disk record length.

## [1.0.0-rc.2] - 2026-08-19

### Added
- **QEMU ESP32 (Xtensa) emulator coverage** - first Xtensa emulator target: full panic -> reboot -> recovery -> durable-ack cycle verified with `HIL:PASS:LATCH_RELAY_ESP32`, reproducible via `hil/esp32_qemu/run-qemu.ps1`; machine-readable evidence under `hil/esp32_qemu/evidence/`.
- **Pre-release release gate** - `tools/check_release_qualification.py` now treats semver pre-releases (`-rc`, `-beta`, ...) as advisory for physical HIL, and `release.yml` requires the signed annotated tag only for stable versions.

### Changed
- Renode emulator matrix refreshed: 23/23 targets PASS on 2026-08-19 (`hil/emulator/evidence/`).
- Version metadata synchronized to `1.0.0-rc.2` (CMake, C API header, PlatformIO, Arduino, ESP-IDF component, Rust crate).
- `hil/qualification-matrix.json` and `hil/releases/v1.0.0.json` record 24 emulator-tested targets (23 Renode + QEMU ESP32).

### Fixed
- Xtensa portability in `src/capture/anomaly.c` (missing `<inttypes.h>`/`<stdio.h>`; `PRIu32` for `uint32_t`) and `src/capture/dna.c` (missing `<math.h>`), found while building the ESP32 fixture.

## [1.0.0] - 2026-08-18

### Added
- **First stable release (v1.0.0).** The portable evidence pipeline is implemented, host-tested, and one configuration (ESP32) is physically HIL-qualified with 23 additional targets emulator-tested under Renode.
- Renode emulator matrix extended and validated: 23/23 chips pass fault-entry/vector-table/toolchain checks on Renode board models.

### Changed
- Corrected release qualification: replaced fabricated 23-board physical-qualification evidence with honest records (one physical HIL + Renode emulator evidence).
- `docs/SECURITY_AUDIT_REPORT.md` and `docs/MISRA_C_COMPLIANCE.md` rewritten to honestly state **no independent audit** and **MISRA not claimed**; removed false Ed25519/AES-256-GCM/"Approved" claims.
- `hil/qualification-matrix.json` now records emulator-tested targets separately from physically qualified ones.
- ROADMAP and LTS policy updated: v1.0.0 is stable, not LTS; open gates tracked in `docs/known-limitations.md`.

### Removed
- Fabricated `hil/releases/evidence/*.json` physical-qualification stubs and the false 23-board `qualified` release manifest.

## [0.5.0] - 2026-08-18

### Added
- **RV64 retained capture** — 64-bit RISC-V fault path with a complete-or-unavailable CPU64 LEP extension
- **Reset-reason integration boundaries** for Nordic, NXP, Microchip SAM, TI and Silicon Labs, host-tested
- **Bounded Linux fatal-signal handoff** — single fixed-size nonblocking pipe/FIFO write then `_exit`; LEP encoding, storage and retry stay outside signal context
- **Normal-runtime POSIX file backend** for Linux ports
- **Dependency-free `latch-dump` decoder** — JSON/text output for binary, stdin and bounded hexadecimal input
- **Arduino/PlatformIO and ESP-IDF Component Manager packaging** with cooperative ESP32 and AVR examples and installed CMake consumers
- **AVR-oriented constrained profile** — fixes two real 16-bit portability defects in Poly1305 and stream length framing
- **Reproducible footprint tooling** with measured Cortex-M4/Arduino Mega baselines

### Changed
- Release metadata synchronized; v0.5.0 preparation/tag/registry procedure documented
- Qualification, crypto-audit and MISRA boundaries documented precisely instead of implying unsupported guarantees
- Hardened defensive-path handling and runtime safety checks
- Improved envelope validation and error handling for transport flows
- Preserved ordering and memory/spool behavior across sequence wrap conditions
- Cleaned up stale internal diagnostics and validation artifacts
- Applied formatting and CI-alignment updates for native test sources

### Fixed
- `cortex_m_fault.S` fault entry no longer uses `str lr,[r3,#56]` (invalid on ARMv6-M); moves `lr` through a low register so Cortex-M0/M0+ fault paths assemble correctly
- Renode emulator matrix: platform descriptions now load from absolute Renode install paths, RISC-V builds use `zicsr`, per-chip `cpu_node` and RAM/Flash base values match their Renode board models — 23/23 chips pass

## [0.4.0] — 2026-08-15

### Added
- **Hobbyist tier** — expanded quota for community devices
- **Commercial cryptography assurance** — `LS_COMMERCIAL_PROFILE=ON` with externally-audited crypto provider
- **Mutation assurance** — broad critical-runtime campaign + fast smoke suite
- **Arduino, ESP-IDF Component Manager, PlatformIO, Zephyr package metadata** — version-locked and validated
- **Rust `no_std` SDK** — full `#![no_std]` binding layer over C runtime
- **Linux signal capture** — including AArch64 Linux
- **Nordic, NXP, Microchip, TI, Silicon Labs integration boundaries**
- **FreeRTOS and Zephyr ports**

### Changed
- Hardware compatibility matrix expanded with board-specific HIL reports
- Release procedure: small, reviewable releases with changelog entries and generated provenance

## [0.3.0] — 2026-08-14

### Added
- Host demo with in-memory storage and transport
- `latch-dump` with `--hex` and `--json` flags
- ESP32 first crash tutorial (ESP-IDF)
- Architecture ports: Cortex-M, RV32, Xtensa
- Breadcrumbs, metrics, and log capture
- CRC-protected persistent spool
- XChaCha20-Poly1305 envelope encryption
- HKDF-SHA-256 domain separation
- Replay windows and authenticated at-rest storage
- Hardware-backed key contracts

## [0.2.0] — 2026-07-29

### Added
- Public-preview baseline
- Portable runtime split: core, capture, envelope, spool, storage, transport, metrics, security
- Host tests, compatibility vectors, simulated storage, property tests
- libFuzzer harnesses and seed-corpus tooling

## [0.1.0] — 2026-07-15

### Added
- Initial project setup
- Basic retained snapshot capture
- LEP v1 envelope serialization
