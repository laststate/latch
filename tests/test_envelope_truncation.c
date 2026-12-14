// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 LastState Contributors
// tests/test_envelope_truncation.c
//
// Envelope encoder truncation paths: long identity strings and saturated
// breadcrumb/metric records must exercise the bounded writer's short-circuit
// branches without allocating or overflowing.
//
// Heap-free, bounded, deterministic.

#include <stdio.h>
#include <string.h>

#include "laststate/latch.h"
#include "../src/core/internal.h"

#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "envelope truncation failed: %s:%d\n", #x, __LINE__);                  \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

static uint8_t out[LS_MAX_EVENT_SIZE + 64u];

static const ls_identity_t long_identity = {
    .project_id = "project-0123456789-0123456789-0123456789",
    .device_id = "device-0123456789-0123456789-0123456789",
    .product = "product-0123456789-0123456789-0123456789",
    .hardware_revision = "hwrev-0123456789-0123456789-0123456789",
    .bom_revision = "bom-0123456789-0123456789-0123456789",
    .manufacturing_batch = "batch-0123456789-0123456789-0123456789",
    .firmware_version = "fw-0123456789-0123456789-0123456789",
    .firmware_build_id = "build-0123456789-0123456789-0123456789",
    .bootloader_version = "boot-0123456789-0123456789-0123456789",
    .git_commit = "git-0123456789-0123456789-0123456789",
    .variant = "variant-0123456789-0123456789-0123456789",
    .architecture = "arch-0123456789-0123456789-0123456789",
    .rtos = "rtos-0123456789-0123456789-0123456789",
    .region = "region-0123456789-0123456789-0123456789",
    .device_group = "group-0123456789-0123456789-0123456789"};

/* Test-only filler: no credential-shaped or hex payloads. */
static const char *long_text(void) {
    static const char text[] = "abcdefghijklmnopabcdefghijklmnopabcdefghijklmnopabcdefghijklmnop"
                               "abcdefghijklmnopabcdefghijklmnopabcdefghijklmnopabcdefghijklmnop"
                               "abcdefghijklmnopabcdefghijklmnopabcdefghijklmnopabcdefghijklmnop"
                               "abcdefghijklmnopabcdefghijklmnopabcdefghijklmnopabcdefghijklmnop"
                               "abcdefghijklmnopabcdefghijklmnopabcdefghijklmnopabcdefghijklmnop"
                               "abcdefghijklmnopabcdefghijklmnopabcdefghijklmnopabcdefghijklmnop";
    return text;
}

static ls_result_t encode_at(size_t capacity, size_t *length) {
    static const ls_config_t config = {.identity = &long_identity};
    ls_event_t event = {
        .type = LS_EVENT_MESSAGE,
        .priority = LS_PRIORITY_WARNING,
        .timestamp_ms = 1u,
        .domain = "truncation",
        .severity = LS_SEVERITY_WARNING,
        .message = long_text(),
        .capture_level = LS_CAPTURE_METADATA,
    };
    return ls_envelope_encode(&event, out, capacity, 3u, length);
}

int main(void) {
    static const ls_config_t config = {.identity = &long_identity};
    CHECK(ls_init(&config) == LS_OK);
    ls_security_clear_key();

    ls_breadcrumb_kv_t values[LS_BREADCRUMB_KV_MAX];
    memset(values, 0, sizeof values);
    for (unsigned i = 0; i < LS_BREADCRUMB_KV_MAX; ++i) {
        values[i].key_id = (uint16_t)(i + 1u);
        values[i].type = LS_VALUE_U32;
        values[i].value.u32 = 0xdeadbeefu + i;
    }
    ls_breadcrumb_t crumb = {.category = long_text(),
                             .level = LS_SEVERITY_ERROR,
                             .message_id = 0x1234u,
                             .message = long_text(),
                             .values = values,
                             .value_count = LS_BREADCRUMB_KV_MAX};
    for (unsigned i = 0; i < LS_BREADCRUMB_CAPACITY; ++i) {
        ls_breadcrumb_event(&crumb);
    }
    for (unsigned i = 0; i < 32u; ++i) {
        char name[LS_METRIC_NAME_MAX];
        memset(name, 'm' + (char)(i % 26u), sizeof name);
        name[sizeof name - 1u] = 0;
        ls_metric_u32(name, 0xfeedfaceu + i);
    }

    size_t length = 0u;
    for (size_t capacity = LS_LEP_HEADER_SIZE + 4u; capacity <= 1400u; ++capacity) {
        ls_result_t result = encode_at(capacity, &length);
        CHECK(result == LS_OK || result == LS_ENOSPACE);
        if (result == LS_OK) {
            CHECK(length <= capacity);
            ls_envelope_info_t info;
            CHECK(ls_envelope_validate(out, length, &info) == LS_OK);
        }
    }
    return 0;
}
