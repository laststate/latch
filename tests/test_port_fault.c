// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tests/test_port_fault.c
//
// Per-port one-call fault-entry wrappers. NOT hardware-tested.

#include "laststate/fault_handler.h"
#include "stm32_reset.h"
#include "rp_reset.h"
#include "nrf_reset.h"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            return __LINE__;                                                                       \
        }                                                                                          \
    } while (0)

int main(void) {
    /* portable fallback on host + per-port wrappers forward to it */
    ls_result_t r0 = ls_arch_install_fault_handler();
    CHECK(r0 == LS_OK || r0 == LS_ENOTSUP || r0 == LS_EBUSY);
    ls_result_t r1 = ls_stm32_install_fault_handler();
    CHECK(r1 == LS_OK || r1 == LS_ENOTSUP || r1 == LS_EBUSY);
    ls_result_t r2 = ls_rp2040_install_fault_handler();
    CHECK(r2 == LS_OK || r2 == LS_ENOTSUP || r2 == LS_EBUSY);
    ls_result_t r3 = ls_nrf_install_fault_handler();
    CHECK(r3 == LS_OK || r3 == LS_ENOTSUP || r3 == LS_EBUSY);
    return 0;
}
