// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// include/laststate/fault_handler.h
//
// One-call fault-entry install. Wires the architecture/port fault
// vectors to Latch's bounded, allocation-free capture path. Normal
// runtime only (called once at boot); it does not run in the fault
// path and does not allocate.
//
// Heap-free, bounded, deterministic.

#ifndef LASTSTATE_FAULT_HANDLER_H
#define LASTSTATE_FAULT_HANDLER_H

#include "event.h"

/*
 * Installs Latch fault handlers for the current architecture/port.
 *
 * Returns LS_OK when the port wired its vectors, LS_ENOTSUP on
 * hosts/architectures with no installable hardware fault source, and
 * LS_EBUSY if handlers are already installed.
 *
 * Per-port behavior (each is a one-call wrapper; not hardware-tested):
 *   Cortex-M (STM32/RP2040/nRF52/...): prepare retained snapshot,
 *     enable MemManage/BusFault/UsageFault (+SecureFault where
 *     present), point HardFault/MemManage/BusFault/UsageFault/NMI at
 *     the Latch handlers. STM32/RP2040/nRF52 expose
 *     ls_stm32_install_fault_handler()/ls_rp2040_install_fault_handler()/
 *     ls_nrf_install_fault_handler() aliases that call this.
 *   ESP32 (ESP-IDF): the port wraps esp_panic_handler (see
 *     ports/esp-idf); this call is a no-op returning LS_OK.
 */
ls_result_t ls_arch_install_fault_handler(void);

/* Cortex-M implementation backing ls_arch_install_fault_handler(). */
ls_result_t ls_cortex_m_install_fault_handler(void);

#endif
