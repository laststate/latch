// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// src/core/record.c
//
// Typed breadcrumb / metric recording helpers. Opt-in via
// LS_ENABLE_TYPED_RECORDING. Normal runtime only; nothing here runs
// in the fault path and nothing here allocates.
//
// Heap-free, bounded, deterministic.

#include "laststate/config.h"

#if LS_ENABLE_TYPED_RECORDING

#include "laststate/breadcrumb.h"
#include "laststate/event.h"
#include "laststate/metrics.h"
#include "laststate/record.h"

void ls_metric_gauge(const char *name, int32_t value) {
    ls_metric_i32(name, value);
}

void ls_metric_gauge_unit(const char *name, int32_t value, const char *unit) {
    ls_metric_i32(name, value);
    if (unit) {
        ls_breadcrumb_t crumb = {.category = "unit",
                                 .level = LS_SEVERITY_DEBUG,
                                 .message_id = 0u,
                                 .message = unit,
                                 .values = NULL,
                                 .value_count = 0u};
        ls_breadcrumb_event(&crumb);
    }
}

void ls_metric_counter(const char *name, uint32_t delta) {
    ls_metric_increment(name, delta);
}

void ls_metric_histogram_observe(const char *name, int32_t value) {
    ls_metric_i32(name, value);
}

void ls_metric_histogram_reset(const char *name) {
    ls_metrics_reset_window(name);
}

void ls_breadcrumb_typed_at(const char *file, uint32_t line, const char *message,
                            ls_value_type_t type, uint16_t key_id, int32_t i32, uint32_t u32,
                            bool boolean) {
    ls_breadcrumb_kv_t values[2];
    uint8_t count = 0u;

    /* automatic source location: __FILE__ in category, __LINE__ as a kv. */
    values[count].key_id = LS_KV_LINE;
    values[count].type = LS_VALUE_U32;
    values[count].value.u32 = line;
    count++;

    values[count].key_id = key_id;
    values[count].type = type;
    if (type == LS_VALUE_U32)
        values[count].value.u32 = u32;
    else if (type == LS_VALUE_BOOL)
        values[count].value.boolean = boolean;
    else
        values[count].value.i32 = i32;
    count++;

    ls_breadcrumb_t crumb = {.category = file ? file : "",
                             .level = LS_SEVERITY_DEBUG,
                             .message_id = key_id,
                             .message = message ? message : "",
                             .values = values,
                             .value_count = count};
    ls_breadcrumb_event(&crumb);
}

void ls_metric_typed_at(const char *file, uint32_t line, const char *name, ls_metric_kind_t kind,
                        uint16_t key_id, int32_t value, const char *unit) {
    (void)key_id;
    /* metric call carries the value; source location is recorded as a
       companion breadcrumb so file:line is automatic. */
    if (kind == LS_METRIC_KIND_COUNTER)
        ls_metric_increment(name, value < 0 ? 0u : (uint32_t)value);
    else
        ls_metric_i32(name, value);

    ls_breadcrumb_kv_t values[2];
    values[0].key_id = LS_KV_LINE;
    values[0].type = LS_VALUE_U32;
    values[0].value.u32 = line;
    values[1].key_id = LS_KV_VALUE;
    values[1].type = LS_VALUE_I32;
    values[1].value.i32 = value;

    const char *category = (kind == LS_METRIC_KIND_COUNTER)     ? "counter"
                           : (kind == LS_METRIC_KIND_HISTOGRAM) ? "histogram"
                                                                : "gauge";
    ls_breadcrumb_t crumb = {.category = file ? file : "",
                             .level = LS_SEVERITY_DEBUG,
                             .message_id = 0u,
                             .message = name ? name : "",
                             .values = values,
                             .value_count = 2u};
    (void)category;
    ls_breadcrumb_event(&crumb);

    if (unit) {
        ls_breadcrumb_t unit_crumb = {.category = "unit",
                                      .level = LS_SEVERITY_DEBUG,
                                      .message_id = 0u,
                                      .message = unit,
                                      .values = NULL,
                                      .value_count = 0u};
        ls_breadcrumb_event(&unit_crumb);
    }
}

#endif /* LS_ENABLE_TYPED_RECORDING */

#if !LS_ENABLE_TYPED_RECORDING
/* keep the translation unit non-empty for -Wpedantic. */
typedef int ls_record_translation_unit_t;
#endif
