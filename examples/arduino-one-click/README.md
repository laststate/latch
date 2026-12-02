# Arduino one-click

1. Copy `latch/` into your sketch `lib/latch`.
2. Add `-I lib/latch/src` to build flags.
3. Build + upload. On boot it crashes once, spools, and prints a hint.
4. Pipe captured envelope bytes to `latch-dump --explain -`.

NOT hardware-tested; host-tested scaffold. Only ESP32 is physically
qualified. Storage here is retained RAM; add a per-board flash backend
for durable evidence. Constrained profile recommended on small AVR.
