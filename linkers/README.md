# Latch retained / noinit linker helpers

`LS_NOINIT` (include/laststate/noinit.h) places retained data in
`.noinit`. These fragments make that section `NOLOAD`, aligned,
`KEEP`-protected, and expose `__noinit_start` / `__noinit_end`.

## Per board

| board | fragment | retained placement | notes |
| --- | --- | --- | --- |
| generic Cortex-M | `noinit.ld` | `> RAM` `.noinit` `NOLOAD` | verify your startup does not clear `[__noinit_start,__noinit_end)` |
| STM32 | `noinit-stm32.ld` | `> RAM` `.noinit` `NOLOAD` + `KEEP` | add to your `STM32*_FLASH.ld` `SECTIONS` after `.bss`; do not clear in `Reset_Handler`; stack top unaffected |
| RP2040 | `noinit-rp2040.ld` | `> RAM` `.noinit` `NOLOAD` + `KEEP` | add to `memmap_default.ld` `SECTIONS`; pico-sdk does not clear `.noinit` if named distinctly |
| nRF52/53 | `noinit-nrf52.ld` | `> RAM` `.noinit` `NOLOAD` + `KEEP` | add after `.bss`; don't zero; (alternatively use `NRFX_*` retention) |
| ESP32 (ESP-IDF) | `noinit-esp32.ld` | `.rtc_noinit` `> rtc_slow` OR `.noinit > RAM` | ESP-IDF native `RTC_NOINIT_ATTR`/`RTC_DATA_ATTR`; map `.noinit`; see examples/esp32-first-crash |

## Retained RAM storage

Declare caller buffers with `LS_NOINIT`, then:

```c
ls_retained_storage_t storage;
uint8_t retained[LS_RETAINED_SIZE] LS_NOINIT;
ls_retained_ram_storage(&storage, retained, sizeof retained);
```

Retained RAM survives a warm reset, not a power cycle. For durable
crash evidence keep a flash backend (`ls_flash_storage_init` /
`ls_esp32_partition_storage` / `ls_stm32_flash_storage` /
`ls_rp2040_flash_storage` / `ls_nrf_nvs_storage`).

Honesty: fragments are shipped ready; they are **not hardware-tested**
here. Verify section placement, startup non-clearing, and that your
board keeps `> RAM`/`rtc_slow` contents across a warm reset.
