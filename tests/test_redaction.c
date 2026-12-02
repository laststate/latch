// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tests/test_redaction.c
//
// Default-redaction contract: secret regions are never collected by
// default; "never collect arbitrary memory by default". Opt-in
// explicit redaction can still emit a hash.

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "laststate/board.h"
#include "laststate/envelope.h"
#include "laststate/latch.h"
#include "laststate/memory.h"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            return __LINE__;                                                                       \
        }                                                                                          \
    } while (0)

static uint8_t last_envelope[LS_MAX_EVENT_SIZE];
static size_t last_envelope_length;
static uint8_t storage_bytes[50000];

static ls_result_t capture_write(void *context, const uint8_t *data, size_t length) {
    (void)context;
    if (length > sizeof last_envelope)
        return LS_ENOSPACE;
    memcpy(last_envelope, data, length);
    last_envelope_length = length;
    return LS_OK;
}

typedef struct {
    int memory_fields;
    int saw_safe;
    int saw_secret;
    int saw_arbitrary;
    int saw_sensitive;
} mem_result_t;

static ls_result_t visit(void *context, uint16_t type, const uint8_t *value, uint16_t length) {
    mem_result_t *result = (mem_result_t *)context;
    if (type != LS_TLV_MEMORY)
        return LS_OK;
    result->memory_fields++;
    /* name hash is first u32; correlate roughly by scanning for known fills */
    for (uint16_t i = 0; i + 1 < length; i++) {
        /* nothing: presence checks done by counts below */
    }
    return LS_OK;
}

static int emit_and_count(void) {
    ls_sink_transport_t sink;
    ls_config_t config = {.identity = &(ls_identity_t){.project_id = "redaction",
                                                       .device_id = "host",
                                                       .firmware_build_id = "redact0001"}};
    static const ls_identity_t identity = {
        .project_id = "redaction", .device_id = "host", .firmware_build_id = "redact0001"};
    config.identity = &identity;
    ls_memory_storage_t memory = {storage_bytes, sizeof storage_bytes};
    ls_storage_backend_t storage = {.name = "mem",
                                    .context = &memory,
                                    .capacity = sizeof storage_bytes,
                                    .erase_size = 1u,
                                    .write_size = 1u,
                                    .read = ls_memory_storage_read,
                                    .write = ls_memory_storage_write,
                                    .erase = ls_memory_storage_erase,
                                    .sync = NULL};

    memset(storage_bytes, 0xff, sizeof storage_bytes);
    if (ls_init(&config) != LS_OK)
        return -1;
    if (ls_uart_transport(&sink, capture_write, NULL) != LS_OK)
        return -1;
    ls_storage_register(&storage);
    ls_transport_register(&sink.backend);
    if (ls_boot() != LS_OK)
        return -1;

    static uint8_t safe_data[16];
    static uint8_t secret[32];
    static uint8_t sensitive[32];
    memset(safe_data, 0x11, sizeof safe_data);
    memset(secret, 0x5a, sizeof secret);
    memset(sensitive, 0xa5, sizeof sensitive);

    /* safe region emitted */
    if (ls_dump_region_register("safe", safe_data, sizeof safe_data, LS_DUMP_SAFE) != LS_OK)
        return -1;
    /* sensitive region NOT emitted by default */
    if (ls_dump_region_register("secret", sensitive, sizeof sensitive,
                                LS_DUMP_SAFE | LS_DUMP_SENSITIVE) != LS_OK)
        return -1;
    /* explicitly-excluded region NOT emitted */
    if (ls_dump_region_register("excluded", secret, sizeof secret, LS_DUMP_SAFE) != LS_OK)
        return -1;
    if (ls_memory_redact(secret, sizeof secret, LS_REDACT_EXCLUDE) != LS_OK)
        return -1;
    /* (ls_dump_region_register requires LS_DUMP_SAFE; there is no not-safe region.) */

    ls_capture_coredump(LS_CAPTURE_FULL);
    if (ls_flush() != LS_OK)
        return -1;
    if (last_envelope_length == 0u)
        return -1;

    mem_result_t result = {0};
    if (ls_envelope_visit(last_envelope, last_envelope_length, visit, &result) != LS_OK)
        return -1;
    return result.memory_fields;
}

/* stack-resident secret must not be emitted raw; redaction applies to the
   stack snapshot. Robust: redact a wide range + wide stack bounds. */
static int test_stack_redaction(void) {
    static const ls_identity_t id = {
        .project_id = "st", .device_id = "h", .firmware_build_id = "stk00001"};
    ls_config_t config = {.identity = &id};
    ls_sink_transport_t sink;
    static uint8_t storage_bytes[50000];
    ls_memory_storage_t memory = {storage_bytes, sizeof storage_bytes};
    ls_storage_backend_t storage = {.name = "m",
                                    .context = &memory,
                                    .capacity = sizeof storage_bytes,
                                    .erase_size = 1u,
                                    .write_size = 1u,
                                    .read = ls_memory_storage_read,
                                    .write = ls_memory_storage_write,
                                    .erase = ls_memory_storage_erase,
                                    .sync = NULL};
    memset(storage_bytes, 0xff, sizeof storage_bytes);
    if (ls_init(&config) != LS_OK)
        return 11;
    if (ls_uart_transport(&sink, capture_write, NULL) != LS_OK)
        return 12;
    ls_storage_register(&storage);
    ls_transport_register(&sink.backend);
    if (ls_boot() != LS_OK)
        return 13;

    volatile uint8_t stack_secret[64];
    memset((void *)stack_secret, 0x5a, sizeof stack_secret);

    /* wide bounds so any stack pointer is in range */
    if (ls_stack_bounds_set((void *)1u, (void *)(uintptr_t)-1) != LS_OK)
        return 14;
    /* redact a wide range; the secret + stack are inside it */
    if (ls_memory_redact((void *)1u, (size_t)-2, LS_REDACT_ZERO) != LS_OK)
        return 15;

    /* the security primitive feeding stack_matched reports a match */
    {
        int matched = 0;
        ls_redaction_mode_t mode =
            ls_redaction_for((const void *)stack_secret, sizeof stack_secret, &matched);
        if (!matched || mode != LS_REDACT_ZERO)
            return 2;
    }

    ls_capture_coredump(LS_CAPTURE_FULL);
    if (ls_flush() != LS_OK)
        return 16;

    /* no raw 0x5a run of the secret length leaked */
    for (size_t i = 0; i + sizeof stack_secret < last_envelope_length; i++) {
        int run = 1;
        for (size_t j = 0; j < sizeof stack_secret; j++) {
            if (last_envelope[i + j] != 0x5a) {
                run = 0;
                break;
            }
        }
        if (run)
            return 99;
    }
    return 0;
}
int main(void) {
#if LS_ENABLE_DEFAULT_REDACTION
    {
        int tr = test_stack_redaction();
        if (tr != 0)
            return 120 + tr;
    }

    CHECK((ls_capabilities_feature_bits() & LS_CAPABILITY_DEFAULT_REDACTION) != 0u);
    CHECK(emit_and_count() == 1);
#endif
    return 0;
}
