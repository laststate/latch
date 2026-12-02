// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// include/laststate/recipes.h
//
// Header recipes. Copy-paste-ready integration snippets as
// documented blocks + tiny inline helpers. See
// docs/integrate-in-10-minutes.md. No allocation; helpers run in
// normal runtime only. NOT hardware-tested unless the port is.

#ifndef LASTSTATE_RECIPES_H
#define LASTSTATE_RECIPES_H

#include "board.h"
#include "board_detect.h"
#include "capture.h"
#include "fault_handler.h"
#include "latch.h"
#include "memory.h"
#include "noinit.h"
#include "selftest.h"
#include "storage.h"

/* ---- Recipe 1: retained spool in .noinit -------------------------- */
/*
 *   #include "laststate/noinit.h"
 *   static uint8_t s_spool[LS_SPOOL_STORAGE] LS_NOINIT;   // linkers/
 *   ls_retained_storage_t s_retained;
 *   ls_retained_ram_storage(&s_retained, s_spool, sizeof s_spool);
 *   ls_storage_register(&s_retained.backend);
 * (durable crash evidence needs a flash backend; see recipe 2.)
 */

/* ---- Recipe 2: ready flash backend (per board) -------------------- */
/*
 *   ls_flash_storage_t flash; uint8_t ws[4096];
 *   ls_esp32_partition_storage(&flash, &dev, ws, sizeof ws, 4096); // ESP32
 *   ls_stm32_flash_storage(&flash, &dev, ws, sizeof ws, 4096);     // STM32
 *   ls_rp2040_flash_storage(&flash, &dev, ws, sizeof ws, 4096);    // RP2040
 *   ls_nrf_nvs_storage(&flash, &dev, ws, sizeof ws, 4096);         // nRF52/53
 *   ls_storage_register(&flash.backend);
 */

/* ---- Recipe 3: ready transport ------------------------------------ */
/*
 *   ls_sink_transport_t t;
 *   ls_uart_transport(&t, my_uart_write, 0);      // UART byte sink
 *   ls_usb_cdc_transport(&t, my_cdc_write, 0);    // USB-CDC sink
 *   ls_udp_transport(&t, my_udp_datagram, 0);     // UDP datagram sink
 *   ls_transport_register(&t.backend);
 *   // host: ls_stdout_transport(&t); ls_transport_register(&t.backend);
 */

/* ---- Recipe 4: one-call quickstart -------------------------------- */
/*
 *   ls_quickstart_options_t o = { .identity=&id, .platform=&p,
 *       .storage=&storage, .transport=&t.backend, .prepare_capture=true };
 *   ls_quickstart(&o);
 */

/* ---- Recipe 5: what is still missing? ----------------------------- */
/*
 *   ls_diagnostic_t diags[8]; size_t n = ls_diagnose(diags, 8);
 *   // or pre-init: ls_config_validate(&cfg, diags, 8);
 */

/* ---- Recipe 6: auto-detect board + platform ----------------------- */
/*
 *   ls_board_t board = ls_board_detect();            // board_detect.h
 *   ls_platform_t p = ls_board_platform(board);
 */

/* ---- Recipe 7: one-call fault entry ------------------------------- */
/*
 *   ls_arch_install_fault_handler();                 // fault_handler.h
 *   // per-port: ls_stm32_install_fault_handler(); / ls_rp2040_*; / ls_nrf_*;
 */

/* ---- Recipe 8: guided first-crash self-test ----------------------- */
/*
 *   ls_verify_report_t r; ls_verify_first_crash(&r); // selftest.h
 */

/* ---- Recipe 9: retained linker placement -------------------------- */
/*
 *   LS_NOINIT uint8_t retained[N];   // place in .noinit; see linkers/
 *   // include linkers/noinit-<board>.ld fragment; NOLOAD; don't clear.
 */

/* ---- Recipe 10: typed breadcrumbs / metrics (LS_PROFILE_RICH) ----- */
/*
 *   #include "laststate/record.h"
 *   LS_BREADCRUMB_I32("motor", 1, rpm); LS_METRIC_GAUGE("temp_c", t);
 *   LS_METRIC_COUNTER("events", 1); LS_METRIC_HISTOGRAM("lat_us", d);
 *   ls_watchdog_checkpoint_label(7, "comms");     // LS_ENABLE_WATCHDOG_LABELS
 */

#endif
