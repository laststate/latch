// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// src/board/board.c
//
// Platform defaults, one-call quickstart, and configuration
// diagnostics. Normal runtime only: nothing here runs in the fault
// path and nothing here allocates.
//
// Heap-free, bounded, deterministic.

#include "../core/internal.h"
#include "laststate/board.h"
#include "laststate/build_id.h"
#include "laststate/capture.h"

#if LS_ENABLE_BOARD_HELPERS

/* ------------------------------------------------------------------ */
/* Default configuration                                                */
/* ------------------------------------------------------------------ */

ls_result_t ls_default_config(ls_config_t *config, const ls_identity_t *identity,
                              const ls_platform_t *platform) {
    if (!config || !identity)
        return LS_EINVAL;

    const char *build = identity->firmware_build_id ? identity->firmware_build_id : ls_build_id();
    if (!ls_build_id_validate(build))
        return LS_EINVAL;

    ls_memset(config, 0, sizeof *config);
    config->identity = identity;
    config->architecture = LS_ARCH_UNKNOWN;
    if (!platform)
        return LS_OK;

    config->architecture = platform->architecture;
    config->rtos = platform->rtos;
    config->region = platform->region;
    config->device_group = platform->device_group;
    config->timestamp_ms = platform->timestamp_ms;
    config->timestamp_context = platform->timestamp_context;
    config->reset = platform->reset;
    config->reset_context = platform->reset_context;
    config->reset_info = platform->reset_info;
    config->reset_info_context = platform->reset_info_context;
    config->enter_critical = platform->enter_critical;
    config->leave_critical = platform->leave_critical;
    config->critical_context = platform->critical_context;
    return LS_OK;
}

/* ------------------------------------------------------------------ */
/* Quickstart                                                           */
/* ------------------------------------------------------------------ */

ls_result_t ls_quickstart(const ls_quickstart_options_t *options) {
    if (!options)
        return LS_EINVAL;

    ls_config_t config;
    ls_result_t result = ls_default_config(&config, options->identity, options->platform);
    if (result != LS_OK)
        return result;

    result = ls_init(&config);
    if (result != LS_OK)
        return result;

    if (options->storage)
        ls_storage_register(options->storage);
    if (options->transport)
        ls_transport_register(options->transport);
    if (options->prepare_capture)
        ls_capture_minimal_prepare();

    return ls_boot();
}

/* ------------------------------------------------------------------ */
/* Diagnostics                                                          */
/* ------------------------------------------------------------------ */

typedef struct {
    ls_diagnostic_t *out;
    size_t capacity;
    size_t total;
} diag_sink_t;

#define LS_DIAGNOSTIC_MAX 16u

static void diag_emit(diag_sink_t *sink, ls_diagnostic_code_t code, const char *message) {
    if (sink->total < sink->capacity) {
        sink->out[sink->total].code = code;
        sink->out[sink->total].message = message;
    }
    sink->total++;
}

/* Shared checks over a configuration: emits identity/build/timestamp/
   reset/critical findings. `prefix` nothing; identical for runtime and
   pre-init validation. */
static void diag_config(diag_sink_t *sink, const ls_config_t *config,
                        bool report_missing_identity) {
    if (!config->identity) {
        if (report_missing_identity)
            diag_emit(sink, LS_DIAG_MISSING_IDENTITY,
                      "ls_config_t.identity is NULL: set it to a static ls_identity_t before "
                      "ls_init()");
    } else {
        const char *build = config->identity->firmware_build_id
                                ? config->identity->firmware_build_id
                                : ls_build_id();
        if (!ls_build_id_validate(build))
            diag_emit(sink, LS_DIAG_INVALID_BUILD_ID,
                      "firmware_build_id is empty or has characters Latch rejects: use 1..N "
                      "printable, no-space bytes (see ls_build_id_validate)");
    }
    if (!config->timestamp_ms)
        diag_emit(sink, LS_DIAG_MISSING_TIMESTAMP,
                  "no timestamp source: set ls_config_t.timestamp_ms (or a port "
                  "ls_platform_t.timestamp_ms) so events carry a monotonic time");
    if (!config->reset)
        diag_emit(sink, LS_DIAG_MISSING_RESET,
                  "no reset callback: set ls_config_t.reset so Latch can request a controlled "
                  "restart");
    if (!config->reset_info)
        diag_emit(sink, LS_DIAG_MISSING_RESET_INFO,
                  "no reset reason source: set ls_config_t.reset_info so the envelope explains "
                  "the previous reset");
    if (!config->enter_critical)
        diag_emit(sink, LS_DIAG_MISSING_CRITICAL,
                  "no critical section: set ls_config_t.enter_critical/leave_critical before "
                  "calling ls_boot() from more than one task");
}

size_t ls_config_validate(const ls_config_t *config, ls_diagnostic_t *out, size_t capacity) {
    diag_sink_t sink = {out ? out : (ls_diagnostic_t[LS_DIAGNOSTIC_MAX]){{0}}, out ? capacity : 0u,
                        0u};
    if (!config) {
        diag_emit(&sink, LS_DIAG_MISSING_IDENTITY,
                  "ls_config_t is NULL: pass a fully populated ls_config_t");
        return sink.total;
    }
    /* Pre-init validation must not require the runtime to already exist. */
    if (!out)
        sink.capacity = 0u;
    diag_config(&sink, config, true);
    return sink.total;
}

size_t ls_diagnose(ls_diagnostic_t *out, size_t capacity) {
    /* Collect into a scratch list first so the return value reports the
       real number of findings even when the caller's buffer is smaller. */
    ls_diagnostic_t scratch[LS_DIAGNOSTIC_MAX];
    diag_sink_t sink = {scratch, LS_DIAGNOSTIC_MAX, 0u};

    if (!ls_runtime.initialized) {
        diag_emit(&sink, LS_DIAG_MISSING_IDENTITY,
                  "ls_init() has not run: the runtime has no configuration yet");
    } else {
        diag_config(&sink, &ls_runtime.config, true);
    }

    if (!ls_runtime.storage) {
        diag_emit(&sink, LS_DIAG_MISSING_STORAGE,
                  "no storage backend: call ls_storage_register() with a backend sized at least "
                  "ls_storage_required_size() bytes");
    } else {
        size_t required = ls_storage_required_size();
        if (required && ls_runtime.storage->capacity < required)
            diag_emit(&sink, LS_DIAG_STORAGE_TOO_SMALL,
                      "storage capacity is below ls_storage_required_size(): enlarge the region "
                      "or lower LS_SPOOL_MAX_RECORDS");
    }

    if (ls_runtime.transport_count == 0u)
        diag_emit(&sink, LS_DIAG_MISSING_TRANSPORT,
                  "no transport registered: call ls_transport_register() so queued envelopes can "
                  "be delivered after the reboot");

    size_t total = sink.total;
    size_t emitted = total < LS_DIAGNOSTIC_MAX ? total : LS_DIAGNOSTIC_MAX;
    if (out && capacity) {
        size_t copied = emitted < capacity ? emitted : capacity;
        for (size_t index = 0; index < copied; index++)
            out[index] = scratch[index];
    }
    return total;
}

#endif /* LS_ENABLE_BOARD_HELPERS */
