// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// ports/esp-idf/esp32_platform.c
//
// Ready-made ls_platform_t for ESP32 (ESP-IDF). NOT hardware-tested
// here; build-checked only when ESP-IDF is present. Normal runtime;
// not in the fault path; no allocation.
//
// SDK wiring (ESP-IDF):
//   timestamp_ms     <- esp_timer_get_time()/1000
//   reset            <- esp_restart()
//   reset_info       <- ls_esp_idf_reset_info (esp_reset_reason())
//   enter_critical   <- portENTER_CRITICAL (critical spinlock)
//   leave_critical   <- portEXIT_CRITICAL

#include "laststate/board.h"
#include "laststate/event.h"
#include "laststate/fault_handler.h"

#include "esp_idf.h"

ls_platform_t ls_esp32_platform(void);

#if defined(ESP_PLATFORM)

#include "esp_timer.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"

static portMUX_TYPE ls_esp32_mux = portMUX_INITIALIZER_UNLOCKED;

static uint32_t ls_esp32_timestamp_ms(void *context) {
    (void)context;
    return (uint32_t)(esp_timer_get_time() / 1000);
}
static void ls_esp32_reset(void *context) {
    (void)context;
    esp_restart();
}
static void ls_esp32_enter_critical(void *context) {
    (void)context;
    portENTER_CRITICAL(&ls_esp32_mux);
}
static void ls_esp32_leave_critical(void *context) {
    (void)context;
    portEXIT_CRITICAL(&ls_esp32_mux);
}

ls_platform_t ls_esp32_platform(void) {
    ls_platform_t platform = {0};
    platform.architecture = LS_ARCH_XTENSA;
    platform.rtos = "freertos";
    platform.timestamp_ms = ls_esp32_timestamp_ms;
    platform.reset = ls_esp32_reset;
    platform.reset_info = ls_esp_idf_reset_info;
    platform.enter_critical = ls_esp32_enter_critical;
    platform.leave_critical = ls_esp32_leave_critical;
    return platform;
}

#else

ls_platform_t ls_esp32_platform(void) {
    ls_platform_t platform = {0};
    platform.architecture = LS_ARCH_XTENSA;
    platform.rtos = "freertos";
    /* host stub: wire timestamp_ms/reset/reset_info/critical yourself */
    return platform;
}

#endif /* ESP_PLATFORM */
