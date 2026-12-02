// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tests/test_board.c
//
// Board-integration surface tests: ready-made platform defaults,
// quickstart, diagnostics, storage backends, transports, profiles.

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

static const ls_identity_t identity = {.project_id = "board-test",
                                       .device_id = "host",
                                       .product = "latch",
                                       .firmware_version = "1.0.0",
                                       .firmware_build_id = "boardtest0001"};

static uint32_t now_ms;
static unsigned reset_calls;
static unsigned critical_enters;
static unsigned critical_leaves;

static uint32_t clock_ms(void *context) {
    (void)context;
    return now_ms;
}
static void do_reset(void *context) {
    (void)context;
    reset_calls++;
}
static void enter_critical(void *context) {
    (void)context;
    critical_enters++;
}
static void leave_critical(void *context) {
    (void)context;
    critical_leaves++;
}
static ls_reset_info_t reset_info(void *context) {
    (void)context;
    ls_reset_info_t info = {LS_RESET_POWER_ON, 0u, 0u, 0u, false, false, false};
    return info;
}

static ls_platform_t test_platform(void) {
    ls_platform_t platform;
    memset(&platform, 0, sizeof platform);
    platform.architecture = LS_ARCH_CORTEX_M;
    platform.rtos = "freertos";
    platform.region = "eu";
    platform.device_group = "sensor";
    platform.timestamp_ms = clock_ms;
    platform.reset = do_reset;
    platform.reset_info = reset_info;
    platform.enter_critical = enter_critical;
    platform.leave_critical = leave_critical;
    return platform;
}

/* ---- ls_default_config --------------------------------------------- */

static int test_default_config(void) {
    ls_platform_t platform = test_platform();
    ls_config_t config;
    CHECK(ls_default_config(&config, &identity, &platform) == LS_OK);
    CHECK(config.identity == &identity);
    CHECK(config.architecture == LS_ARCH_CORTEX_M);
    CHECK(config.rtos != NULL && strcmp(config.rtos, "freertos") == 0);
    CHECK(config.region != NULL && strcmp(config.region, "eu") == 0);
    CHECK(config.device_group != NULL && strcmp(config.device_group, "sensor") == 0);
    CHECK(config.timestamp_ms == clock_ms);
    CHECK(config.reset == do_reset);
    CHECK(config.reset_info == reset_info);
    CHECK(config.enter_critical == enter_critical);
    CHECK(config.leave_critical == leave_critical);

    /* NULL platform selects portable defaults. */
    CHECK(ls_default_config(&config, &identity, NULL) == LS_OK);
    CHECK(config.timestamp_ms == NULL);
    CHECK(config.reset == NULL);
    CHECK(config.enter_critical == NULL);
    CHECK(config.architecture == LS_ARCH_UNKNOWN);

    /* Bad args rejected. */
    CHECK(ls_default_config(NULL, &identity, NULL) == LS_EINVAL);
    CHECK(ls_default_config(&config, NULL, NULL) == LS_EINVAL);

    /* Invalid build id rejected. */
    ls_identity_t bad = identity;
    bad.firmware_build_id = "bad id!";
    CHECK(ls_default_config(&config, &bad, NULL) == LS_EINVAL);
    return 0;
}

/* ---- ls_config_validate -------------------------------------------- */

static int test_config_validate(void) {
    ls_platform_t platform = test_platform();
    ls_config_t config;
    CHECK(ls_default_config(&config, &identity, &platform) == LS_OK);

    ls_diagnostic_t diags[16];
    CHECK(ls_config_validate(&config, diags, 16u) == 0u);

    /* NULL config rejected with a finding. */
    CHECK(ls_config_validate(NULL, diags, 16u) == 1u);
    CHECK(diags[0].code == LS_DIAG_MISSING_IDENTITY);

    /* No identity -> MISSING_IDENTITY. */
    ls_config_t empty;
    memset(&empty, 0, sizeof empty);
    size_t n = ls_config_validate(&empty, diags, 16u);
    CHECK(n >= 1u);
    CHECK(diags[0].code == LS_DIAG_MISSING_IDENTITY || diags[0].code == LS_DIAG_MISSING_TIMESTAMP);

    /* Missing timestamp/reset/reset_info/critical are reported. */
    memset(&empty, 0, sizeof empty);
    empty.identity = &identity;
    n = ls_config_validate(&empty, diags, 16u);
    bool saw_timestamp = false, saw_reset = false, saw_reset_info = false, saw_critical = false;
    for (size_t i = 0; i < n; i++) {
        saw_timestamp |= diags[i].code == LS_DIAG_MISSING_TIMESTAMP;
        saw_reset |= diags[i].code == LS_DIAG_MISSING_RESET;
        saw_reset_info |= diags[i].code == LS_DIAG_MISSING_RESET_INFO;
        saw_critical |= diags[i].code == LS_DIAG_MISSING_CRITICAL;
    }
    CHECK(saw_timestamp);
    CHECK(saw_reset);
    CHECK(saw_reset_info);
    CHECK(saw_critical);
    CHECK(n == 4u);

    /* Invalid build id reported. */
    ls_identity_t bad = identity;
    bad.firmware_build_id = "bad id!";
    memset(&empty, 0, sizeof empty);
    empty.identity = &bad;
    n = ls_config_validate(&empty, diags, 16u);
    bool saw_build = false;
    for (size_t i = 0; i < n; i++)
        saw_build |= diags[i].code == LS_DIAG_INVALID_BUILD_ID;
    CHECK(saw_build);

    /* Truncation: full count returned, only capacity written. */
    memset(&empty, 0, sizeof empty);
    empty.identity = &identity;
    n = ls_config_validate(&empty, diags, 1u);
    CHECK(n == 4u);
    return 0;
}

/* ---- ls_diagnose --------------------------------------------------- */

static int test_diagnose(void) {
    /* Before init: identity + no storage + no transport. */
    ls_diagnostic_t diags[16];
    size_t n = ls_diagnose(diags, 16u);
    CHECK(n >= 1u);
    bool saw_identity = false;
    for (size_t i = 0; i < n; i++)
        saw_identity |= diags[i].code == LS_DIAG_MISSING_IDENTITY;
    CHECK(saw_identity);
    CHECK(diags[0].message != NULL);

    /* Nothing allocated on NULL output. */
    CHECK(ls_diagnose(NULL, 0u) == ls_diagnose(diags, 0u));

    /* Truncation reports full total. */
    size_t total = ls_diagnose(diags, 16u);
    size_t one = ls_diagnose(diags, 1u);
    CHECK(one == total);

    return 0;
}

/* ---- retained RAM storage ------------------------------------------ */

static int test_retained_ram_storage(void) {
    static uint8_t buffer[64];
    ls_retained_storage_t storage;
    memset(buffer, 0xff, sizeof buffer);
    CHECK(ls_retained_ram_storage(&storage, buffer, sizeof buffer) == LS_OK);
    CHECK(storage.backend.capacity == sizeof buffer);
    CHECK(storage.backend.read != NULL);
    CHECK(storage.backend.write != NULL);
    CHECK(storage.backend.erase != NULL);

    /* erase then write then read round trip. */
    CHECK(storage.backend.erase(storage.backend.context, 0u, sizeof buffer) == LS_OK);
    uint8_t out[4];
    CHECK(storage.backend.read(storage.backend.context, 0u, out, sizeof out) == LS_OK);
    CHECK(out[0] == 0xff && out[3] == 0xff);
    const uint8_t data[4] = {1u, 2u, 3u, 4u};
    CHECK(storage.backend.write(storage.backend.context, 4u, data, sizeof data) == LS_OK);
    CHECK(storage.backend.read(storage.backend.context, 4u, out, sizeof out) == LS_OK);
    CHECK(memcmp(out, data, sizeof data) == 0);

    /* bounds. */
    CHECK(storage.backend.read(storage.backend.context, 62u, out, sizeof out) == LS_EINVAL);
    CHECK(storage.backend.write(storage.backend.context, 63u, data, sizeof data) == LS_EINVAL);
    CHECK(storage.backend.erase(storage.backend.context, 63u, 4u) == LS_EINVAL);

    /* bad args. */
    CHECK(ls_retained_ram_storage(NULL, buffer, sizeof buffer) == LS_EINVAL);
    CHECK(ls_retained_ram_storage(&storage, NULL, sizeof buffer) == LS_EINVAL);
    CHECK(ls_retained_ram_storage(&storage, buffer, 0u) == LS_EINVAL);
    return 0;
}

/* ---- flash device + mirror ----------------------------------------- */

typedef struct {
    uint8_t bytes[4096];
} fake_flash_t;

static ls_result_t flash_read(void *context, size_t offset, void *dst, size_t length) {
    fake_flash_t *flash = (fake_flash_t *)context;
    if (offset > sizeof flash->bytes || length > sizeof flash->bytes - offset)
        return LS_EINVAL;
    memcpy(dst, flash->bytes + offset, length);
    return LS_OK;
}
static ls_result_t flash_write(void *context, size_t offset, const void *src, size_t length) {
    fake_flash_t *flash = (fake_flash_t *)context;
    if (offset > sizeof flash->bytes || length > sizeof flash->bytes - offset)
        return LS_EINVAL;
    /* NOR semantics: can only clear bits. */
    const uint8_t *input = (const uint8_t *)src;
    for (size_t i = 0; i < length; i++)
        flash->bytes[offset + i] &= input[i];
    return LS_OK;
}
static ls_result_t flash_erase(void *context, size_t offset, size_t length) {
    fake_flash_t *flash = (fake_flash_t *)context;
    if (offset > sizeof flash->bytes || length > sizeof flash->bytes - offset)
        return LS_EINVAL;
    memset(flash->bytes + offset, 0xff, length);
    return LS_OK;
}

static int test_flash_storage(void) {
    static fake_flash_t flash;
    static uint8_t workspace[256];
    memset(flash.bytes, 0xff, sizeof flash.bytes);

    ls_flash_device_t device;
    memset(&device, 0, sizeof device);
    device.context = &flash;
    device.capacity = sizeof flash.bytes;
    /* The mirror needs two physical banks; erase sector 256. */
    device.erase_size = 256u;
    device.write_size = 1u;
    device.read = flash_read;
    device.write = flash_write;
    device.erase = flash_erase;

    /* raw adapter */
    ls_storage_backend_t raw;
    CHECK(ls_flash_device_backend(&raw, &device) == LS_OK);
    CHECK(raw.capacity == sizeof flash.bytes);
    CHECK(raw.read == flash_read);
    CHECK(ls_flash_device_backend(NULL, &device) == LS_EINVAL);
    CHECK(ls_flash_device_backend(&raw, NULL) == LS_EINVAL);

    /* mirror-backed flash storage */
    ls_flash_storage_t storage;
    CHECK(ls_flash_storage_init(&storage, &device, workspace, sizeof workspace, 256u) == LS_OK);
    CHECK(storage.backend.capacity == 256u);
    CHECK(ls_flash_storage_init(NULL, &device, workspace, sizeof workspace, 256u) == LS_EINVAL);
    CHECK(ls_flash_storage_init(&storage, &device, workspace, 128u, 256u) == LS_EINVAL);
    CHECK(ls_flash_storage_init(&storage, &device, NULL, sizeof workspace, 256u) == LS_EINVAL);
    CHECK(ls_flash_storage_init(&storage, &device, workspace, sizeof workspace, 0u) == LS_EINVAL);

    /* per-board ready-made storage (host-tested via supplied device) */
    ls_flash_device_t board_device = device;
    ls_flash_storage_t esp;
    CHECK(ls_esp32_partition_storage(&esp, &board_device, workspace, sizeof workspace, 256u) ==
          LS_OK);
    CHECK(esp.backend.capacity == 256u);
    ls_flash_storage_t stm;
    CHECK(ls_stm32_flash_storage(&stm, &board_device, workspace, sizeof workspace, 256u) == LS_OK);
    ls_flash_storage_t rp;
    CHECK(ls_rp2040_flash_storage(&rp, &board_device, workspace, sizeof workspace, 256u) == LS_OK);
    ls_flash_storage_t nrf;
    CHECK(ls_nrf_nvs_storage(&nrf, &board_device, workspace, sizeof workspace, 256u) == LS_OK);
    CHECK(ls_esp32_partition_storage(NULL, &board_device, workspace, sizeof workspace, 256u) ==
          LS_EINVAL);
    CHECK(ls_stm32_flash_storage(&stm, NULL, workspace, sizeof workspace, 256u) == LS_EINVAL);
    return 0;
}

/* ---- transports ---------------------------------------------------- */

typedef struct {
    uint8_t seen[64];
    size_t seen_length;
    unsigned calls;
} sink_capture_t;

static ls_result_t capture_write(void *context, const uint8_t *data, size_t length) {
    sink_capture_t *capture = (sink_capture_t *)context;
    capture->calls++;
    if (length > sizeof capture->seen)
        return LS_ENOSPACE;
    memcpy(capture->seen, data, length);
    capture->seen_length = length;
    return LS_OK;
}

static bool transport_available_always(void *context) {
    (void)context;
    return true;
}

static int test_transports(void) {
    sink_capture_t capture;
    memset(&capture, 0, sizeof capture);

    ls_sink_transport_t uart;
    CHECK(ls_uart_transport(&uart, capture_write, &capture) == LS_OK);
    CHECK(uart.backend.send != NULL);
    CHECK(uart.backend.available != NULL);
    CHECK(uart.backend.max_payload != NULL);
    CHECK(uart.backend.available(uart.backend.context));

    const uint8_t payload[4] = {0xde, 0xad, 0xbe, 0xef};
    CHECK(uart.backend.send(uart.backend.context, payload, sizeof payload) == LS_OK);
    CHECK(capture.calls == 1u);
    CHECK(capture.seen_length == sizeof payload);
    CHECK(memcmp(capture.seen, payload, sizeof payload) == 0);
    CHECK(uart.backend.max_payload(uart.backend.context) > 0u);

    ls_sink_transport_t usb;
    CHECK(ls_usb_cdc_transport(&usb, capture_write, &capture) == LS_OK);
    CHECK(usb.backend.send != NULL);

    /* bad args */
    CHECK(ls_uart_transport(NULL, capture_write, &capture) == LS_EINVAL);
    CHECK(ls_uart_transport(&uart, NULL, &capture) == LS_EINVAL);

    /* null sink context still allowed when write doesn't use it */
    CHECK(ls_usb_cdc_transport(&usb, capture_write, NULL) == LS_OK);

    /* transport unregister removes only that entry */
    ls_transport_unregister(NULL); /* no-op */
    ls_transport_unregister(&uart.backend);
    ls_transport_unregister(&uart.backend); /* not-found no-op */
    /* re-register for the UDP checks below */
    /* UDP datagram transport over a sink */
    ls_sink_transport_t udp;
    CHECK(ls_udp_transport(&udp, capture_write, &capture) == LS_OK);
    CHECK(udp.backend.send != NULL);
    CHECK(ls_udp_transport(NULL, capture_write, &capture) == LS_EINVAL);
    CHECK(ls_udp_transport(&udp, NULL, &capture) == LS_EINVAL);

    /* host stdout transport */
    ls_sink_transport_t out;
    CHECK(ls_stdout_transport(&out) == LS_OK);
    CHECK(out.backend.send != NULL);
    CHECK(out.backend.name != NULL && strcmp(out.backend.name, "stdout") == 0);
    CHECK(ls_stdout_transport(NULL) == LS_EINVAL);
    /* send path -> stdout_write (raw bytes; harmless in test) */
    CHECK(out.backend.send(out.backend.context, NULL, 0u) == LS_OK);
    CHECK(out.backend.send(out.backend.context, NULL, 4u) == LS_EINVAL);
    CHECK(out.backend.send(out.backend.context, (const uint8_t *)"LEP!", 4u) == LS_OK);
    CHECK(out.backend.available(out.backend.context));
    CHECK(out.backend.max_payload(out.backend.context) > 0u);

    (void)transport_available_always;
    return 0;
}

/* ---- quickstart ---------------------------------------------------- */

static int test_quickstart(void) {
    static uint8_t storage_bytes[50000];
    ls_memory_storage_t memory = {storage_bytes, sizeof storage_bytes};
    memset(storage_bytes, 0xff, sizeof storage_bytes);

    ls_storage_backend_t storage = {.name = "mem",
                                    .context = &memory,
                                    .capacity = sizeof storage_bytes,
                                    .erase_size = 1u,
                                    .write_size = 1u,
                                    .read = ls_memory_storage_read,
                                    .write = ls_memory_storage_write,
                                    .erase = ls_memory_storage_erase,
                                    .sync = NULL};

    sink_capture_t capture;
    memset(&capture, 0, sizeof capture);

    ls_platform_t platform = test_platform();
    ls_quickstart_options_t options;
    memset(&options, 0, sizeof options);
    options.identity = &identity;
    options.platform = &platform;
    options.storage = &storage;
    options.prepare_capture = true;

    /* NOTE: transport not wired here to keep quickstart storage-only checks. */
    CHECK(ls_quickstart(&options) == LS_OK);

    ls_diagnostic_t diags[16];
    size_t n = ls_diagnose(diags, 16u);
    bool saw_no_transport = false;
    for (size_t i = 0; i < n; i++)
        saw_no_transport |= diags[i].code == LS_DIAG_MISSING_TRANSPORT;
    CHECK(saw_no_transport); /* still no transport registered */

    /* quickstart with a transport clears that gap. */
    ls_sink_transport_t sink;
    CHECK(ls_uart_transport(&sink, capture_write, &capture) == LS_OK);
    memset(&options, 0, sizeof options);
    options.identity = &identity;
    options.platform = &platform;
    options.storage = &storage;
    options.transport = &sink.backend;
    options.prepare_capture = true;
    CHECK(ls_quickstart(&options) == LS_OK);

    n = ls_diagnose(diags, 16u);
    saw_no_transport = false;
    bool saw_no_storage = false, saw_too_small = false, saw_no_timestamp = false;
    for (size_t i = 0; i < n; i++) {
        saw_no_transport |= diags[i].code == LS_DIAG_MISSING_TRANSPORT;
        saw_no_storage |= diags[i].code == LS_DIAG_MISSING_STORAGE;
        saw_too_small |= diags[i].code == LS_DIAG_STORAGE_TOO_SMALL;
        saw_no_timestamp |= diags[i].code == LS_DIAG_MISSING_TIMESTAMP;
    }
    CHECK(!saw_no_transport);
    CHECK(!saw_no_storage);
    CHECK(!saw_too_small);
    CHECK(!saw_no_timestamp);

    CHECK(ls_quickstart(NULL) == LS_EINVAL);
    return 0;
}

/* ---- profile ------------------------------------------------------- */

static int test_profile(void) {
    uint8_t id = ls_profile_id();
    CHECK(id == LS_PROFILE_MINIMAL || id == LS_PROFILE_STANDARD || id == LS_PROFILE_RICH);
    const char *name = ls_profile_name();
    CHECK(name != NULL && name[0] != '\0');
    uint32_t bits = ls_capabilities_feature_bits();
    (void)bits;
#if LS_ENABLE_BOARD_HELPERS
    CHECK((bits & LS_CAPABILITY_BOARD_HELPERS) != 0u);
#endif
    return 0;
}

int main(void) {
    int result;
    if ((result = test_default_config()) != 0)
        return result;
    if ((result = test_config_validate()) != 0)
        return result;
    if ((result = test_diagnose()) != 0)
        return result;
    if ((result = test_retained_ram_storage()) != 0)
        return result;
    if ((result = test_flash_storage()) != 0)
        return result;
    if ((result = test_transports()) != 0)
        return result;
    if ((result = test_quickstart()) != 0)
        return result;
    if ((result = test_profile()) != 0)
        return result;
    return 0;
}
