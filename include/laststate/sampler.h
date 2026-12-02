// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// include/laststate/sampler.h
//
// Automatic health/power/thermal sampler. A board wires a periodic
// tick (or calls ls_sampler_tick from any existing periodic context);
// Latch polls health and, when LS_ENABLE_POWER_SAMPLES is on, samples
// power/thermal through a board-provided reader. No user sampling
// code, no allocation.
//
// Normal runtime only; nothing here runs in the fault path.
// Heap-free, bounded, deterministic.

#ifndef LASTSTATE_SAMPLER_H
#define LASTSTATE_SAMPLER_H

#include <stdbool.h>
#include <stdint.h>

#include "event.h"
#include "health.h"

/* Board-provided power/thermal reader. Fill `sample`; return LS_OK to
   record it. NULL samples are skipped. */
typedef ls_result_t (*ls_power_read_fn)(void *context, ls_power_sample_t *sample);

/* Starts periodic sampling. `period_ms` must be > 0. `read_power`
   may be NULL to sample only health. */
ls_result_t ls_sampler_start(uint32_t period_ms, ls_power_read_fn read_power, void *context);
void ls_sampler_stop(void);

/* Advances the sampler. Safe to call every loop; it only samples when
   `period_ms` has elapsed since the last sample. Returns LS_OK when a
   sample was taken (or none due yet returns LS_OK), LS_EINVAL when not
   started. `now_ms` is the current monotonic time; pass 0 to use
   ls_uptime_ms(). */
ls_result_t ls_sampler_tick(uint32_t now_ms);

/* Number of periodic samples taken since ls_sampler_start. */
uint32_t ls_sampler_count(void);

#endif
