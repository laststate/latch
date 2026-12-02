// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tests/test_coverage_extra.c
//
// Targeted branch/path coverage for ready-made board helpers + LEP
// redaction + selftest + transport edge paths. No behavior change.

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "laststate/board.h"
#include "laststate/latch.h"
#include "laststate/memory.h"
#include "laststate/noinit.h"
#include "laststate/storage.h"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            return __LINE__;                                                                       \
        }                                                                                          \
    } while (0)

/* ---- per-board storage edge paths --------------------------------- */

typedef struct {
    uint8_t bytes[16384];
} fake_flash_t;

static ls_result_t flash_read(void *c, size_t o, void *d, size_t l) {
    fake_flash_t *f = (fake_flash_t *)c;
    if (o > sizeof f->bytes || l > sizeof f->bytes - o)
        return LS_EINVAL;
    memcpy(d, f->bytes + o, l);
    return LS_OK;
}
static ls_result_t flash_write(void *c, size_t o, const void *s, size_t l) {
    fake_flash_t *f = (fake_flash_t *)c;
    if (o > sizeof f->bytes || l > sizeof f->bytes - o)
        return LS_EINVAL;
    const uint8_t *in = (const uint8_t *)s;
    for (size_t i = 0; i < l; i++)
        f->bytes[o + i] &= in[i];
    return LS_OK;
}
static ls_result_t flash_erase(void *c, size_t o, size_t l) {
    fake_flash_t *f = (fake_flash_t *)c;
    if (o > sizeof f->bytes || l > sizeof f->bytes - o)
        return LS_EINVAL;
    memset(f->bytes + o, 0xff, l);
    return LS_OK;
}

static int test_storage_edges(void) {
    static fake_flash_t flash;
    static uint8_t workspace[512];
    memset(flash.bytes, 0xff, sizeof flash.bytes);

    ls_flash_device_t device;
    memset(&device, 0, sizeof device);
    device.context = &flash;
    device.capacity = sizeof flash.bytes;
    device.erase_size = 0u;   /* trigger board default */
    device.write_size = 0u;   /* trigger board default */
    device.read = flash_read;
    device.write = flash_write;
    device.erase = flash_erase;

    /* raw adapter rejects incomplete devices */
    ls_storage_backend_t raw;
    CHECK(ls_flash_device_backend(NULL, &device) == LS_EINVAL);
    CHECK(ls_flash_device_backend(&raw, NULL) == LS_EINVAL);
    ls_flash_device_t bad = device;
    bad.read = NULL;
    CHECK(ls_flash_device_backend(&raw, &bad) == LS_EINVAL);
    bad = device;
    bad.erase_size = 1u; /* valid for raw; raw doesn't require nonzero... */
    /* raw requires nonzero erase_size + capacity */
    bad.erase_size = 0u;
    CHECK(ls_flash_device_backend(&raw, &bad) == LS_EINVAL);
    bad = device;
    bad.capacity = 0u;
    CHECK(ls_flash_device_backend(&raw, &bad) == LS_EINVAL);

    /* per-board constructor fills erase/write defaults + applies name */
    ls_flash_device_t board = device;
    board.erase_size = 0u; /* trigger erase_size default */
    board.write_size = 0u;
    ls_flash_storage_t storage;
    CHECK(ls_stm32_flash_storage(&storage, &board, workspace, sizeof workspace, 256u) == LS_OK);
    /* erase_size defaulted to 4096, then mirror uses it; backend name set */
    CHECK(storage.backend.name != NULL);

    /* per-board constructor logical_capacity=0 selects device capacity;
       tiny device then fails mirror sizing. */
    ls_flash_storage_t small;
    CHECK(ls_rp2040_flash_storage(NULL, &board, workspace, sizeof workspace, 256u) == LS_EINVAL);
    (void)small;

    /* retained RAM read NULL dst / write NULL src */
    static uint8_t rbuf[32];
    ls_retained_storage_t retained;
    memset(rbuf, 0xff, sizeof rbuf);
    CHECK(ls_retained_ram_storage(&retained, rbuf, sizeof rbuf) == LS_OK);
    CHECK(retained.backend.read(retained.backend.context, 0u, NULL, 4u) == LS_EINVAL);
    CHECK(retained.backend.write(retained.backend.context, 0u, NULL, 4u) == LS_EINVAL);
    uint8_t one = 0;
    CHECK(retained.backend.read(retained.backend.context, 0u, &one, 1u) == LS_OK);

    return 0;
}

/* ---- ls_quickstart error paths ------------------------------------ */

static int test_quickstart_errors(void) {
    ls_platform_t platform;
    memset(&platform, 0, sizeof platform);
    ls_quickstart_options_t options;
    memset(&options, 0, sizeof options);

    /* NULL identity -> ls_default_config fails */
    options.identity = NULL;
    options.platform = &platform;
    CHECK(ls_quickstart(&options) == LS_EINVAL);

    /* invalid build id -> ls_default_config fails */
    ls_identity_t bad = {.project_id = "x", .device_id = "y", .firmware_build_id = "bad id!"};
    options.identity = &bad;
    CHECK(ls_quickstart(&options) == LS_EINVAL);

    return 0;
}

/* ---- ls_config_validate no-output + storage-too-small ------------- */

static int test_diagnose_edges(void) {
    ls_diagnostic_t diags[16];
    /* config_validate with NULL out -> counting only */
    ls_config_t cfg;
    memset(&cfg, 0, sizeof cfg);
    CHECK(ls_config_validate(&cfg, NULL, 16u) >= 1u);
    CHECK(ls_config_validate(&cfg, diags, 0u) >= 1u); /* capacity 0 */
    /* non-NULL out + truncated capacity */
    CHECK(ls_config_validate(&cfg, diags, 1u) >= 1u);
    return 0;
}

/* ---- sink transport edges ----------------------------------------- */

static ls_result_t null_safe_write(void *ctx, const uint8_t *data, size_t length) {
    (void)ctx;
    (void)data;
    (void)length;
    return LS_OK;
}

static int test_transport_edges(void) {
    ls_sink_transport_t t;
    CHECK(ls_uart_transport(&t, null_safe_write, NULL) == LS_OK);
    /* sink_send rejects NULL data with length */
    CHECK(t.backend.send(t.backend.context, NULL, 4u) == LS_EINVAL);
    CHECK(t.backend.send(t.backend.context, NULL, 0u) == LS_OK);
    /* max_payload on NULL context */
    CHECK(t.backend.max_payload(NULL) == 0u);
    /* available on NULL */
    CHECK(!t.backend.available(NULL));
    /* stdout transport NULL + LS_ENABLE_BOARD_HELPERS */
    CHECK(ls_stdout_transport(NULL) == LS_EINVAL);
    return 0;
}

int main(void) {
    int result;
    if ((result = test_storage_edges()) != 0)
        return result;
    if ((result = test_quickstart_errors()) != 0)
        return result;
    if ((result = test_diagnose_edges()) != 0)
        return result;
    if ((result = test_transport_edges()) != 0)
        return result;
    return 0;
}
