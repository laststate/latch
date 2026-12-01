# Known limitations and open release gates (v1.0.0)

This document records what v1.0.0 does **not** claim, and the gates that remain
open. It is the honest counterpart to the release notes. Items here are required
before Latch may be described as qualified for production on a given board or as
an LTS release.

## External review (blocker for a production claim)
- **Independent cryptographic, side-channel and provisioning review** is pending.
  Repository tests are not an audit or certification (`docs/production-readiness.md`,
  `docs/assurance.md`). Required before a product release.

## Hardware qualification
- Only **ESP32** is physically HIL-qualified. Every other supported board is
  **emulator-tested (Renode) only** — not physical-board qualification.
- **Automatic Xtensa panic-frame capture** is an integration boundary on ESP32 and
  has not been re-qualified on physical HIL.
- **Power-fail seal (LEP TLV 23)** is implemented and host-tested only. No
  physical brownout run exists yet: no programmable-supply ramp/cut evidence,
  no measured `vcap_mv` threshold per board, no SPI-FRAM or single-shot Flash
  slot claim. The run procedure is staged at `hil/brownout_seal/README.md`
  with evidence marked NOT RUN. Treat the seal as experimental until that
  fixture reports PASS on the exact board, revision, SDK, and toolchain.
- Per-board physical HIL, and vendor TLS/BLE/LoRaWAN/CAN/secure-element/TrustZone
  qualification remains product-qualification work.

## LTS eligibility gates (from `docs/lts-policy.md`)
1. At least three physically qualified configurations across ≥2 CPU architectures
   and ≥2 flash implementations — **not met** (1 qualifies).
2. 90 consecutive days without an unresolved critical regression — **not met**
   (window not started/recorded).
3. Published independent external security review under `docs/audits` — **not met**.
4. Release artifacts, SBOM, provenance, package metadata, downgrade behavior,
   migration notes and every claimed HIL record pass the release checklist —
   partially met; HIL records are honest but limited.

## Interfaces that are declared but not implemented

- `include/laststate/dna.h` and `include/laststate/anomaly.h` are installed by
  `install(DIRECTORY include/laststate ...)` but their functions (`dna_capture`,
  `anomaly_init`, ...) have **no implementation and no CMake target**. The
  `LS_ENABLE_DNA` / `LS_ENABLE_ANOMALY` switches are not defined in
  `include/laststate/config.h`, and the source files under `src/capture/` are
  not compiled. Treat these headers as **reserved placeholders**: do not call
  them. `tools/check_public_api.py` only tracks `ls_*` symbols, so this gap is
  not covered by the public-API gate. They are intentionally kept for source
  compatibility until a maintainer either finishes or removes them.

## Threat boundaries worth reading before deployment

- **LSAK ACKs are unauthenticated.** A 12-byte ACK is parsed and can make the
  device treat an envelope as delivered; an attacker on the link can forge an
  ACK and cause loss of evidence (integrity DoS). The threat model assumes a
  trusted collector link; a v2 MAC binding the ACK to the envelope tag is not
  implemented.
- **Receiver replay state is volatile.** The 64-entry window is in-memory only.
  A collector restart accepts the first envelope from a device again; persist
  `highest_sequence` in the collector if that matters.
- **`ls_envelope_visit()` ignores `reject_plaintext`.** Collectors must call
  `ls_envelope_visit_secure()`; the header now carries an explicit
  `RECEIVE PATH` warning, and the redteam `plaintext` case asserts that the
  secure path refuses unauthenticated plaintext. The plain visit remains a
  footgun for new integrations.
- **Secure-storage images have no anti-rollback counter.** `load_image()`
  accepts any generation whose tag verifies; there is no monotonic counter in
  a secure element or OTP region. An attacker with physical flash access can
  restore an older, authentic image. The threat model treats physical flash
  replacement as out of scope; a hardware counter is a v2 design decision and
  is not implemented.
- **The payload CRC-32 sits outside the AEAD AAD.** It is checked before the
  tag, so flipping it yields a rejection (integrity DoS), not plaintext
  disclosure or a forged authenticated record. Including those four bytes in
  the AAD is a v2 format change and is deliberately not done in v1.
- **`spool_append()` accepts plaintext even with a security policy armed.** That
  is deliberate on the device side (capture must not be lost) and shifts
  enforcement to the collector.
- **Reference collector is not production ingest.** `tools/latch_collector.py`
  checks framing and CRC but not HMAC/Poly1305. With `--strict-replay`, a
  forged envelope with a high sequence can poison the volatile window for a
  `device_id` taken from an unauthenticated TLV. Do not expose it outside a
  trusted lab network.
- **Stack budget is not measured per profile.** Identity plus CPU writers can
  put roughly 1.5–2 KB on the stack during encode; this matters on Cortex-M0
  with a 1 KB MSP. `ROADMAP.md` tracks per-profile measurement.

## Release status

- The 1.0 **wire/runtime line** is described as stable in `ROADMAP.md`, while
  the newest **published tag** is `v1.0.0-rc.2` (see `README.md` and
  `tools/check_release_metadata.py`). A signed stable `v1.0.0` tag has not been
  created yet; the metadata checker intentionally validates the tagged
  pre-release until that happens.

## Process
- 1.x stable tags must be **cryptographically signed**; the signed `v1.0.0` tag is
  created at tag time by the maintainer (`docs/releasing.md`).
- The Relay v1.0.0 waits on Latch/Trace E2E, HIL, protocol freeze and security
  review; coordinate the cross-repo release.
