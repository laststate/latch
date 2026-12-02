# Community hardware-in-the-loop (HIL) validation

**Status: OPEN CALL.**

The integration experience (golden path) is host/emulator-tested and CI-green,
but **NOT physically qualified** on the new adapters. Only the dated
**ESP32-D0WD-V3 rev 3.1 / ESP-IDF 5.5.0** fixture
(`hil/esp32_relay/EVIDENCE.md`, 2026-07-29, older capture path) is physically
qualified. We welcome reproducible **physical** evidence from anyone who owns
the hardware.

## What we accept

A submission must let a maintainer reproduce the result **without trusting the
submitter**. Required fields (copy the template below):

- board + revision + flash size
- SDK / framework + version
- toolchain + version
- Latch commit SHA
- exact commands
- raw envelope (`.lep`) + its sha256
- decoded output (`latch-dump --explain`)
- video of crash → reboot → decode + its sha256
- durable-ACK yes/no
- time-to-first-decode
- physical-hardware attestation + handle

## What does NOT count

- Emulator / QEMU / Renode runs presented as physical (label them `emulator`).
- "It worked" without raw envelope + decoded output + video + checksums.
- Edited / trimmed video hiding the reboot or the decode.
- Unknown board revision / SDK / toolchain / commit.

## Review & promotion

A maintainer reproduces the commands on the same board / SDK / toolchain (or
reviews raw + video + checksums), and **only then** updates the matrix row to
physically qualified with date + scope. Promotion is a **maintainer action**;
it is **never automatic from a PR**. New adapters stay `not hardware-tested`
until such reviewed evidence exists. The existing ESP32 (2026-07-29, older
path) row is unchanged.

## How to submit

Open an issue with the template, or open a PR adding
`hil/boards/<board>/evidence/` with the fields above.

### Submission template

```text
board:
revision:
flash_size:
sdk_framework:
sdk_version:
toolchain:
toolchain_version:
latch_commit:
commands:
raw_envelope_sha256:
decoded_output:
video_url:
video_sha256:
durable_ack:
time_to_first_decode:
attestation: I ran this on physical hardware. @handle
```

See the [HIL guide](hil.md), the
[hardware compatibility matrix](hardware-compatibility.md), and
[`hil/qualification-matrix.json`](../hil/qualification-matrix.json)
(`python tools/check_hil_matrix.py`).
