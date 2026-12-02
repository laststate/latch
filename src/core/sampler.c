// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// src/core/sampler.c
//
// Automatic health/power/thermal sampler. Normal runtime only;
// nothing here runs in the fault path; nothing here allocates.
//
// Heap-free, bounded, deterministic.

#include "internal.h"

#include "laststate/sampler.h"

static bool sampler_active;
static uint32_t sampler_period_ms;
static uint32_t sampler_last_ms;
static uint32_t sampler_count;
static ls_power_read_fn sampler_read_power;
static void *sampler_context;

ls_result_t ls_sampler_start(uint32_t period_ms, ls_power_read_fn read_power, void *context) {
    if (!period_ms)
        return LS_EINVAL;
    sampler_period_ms = period_ms;
    sampler_read_power = read_power;
    sampler_context = context;
    sampler_count = 0u;
    sampler_last_ms = ls_uptime_ms();
    sampler_active = true;
    return LS_OK;
}

void ls_sampler_stop(void) {
    sampler_active = false;
    sampler_read_power = NULL;
    sampler_context = NULL;
}

ls_result_t ls_sampler_tick(uint32_t now_ms) {
    if (!sampler_active)
        return LS_EINVAL;
    if (!now_ms)
        now_ms = ls_uptime_ms();
    /* unsigned wraparound-safe elapsed */
    if ((uint32_t)(now_ms - sampler_last_ms) < sampler_period_ms)
        return LS_OK;

    sampler_last_ms = now_ms;
    sampler_count++;

    /* health always */
    (void)ls_health_poll();

#if LS_ENABLE_POWER_SAMPLES
    if (sampler_read_power) {
        ls_power_sample_t sample;
        if (sampler_read_power(sampler_context, &sample) == LS_OK) {
            if (!sample.timestamp_ms)
                sample.timestamp_ms = now_ms;
            ls_power_sample(&sample);
        }
    }
#endif
    return LS_OK;
}

uint32_t ls_sampler_count(void) {
    return sampler_count;
}
