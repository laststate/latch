// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// include/laststate/platform.h
//
// Runtime configuration types. The platform descriptor and the runtime
// config live here so a board port can describe its clock, reset, and
// critical-section hooks without pulling in the whole umbrella header.
//
// Heap-free, bounded, deterministic.

#ifndef LASTSTATE_PLATFORM_H
#define LASTSTATE_PLATFORM_H

#include <stdint.h>

#include "event.h"
#include "identity.h"

typedef uint32_t (*ls_timestamp_fn)(void *context);
typedef void (*ls_reset_fn)(void *context);
typedef void (*ls_critical_fn)(void *context);

typedef struct {
    const ls_identity_t *identity;
    ls_architecture_t architecture;
    const char *rtos;
    const char *region;
    const char *device_group;
    ls_timestamp_fn timestamp_ms;
    void *timestamp_context;
    ls_reset_fn reset;
    void *reset_context;
    ls_reset_info_t (*reset_info)(void *context);
    void *reset_info_context;
    ls_critical_fn enter_critical;
    ls_critical_fn leave_critical;
    void *critical_context;
} ls_config_t;

#endif
