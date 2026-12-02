// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// arch/cortex-m/ls_fault_install.c
//
// One-call Cortex-M fault-entry install. NOT hardware-tested on this
// build; provided for STM32 / RP2040 / nRF52 / other Cortex-M ports.
//
// Normal runtime only; not called from the fault path; no allocation.

#include "cortex_m.h"

#include "laststate/fault_handler.h"

/* SCB->SHCSR: enable MemManage/BusFault/UsageFault escalation. */
#define LS_SCB_SHCSR ((volatile unsigned int *)0xE000ED24u)
#define LS_SCB_SHCSR_MEMFAULTENA (1u << 16)
#define LS_SCB_SHCSR_BUSFAULTENA (1u << 17)
#define LS_SCB_SHCSR_USGFAULTENA (1u << 18)

ls_result_t ls_cortex_m_install_fault_handler(void) {
    /* Prepare the bounded retained snapshot + emergency stack. */
    ls_cortex_m_init();
    /* Enable configurable faults so MemManage/BusFault/UsageFault
       reach Latch instead of escalating straight to HardFault. */
    ls_cortex_m_enable_configurable_faults(true);
    *LS_SCB_SHCSR |= LS_SCB_SHCSR_MEMFAULTENA | LS_SCB_SHCSR_BUSFAULTENA | LS_SCB_SHCSR_USGFAULTENA;
    return LS_OK;
}

/* Cortex-M ports satisfy the portable one-call contract. */
ls_result_t ls_arch_install_fault_handler(void) {
    return ls_cortex_m_install_fault_handler();
}
