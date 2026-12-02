// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// include/laststate/record.h
//
// Typed breadcrumb / metric recording helpers. Opt-in via
// LS_ENABLE_TYPED_RECORDING. Adds automatic __FILE__/__LINE__,
// units, and explicit gauge / counter / histogram kinds on top of
// the bounded, heap-free kv (kv=4) + metric primitives. No wire
// format change: histogram stats ride the existing metric snapshot
// (min/max/sum/count/window); units ride a companion breadcrumb.
//
// Heap-free, bounded, deterministic.

#ifndef LASTSTATE_RECORD_H
#define LASTSTATE_RECORD_H

#include <stdbool.h>
#include <stdint.h>

#include "breadcrumb.h"
#include "config.h"
#include "event.h"
#include "metrics.h"

#if LS_ENABLE_TYPED_RECORDING

/* Breadcrumb kv key ids used by the typed macros. */
enum {
    LS_KV_LINE = 0xfffeu, /* u32 source line */
    LS_KV_VALUE = 0xffffu /* typed payload key id */
};

/* ---- typed metrics ------------------------------------------------- */

/* A gauge: a momentary level. */
void ls_metric_gauge(const char *name, int32_t value);
/* Like ls_metric_gauge, plus a unit string recorded as a companion
   breadcrumb (wire metric has no unit field). */
void ls_metric_gauge_unit(const char *name, int32_t value, const char *unit);
/* A monotonic counter: adds `delta`. */
void ls_metric_counter(const char *name, uint32_t delta);
/* A histogram observation: accumulates min/max/sum/count/window. */
void ls_metric_histogram_observe(const char *name, int32_t value);
/* Reset the histogram window for `name`. */
void ls_metric_histogram_reset(const char *name);

/* ---- typed breadcrumbs with automatic file:line -------------------- */

void ls_breadcrumb_typed_at(const char *file, uint32_t line, const char *message,
                            ls_value_type_t type, uint16_t key_id, int32_t i32, uint32_t u32,
                            bool boolean);

#define LS_BREADCRUMB_I32(message, key_id, value)                                                  \
    ls_breadcrumb_typed_at(__FILE__, (uint32_t)__LINE__, (message), LS_VALUE_I32, (key_id),        \
                           (int32_t)(value), 0u, false)
#define LS_BREADCRUMB_U32(message, key_id, value)                                                  \
    ls_breadcrumb_typed_at(__FILE__, (uint32_t)__LINE__, (message), LS_VALUE_U32, (key_id), 0,     \
                           (uint32_t)(value), false)
#define LS_BREADCRUMB_BOOL(message, key_id, value)                                                 \
    ls_breadcrumb_typed_at(__FILE__, (uint32_t)__LINE__, (message), LS_VALUE_BOOL, (key_id), 0,    \
                           0u, (bool)(value))

/* ---- typed metric macros with automatic file:line ------------------ */

typedef enum {
    LS_METRIC_KIND_GAUGE,
    LS_METRIC_KIND_COUNTER,
    LS_METRIC_KIND_HISTOGRAM
} ls_metric_kind_t;

#define LS_METRIC_GAUGE(name, value) LS_METRIC_GAUGE_AT(__FILE__, __LINE__, (name), (value))
#define LS_METRIC_GAUGE_AT(file, line, name, value)                                                \
    ls_metric_typed_at((file), (uint32_t)(line), (name), LS_METRIC_KIND_GAUGE, 0,                  \
                       (int32_t)(value), NULL)
#define LS_METRIC_COUNTER(name, delta) LS_METRIC_COUNTER_AT(__FILE__, __LINE__, (name), (delta))
#define LS_METRIC_COUNTER_AT(file, line, name, delta)                                              \
    ls_metric_typed_at((file), (uint32_t)(line), (name), LS_METRIC_KIND_COUNTER, 0,                \
                       (int32_t)(delta), NULL)
#define LS_METRIC_HISTOGRAM(name, value) LS_METRIC_HISTOGRAM_AT(__FILE__, __LINE__, (name), (value))
#define LS_METRIC_HISTOGRAM_AT(file, line, name, value)                                            \
    ls_metric_typed_at((file), (uint32_t)(line), (name), LS_METRIC_KIND_HISTOGRAM, 0,              \
                       (int32_t)(value), NULL)
#define LS_METRIC_GAUGE_UNIT(name, value, unit)                                                    \
    ls_metric_typed_at(__FILE__, (uint32_t)__LINE__, (name), LS_METRIC_KIND_GAUGE, 0,              \
                       (int32_t)(value), (unit))

void ls_metric_typed_at(const char *file, uint32_t line, const char *name, ls_metric_kind_t kind,
                        uint16_t key_id, int32_t value, const char *unit);

#endif /* LS_ENABLE_TYPED_RECORDING */

#endif
