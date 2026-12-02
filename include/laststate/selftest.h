// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// include/laststate/selftest.h
//
// Power-on self-test API. A short, deterministic suite that runs
// before Latch is marked healthy; its result is part of every
// envelope's identity block.
//
// Heap-free, bounded, deterministic.

#ifndef LASTSTATE_SELFTEST_H
#define LASTSTATE_SELFTEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "event.h"

typedef ls_result_t (*ls_selftest_fn)(void *context);

typedef struct {
    uint16_t id;
    const char *name;
    ls_selftest_fn run;
    void *context;
    bool required;
} ls_selftest_case_t;

typedef struct {
    size_t registered;
    size_t passed;
    size_t failed;
    uint32_t failed_required_mask;
} ls_selftest_report_t;

ls_result_t ls_selftest_register(const ls_selftest_case_t *test);
ls_result_t ls_selftest_run(ls_selftest_report_t *report);
void ls_selftest_clear(void);

/*
 * Guided first-crash self-test (host + board, NOT in the fault path):
 * inject -> capture -> spool -> decode -> delivered.
 *
 * Requires ls_init + ls_boot + a registered storage backend sized at
 * least ls_storage_required_size(); a transport is optional (delivery
 * is checked only when one is registered).
 */
typedef struct {
    bool storage_ok;
    bool injected;
    bool captured;
    bool spooled;
    bool decoded;
    bool delivered;
    ls_result_t result;
} ls_verify_report_t;

ls_result_t ls_verify_first_crash(ls_verify_report_t *report);

#endif
