// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tests/test_sampler.c
//
// C2 automatic health/power/thermal sampler.

#include <stddef.h>
#include <stdint.h>

#include "laststate/latch.h"
#include "laststate/sampler.h"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            return __LINE__;                                                                       \
        }                                                                                          \
    } while (0)

static unsigned read_calls;

static ls_result_t read_power(void *context, ls_power_sample_t *sample) {
    (void)context;
    read_calls++;
    sample->timestamp_ms = 0u; /* let sampler stamp it */
    sample->vdd_mv = 3300u;
    sample->battery_mv = 4000u;
    sample->current_ma = 100;
    sample->temperature_c = 42; /* thermal */
    sample->charger_status = 0u;
    sample->power_flags = 0u;
    return LS_OK;
}

int main(void) {
    static const ls_identity_t identity = {.project_id = "sampler",
                                           .device_id = "host",
                                           .firmware_build_id = "sampler001"};
    ls_config_t config = {.identity = &identity};
    if (ls_init(&config) != LS_OK)
        return 1;

    CHECK(ls_sampler_tick(0u) == LS_EINVAL); /* not started */
    CHECK(ls_sampler_start(0u, read_power, NULL) == LS_EINVAL);

    CHECK(ls_sampler_start(100u, read_power, NULL) == LS_OK);

    /* not due yet */
    CHECK(ls_sampler_tick(1u) == LS_OK);
    CHECK(ls_sampler_count() == 0u);

    /* due */
    CHECK(ls_sampler_tick(200u) == LS_OK);
    CHECK(ls_sampler_count() == 1u);

    /* not due again immediately */
    CHECK(ls_sampler_tick(250u) == LS_OK);
    CHECK(ls_sampler_count() == 1u);

    /* due again */
    CHECK(ls_sampler_tick(400u) == LS_OK);
    CHECK(ls_sampler_count() == 2u);

#if LS_ENABLE_POWER_SAMPLES
    CHECK(read_calls == 2u);
    CHECK(ls_power_sample_count() >= 2u);
    ls_power_summary_t summary;
    CHECK(ls_power_get_summary(&summary) == LS_OK);
    CHECK(summary.maximum_temperature_c == 42);
    CHECK(summary.last.vdd_mv == 3300u);
#endif

    ls_sampler_stop();
    CHECK(ls_sampler_tick(1000u) == LS_EINVAL);

    /* wraparound safe */
    CHECK(ls_sampler_start(100u, NULL, NULL) == LS_OK);
    CHECK(ls_sampler_tick(0xfffffffeu) == LS_OK);
    CHECK(ls_sampler_tick(10u) == LS_OK); /* wrapped past 0xfffffffe + 100 */

    return 0;
}
