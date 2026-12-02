// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// include/laststate/board_detect.h
//
// Board auto-detection. Compile-time target macros select the
// architecture + ready-made platform; a port can provide a strong
// ls_platform_t. Normal runtime only; no allocation.
//
// Heap-free, bounded, deterministic.

#ifndef LASTSTATE_BOARD_DETECT_H
#define LASTSTATE_BOARD_DETECT_H

#include "board.h"

typedef enum {
    LS_BOARD_HOST = 0,
    LS_BOARD_ESP32,
    LS_BOARD_STM32,
    LS_BOARD_RP2040,
    LS_BOARD_NRF52,
    LS_BOARD_NRF53,
    LS_BOARD_CORTEX_M_OTHER,
    LS_BOARD_RISCV,
    LS_BOARD_LINUX,
    LS_BOARD_UNKNOWN
} ls_board_t;

/* Board chosen at compile time from target macros. */
ls_board_t ls_board_detect(void);
const char *ls_board_name(ls_board_t board);

/* Ready-made ls_platform_t for `board`. Ports fill timestamp/reset/
   reset_info/critical with port defaults when their SDK is present;
   otherwise returns portable defaults (caller wires remaining hooks).
   Always returns LS_OK; inspect with ls_diagnose(). */
ls_platform_t ls_board_platform(ls_board_t board);

#endif
