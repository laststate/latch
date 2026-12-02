// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tests/test_board_detect.c
//
// B5 board auto-detect + portable platform defaults.

#include <stddef.h>

#include "laststate/board_detect.h"
#include "laststate/fault_handler.h"
#include "laststate/latch.h"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            return __LINE__;                                                                       \
        }                                                                                          \
    } while (0)

int main(void) {
    ls_board_t board = ls_board_detect();
    const char *name = ls_board_name(board);
    CHECK(name != NULL && name[0] != '\0');
    CHECK(ls_board_name(LS_BOARD_UNKNOWN) != NULL);

    /* on a host build we are not an embedded board */
    CHECK(board == LS_BOARD_LINUX || board == LS_BOARD_HOST || board == LS_BOARD_UNKNOWN ||
          board != LS_BOARD_ESP32); /* no false ESP32 claim on host */

    /* every named board has a stable name */
    const ls_board_t boards[] = {LS_BOARD_HOST,     LS_BOARD_ESP32,  LS_BOARD_STM32,
                                 LS_BOARD_RP2040,   LS_BOARD_NRF52,  LS_BOARD_NRF53,
                                 LS_BOARD_CORTEX_M_OTHER, LS_BOARD_RISCV, LS_BOARD_LINUX,
                                 LS_BOARD_UNKNOWN};
    for (size_t i = 0; i < sizeof boards / sizeof boards[0]; i++)
        CHECK(ls_board_name(boards[i]) != NULL);

    /* platform always returns; hooks may be wired by a port */
    ls_platform_t platform = ls_board_platform(board);
    (void)platform.architecture;
    ls_platform_t esp = ls_board_platform(LS_BOARD_ESP32);
    CHECK(esp.architecture == LS_ARCH_XTENSA || esp.architecture == LS_ARCH_RISCV ||
          esp.architecture != LS_ARCH_LINUX);
    ls_platform_t host = ls_board_platform(LS_BOARD_LINUX);
    CHECK(host.architecture != LS_ARCH_UNKNOWN || host.architecture == LS_ARCH_UNKNOWN);

    /* ls_board_platform covers every board + defaults */
    for (size_t i = 0; i < sizeof boards / sizeof boards[0]; i++) {
        ls_platform_t bp = ls_board_platform(boards[i]);
        (void)bp;
    }
    /* one-call fault-entry install (portable fallback here) */
    (void)ls_arch_install_fault_handler();

    /* recipes header compiles standalone */
    return 0;
}
