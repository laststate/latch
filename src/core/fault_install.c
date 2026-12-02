// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// src/core/fault_install.c
//
// Portable fallback for ls_arch_install_fault_handler(). A board
// port provides a strong definition; this keeps hosts and unknown
// architectures linkable. Normal runtime only; not in the fault path.
//
// Heap-free, bounded, deterministic.

#include "laststate/fault_handler.h"

#if defined(__GNUC__) || defined(__clang__)
#define LS_WEAK __attribute__((weak))
#else
#define LS_WEAK
#endif

/* Hosts/unknown targets have no installable hardware fault source. */
LS_WEAK ls_result_t ls_arch_install_fault_handler(void) {
    return LS_ENOTSUP;
}
