# Integration overview

Latch produces LEP v2 envelopes for the Last State stack; v1 remains readable
for fielded firmware that has not yet upgraded:

```
Device (Latch) → stream/UART/TCP → Relay → Trace
```

## LastState components

| Component | Role | Public status on 2026-12-06 |
| --- | --- | --- |
| Protocol | LEP v2 product wire and golden vectors (v1 decode-only) | Public; the normative Latch-facing contract is the protocol repository |
| Relay | Edge ingest, validation, durable spool, acknowledgement and delivery | Private and not publicly released |
| Trace | Backend storage, workers and UI | Private and not publicly released |

Latch has no build or runtime dependency on the private repositories. A
collector can integrate through the public LEP, stream-framing and LSAK
contracts.

## Contract points

- LEP magic `LSTP`, 24-byte header, CRC-32/IEEE
- Version byte `2` emitted; `1` accepted for decode; any other version rejected
- Flags known-mask `0x1F` (bit 3 TRUNCATED, bit 4 COMPRESSED)
- Architecture codes 0–4 (unknown, cortex-m, riscv, xtensa, linux)
- TLV types 1–24 as in `include/laststate/envelope.h` and the protocol registry
- Version-bound HKDF: `laststate/latch/envelope/v1` vs `.../v2`
- Stream framing: `"LS"` prefix + LEP + CRC; optional LSAK acknowledgements

See [lep-v2.md](lep-v2.md) and
[`stream_transport.h`](../include/laststate/stream_transport.h) for normative
Latch-facing details.
