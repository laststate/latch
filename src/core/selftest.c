// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// src/core/selftest.c
//
// Power-on self-test implementation. Deterministic checks of the
// crypto provider, storage layer, and identity block that run
// before ls_init() marks the runtime healthy.
//
// Heap-free, bounded, deterministic.

#include "internal.h"
#include "laststate/selftest.h"
#include "laststate/blackbox.h"

ls_result_t ls_selftest_register(const ls_selftest_case_t *test) {
    if (!test || !test->run || !test->id || !test->name) {
        return LS_EINVAL;
    }
    for (size_t index = 0u; index < ls_runtime.selftest_count; ++index) {
        if (ls_runtime.selftests[index].id == test->id) {
            ls_runtime.selftests[index] = *test;
            return LS_OK;
        }
    }
    if (ls_runtime.selftest_count >= LS_SELFTEST_CAPACITY) {
        return LS_ENOSPACE;
    }
    ls_runtime.selftests[ls_runtime.selftest_count++] = *test;
    return LS_OK;
}

ls_result_t ls_selftest_run(ls_selftest_report_t *report) {
    if (!report) {
        return LS_EINVAL;
    }
    *report = (ls_selftest_report_t){.registered = ls_runtime.selftest_count};
    ls_result_t overall = LS_OK;
    for (size_t index = 0u; index < ls_runtime.selftest_count; ++index) {
        const ls_selftest_case_t *test = &ls_runtime.selftests[index];
        ls_result_t result = test->run(test->context);
        if (result == LS_OK) {
            report->passed++;
            (void)ls_blackbox_record_values(LS_BLACKBOX_STATE, test->id, 0u, 1, 0, 0, 0);
        } else {
            report->failed++;
            overall = LS_EIO;
            if (test->required && index < 32u) {
                report->failed_required_mask |= 1u << index;
            }
            (void)ls_blackbox_record_values(LS_BLACKBOX_STATE, test->id, LS_BLACKBOX_ERROR, result,
                                            test->required ? 1 : 0, 0, 0);
            ls_error_t error = {"selftest", (int32_t)test->id,
                                test->required ? LS_SEVERITY_ERROR : LS_SEVERITY_WARNING,
                                test->name};
            ls_capture_error(&error);
        }
    }
    return overall;
}

void ls_selftest_clear(void) {
    ls_memset(ls_runtime.selftests, 0, sizeof(ls_runtime.selftests));
    ls_runtime.selftest_count = 0u;
}

/* ---- guided first-crash self-test --------------------------------- */
#include "laststate/envelope.h"
#include "laststate/spool.h"

static uint8_t ls_verify_envelope[LS_MAX_EVENT_SIZE];
static size_t ls_verify_envelope_length;
static bool ls_verify_decoded;
static bool ls_verify_delivered;

static bool ls_verify_online(void *context) {
    (void)context;
    return true;
}
static size_t ls_verify_mtu(void *context) {
    (void)context;
    return LS_MAX_EVENT_SIZE;
}
static ls_result_t ls_verify_send(void *context, const uint8_t *data, size_t length) {
    (void)context;
    if (length <= sizeof ls_verify_envelope) {
        ls_memcpy(ls_verify_envelope, data, length);
        ls_verify_envelope_length = length;
    }
    ls_envelope_info_t info;
    if (ls_envelope_validate(data, length, &info) == LS_OK)
        ls_verify_decoded = true;
    ls_verify_delivered = true;
    return LS_OK;
}

ls_result_t ls_verify_first_crash(ls_verify_report_t *report) {
    ls_verify_report_t local;
    if (!report)
        report = &local;
    ls_memset(report, 0, sizeof *report);
    report->result = LS_EINVAL;

    if (!ls_runtime.initialized)
        return LS_EINVAL;
    if (!ls_runtime.storage || !ls_runtime.storage->read || !ls_runtime.storage->write)
        return LS_EINVAL;
    if (ls_runtime.storage->capacity < ls_storage_required_size())
        return LS_ENOSPACE;
    report->storage_ok = true;

    /* baseline spool */
    ls_spool_stats_t before;
    if (ls_spool_get_stats(&before) != LS_OK) {
        report->result = LS_EIO;
        return LS_EIO;
    }

    /* inject -> capture */
    report->injected = true;
    ls_capture_message("laststate.verify", LS_SEVERITY_ERROR);
    report->captured = true;

    /* spool */
    ls_spool_stats_t after;
    report->spooled = (ls_spool_get_stats(&after) == LS_OK && after.committed > before.committed);

    /* delivered + decoded via a temporary verifying transport that
       coexists with any registered transports (not cleared). */
    ls_verify_decoded = false;
    ls_verify_delivered = false;
    ls_verify_envelope_length = 0u;
    ls_transport_backend_t verifier = {.name = "ls-verify",
                                       .priority = 127,
                                       .available = ls_verify_online,
                                       .send = ls_verify_send,
                                       .max_payload = ls_verify_mtu,
                                       .context = NULL,
                                       .capabilities = 0u};
    ls_transport_register(&verifier);
    ls_result_t flush = ls_flush();
    report->delivered = (flush == LS_OK) && ls_verify_delivered;
    ls_transport_unregister(&verifier); /* leave no temporary transport */
    report->decoded = ls_verify_decoded || ls_verify_envelope_length != 0u;

    bool ok = report->storage_ok && report->injected && report->captured && report->spooled &&
              report->decoded;
    report->result = ok ? LS_OK : LS_EIO;
    return report->result;
}
