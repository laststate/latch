# Integrate in 10 minutes

Host-first: **see it in 4 minutes without a board**, then bring a board.
Everything is heap-free, bounded, compile-time-gated. NOT hardware-tested
unless a port says it is; only **ESP32** is physically qualified. New
helpers are opt-in via `LS_PROFILE_*`; `LS_CONSTRAINED_PROFILE` stays tiny.

## On real hardware (physical qualification pending)

The host quickstart above is the **verified** path. **On real hardware**, the
per-board golden path (ESP32 / STM32 / RP2040 / nRF) is **host-verified and
CI-green but awaiting physical qualification**. Run it on your board and submit
evidence: [Community HIL validation](hil-community-validation.md). Only the
ESP32 fixture (2026-07-29, older path) is **physically qualified** today; the
new adapters are `not hardware-tested`. Host-first `laststate mock` /
`laststate verify` works with no board.

## 0. Host, no board, 4 minutes

```sh
# CLI host-first mock + scaffold (npm package not published; build from source first)
git clone https://github.com/laststate/cli.git && cd cli && npm install && npm run build && npm link
cd .. && laststate init --project-name Demo --target host --yes
# or just a mock Trace/Relay:
laststate mock
laststate verify            # inject -> capture -> spool -> decode -> delivered
```

Latch host example: `examples/host`. `laststate mock` runs a mock
Trace/Relay for development. `latch-dump --explain EVENT.lep` annotates
each TLV in plain language.

## 1. Minimal C scaffold (works on host + embedded)

```c
#include "laststate/latch.h"
#include "laststate/board.h"
#include "laststate/fault_handler.h"

static ls_identity_t id = {.project_id="app", .device_id="dev-1",
                           .firmware_build_id="build-0001"};
static uint8_t spool[65536];                 /* >= ls_storage_required_size() */

ls_result_t ls_init_minimal(ls_retained_storage_t *s, ls_sink_transport_t *t,
                            uint32_t (*now_ms)(void *)) {
    ls_platform_t p = {0}; p.timestamp_ms = now_ms; /* wire board defaults */
    p.architecture = ls_board_platform(ls_board_detect()).architecture;
    ls_arch_install_fault_handler();                /* one-call fault entry */
    ls_config_t cfg; ls_default_config(&cfg, &id, &p);
    if (ls_init(&cfg) != LS_OK) return LS_EINVAL;
    if (ls_retained_ram_storage(s, spool, sizeof spool) != LS_OK) return LS_EINVAL;
    ls_storage_register(&s->backend);
    /* ready transport: ls_uart/ls_usb_cdc/ls_udp sink, or ls_stdout on host */
    ls_transport_register(&t->backend);
    ls_capture_minimal_prepare();
    return ls_boot();
}
```

Or `ls_quickstart(&opts)`. After init, `ls_diagnose()` lists what is
still missing; `ls_config_validate(&cfg,...)` validates pre-init.

## Per board

### ESP32 (ESP-IDF) — physically qualified
- Component: `idf_component_register(... REQUIRES latch)`.
- `ls_esp32_partition_storage(&f, &dev, ws, sizeof ws, 4096)`;
  partition `latch` (see `examples/esp32-first-crash`, `partition.csv`,
  `linkers/noinit-esp32.ld`, `RTC_NOINIT_ATTR`).
- `ls_platform_t` from `ls_esp32_*`: `esp_timer_get_time`, `esp_restart`,
  `portENTER_CRITICAL`; reset `ls_esp_idf_reset_info`.
- Fault: `ls_arch_install_fault_handler()` (wraps `esp_panic_handler`,
  see `ports/esp-idf` + `linkers/noinit-esp32.ld`).

### STM32 — NOT hardware-tested
- `ls_stm32_flash_storage(...)`; `ls_stm32_reset_*`; `ls_stm32_install_fault_handler()`.
- Add `linkers/noinit-stm32.ld` after `.bss`; don't clear `.noinit` in
  `Reset_Handler`; stack at top of RAM.
- `HAL_GetTick` timestamp; `NVIC_SystemReset` reset.

### RP2040 — NOT hardware-tested
- `ls_rp2040_flash_storage(...)`; `ls_rp2040_install_fault_handler()`.
- `linkers/noinit-rp2040.ld`; `time_us_64`/`time_us_32`; watchdog reboot.

### nRF52 / nRF53 — NOT hardware-tested
- `ls_nrf_nvs_storage(...)`; `ls_nrf_install_fault_handler()`.
- `ls_nrf_reset_*`; `nrfx_rtc`; `NVIC_SystemReset`; `linkers/noinit-nrf52.ld`.

### Other Cortex-M — NOT hardware-tested
- `ls_cortex_m_install_fault_handler()` / `ls_arch_install_fault_handler()`.
- `ls_stack_canary_arm(...)` (`LS_PROFILE_RICH` + `LS_ENABLE_STACK_CANARY`).

## 10-minute checklist
1. `ls_default_config` + port `ls_platform_t` (or `ls_board_platform(ls_board_detect())`).
2. `ls_arch_install_fault_handler()`.
3. `ls_retained_ram_storage` (LS_NOINIT + `linkers/noinit-*.ld`) **or**
   per-board flash `ls_*_flash_storage`/`ls_esp32_partition_storage`/
   `ls_nrf_nvs_storage`, capacity >= `ls_storage_required_size()`.
4. `ls_transport_register` a ready `ls_*_transport`.
5. `ls_capture_minimal_prepare()` + `ls_boot()`.
6. `ls_diagnose()` -> zero findings.
7. `ls_verify_first_crash(&report)` (or `laststate verify`) -> all true.
8. `latch-dump --explain` a produced envelope.

Recipes: `include/laststate/recipes.h`. Footprint:
`docs/footprint.md`, `python tools/footprint_table.py`. Arduino:
`examples/arduino-*`. PlatformIO: `examples/platformio-link-check`.
