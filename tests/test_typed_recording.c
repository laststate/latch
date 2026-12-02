// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tests/test_typed_recording.c
//
// C1 typed breadcrumb/metric macros (LS_ENABLE_TYPED_RECORDING):
// automatic __FILE__/__LINE__, units, gauge/counter/histogram.

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "laststate/latch.h"
#include "laststate/metrics.h"
#include "laststate/record.h"

#if !LS_ENABLE_TYPED_RECORDING
#error "test_typed_recording must be compiled with LS_ENABLE_TYPED_RECORDING=1"
#endif

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            return __LINE__;                                                                       \
        }                                                                                          \
    } while (0)

int main(void) {
    static const ls_identity_t identity = {.project_id = "typed",
                                           .device_id = "host",
                                           .firmware_build_id = "typed0001"};
    ls_config_t config = {.identity = &identity};
    if (ls_init(&config) != LS_OK)
        return 1;

    /* typed breadcrumb macros inject __FILE__/__LINE__ + typed kv. */
    LS_BREADCRUMB_I32("motor", 7u, -3);
    LS_BREADCRUMB_U32("rpm", 8u, 1200u);
    LS_BREADCRUMB_BOOL("armed", 9u, true);

    /* gauge / counter / histogram */
    ls_metric_gauge("temp_c", 25);
    ls_metric_gauge_unit("temp_c", 26, "degC");
    ls_metric_counter("events", 3u);
    ls_metric_counter("events", 2u);
    ls_metric_histogram_observe("latency_us", 10);
    ls_metric_histogram_observe("latency_us", 30);
    ls_metric_histogram_observe("latency_us", 20);

    /* typed macros with automatic file:line */
    LS_METRIC_GAUGE("g", 5);
    LS_METRIC_COUNTER("c", 1u);
    LS_METRIC_HISTOGRAM("h", 42);
    LS_METRIC_GAUGE_UNIT("v", 3, "V");

    ls_metric_snapshot_t snap;

    CHECK(ls_metric_get("temp_c", &snap) == LS_OK);
    CHECK(snap.current == 26);

    CHECK(ls_metric_get("events", &snap) == LS_OK);
    CHECK(snap.type == LS_METRIC_COUNTER);
    CHECK(snap.current == 5); /* 3 + 2 accumulated */

    CHECK(ls_metric_get("latency_us", &snap) == LS_OK);
    CHECK(snap.count == 3u);
    CHECK(snap.minimum == 10);
    CHECK(snap.maximum == 30);
    CHECK(snap.sum == 60); /* histogram accumulation */
    CHECK(snap.average == 20);

    /* histogram reset clears the window */
    ls_metric_histogram_reset("latency_us");
    CHECK(ls_metric_get("latency_us", &snap) == LS_OK);
    CHECK(snap.average == 0); /* empty window averages to 0 */
    CHECK(snap.count == 3u);  /* lifetime count preserved */

    return 0;
}
