// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tests/test_capabilities.c
//
// Verifies the self-describing capabilities TLV (LS_TLV_CAPABILITIES,
// type 24): profile + architecture + compiled-in feature bits ride in
// every envelope so a receiver can tell which features produced it.

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "laststate/board.h"
#include "laststate/envelope.h"
#include "laststate/latch.h"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            return __LINE__;                                                                       \
        }                                                                                          \
    } while (0)

static uint8_t last_envelope[LS_MAX_EVENT_SIZE];
static size_t last_envelope_length;

static ls_result_t capture_write(void *context, const uint8_t *data, size_t length) {
    (void)context;
    if (length > sizeof last_envelope)
        return LS_ENOSPACE;
    memcpy(last_envelope, data, length);
    last_envelope_length = length;
    return LS_OK;
}

typedef struct {
    int seen;
    uint8_t encoding;
    uint8_t profile;
    uint8_t architecture;
    uint8_t reserved;
    uint32_t feature_bits;
    uint16_t length;
} caps_result_t;

static ls_result_t visit(void *context, uint16_t type, const uint8_t *value, uint16_t length) {
    caps_result_t *result = (caps_result_t *)context;
    if (type != LS_TLV_CAPABILITIES)
        return LS_OK;
    result->seen++;
    result->length = length;
    if (length >= 8u) {
        result->encoding = value[0];
        result->profile = value[1];
        result->architecture = value[2];
        result->reserved = value[3];
        result->feature_bits = (uint32_t)value[4] | ((uint32_t)value[5] << 8) |
                               ((uint32_t)value[6] << 16) | ((uint32_t)value[7] << 24);
    }
    return LS_OK;
}

int main(void) {
    static const ls_identity_t identity = {.project_id = "capabilities",
                                           .device_id = "host",
                                           .firmware_build_id = "capab0001"};
    ls_config_t config = {.identity = &identity, .architecture = LS_ARCH_CORTEX_M};
    ls_sink_transport_t sink;
    static uint8_t storage_bytes[50000];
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
        return 1;
    if (ls_uart_transport(&sink, capture_write, NULL) != LS_OK)
        return 6;
    ls_storage_register(&storage);
    ls_transport_register(&sink.backend);
    if (ls_boot() != LS_OK)
        return 2;
    ls_capture_message("capability-probe", LS_SEVERITY_INFO);
    if (ls_flush() != LS_OK)
        return 3;
    if (last_envelope_length == 0u)
        return 4;

    caps_result_t result;
    memset(&result, 0, sizeof result);
    if (ls_envelope_visit(last_envelope, last_envelope_length, visit, &result) != LS_OK)
        return 5;

#if LS_ENABLE_CAPABILITIES_TLV
    CHECK(result.seen == 1);
    CHECK(result.length == 8u);
    CHECK(result.encoding == 1u);
    CHECK(result.profile == ls_profile_id());
    CHECK(result.architecture == (uint8_t)LS_ARCH_CORTEX_M);
    CHECK(result.reserved == 0u);
    CHECK(result.feature_bits == ls_capabilities_feature_bits());
    CHECK((result.feature_bits & LS_CAPABILITY_CAPABILITIES_TLV) != 0u);
#else
    CHECK(result.seen == 0);
#endif

    return 0;
}
