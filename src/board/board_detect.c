// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// src/board/board_detect.c
//
// Board auto-detection from compile-time target macros. NOT
// hardware-tested per board; architecture detection is compile-time.
//
// Heap-free, bounded, deterministic.

#include "laststate/board_detect.h"
#include "laststate/config.h"

#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32) || defined(CONFIG_IDF_TARGET_ESP32)
#define LS_DETECTED_BOARD LS_BOARD_ESP32
#define LS_DETECTED_ARCH LS_ARCH_XTENSA
#elif defined(ARDUINO_ARCH_ESP32S2) || defined(CONFIG_IDF_TARGET_ESP32S2)
#define LS_DETECTED_BOARD LS_BOARD_ESP32
#define LS_DETECTED_ARCH LS_ARCH_XTENSA
#elif defined(ARDUINO_ARCH_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32S3)
#define LS_DETECTED_BOARD LS_BOARD_ESP32
#define LS_DETECTED_ARCH LS_ARCH_XTENSA
#elif defined(ARDUINO_ARCH_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32C3)
#define LS_DETECTED_BOARD LS_BOARD_ESP32
#define LS_DETECTED_ARCH LS_ARCH_RISCV
#elif defined(__STM32F4__) || defined(STM32F4) || defined(STM32F407xx) || defined(STM32F411xE) ||  \
    defined(STM32F4xx)
#define LS_DETECTED_BOARD LS_BOARD_STM32
#define LS_DETECTED_ARCH LS_ARCH_CORTEX_M
#elif defined(STM32F1) || defined(STM32F103xB) || defined(STM32F0) || defined(STM32L4) ||          \
    defined(STM32L4xx) || defined(STM32H7) || defined(STM32H7xx) || defined(STM32G4) ||            \
    defined(STM32G4xx) || defined(__STM32__)
#define LS_DETECTED_BOARD LS_BOARD_STM32
#define LS_DETECTED_ARCH LS_ARCH_CORTEX_M
#elif defined(PICO_RP2040) || defined(RP2040) || defined(ARDUINO_ARCH_RP2040) ||                   \
    defined(PICO_PLATFORM)
#define LS_DETECTED_BOARD LS_BOARD_RP2040
#define LS_DETECTED_ARCH LS_ARCH_CORTEX_M
#elif defined(NRF52840_XXAA) || defined(NRF52) || defined(NRF52832_XXAA) ||                        \
    defined(ARDUINO_ARCH_NRF52)
#define LS_DETECTED_BOARD LS_BOARD_NRF52
#define LS_DETECTED_ARCH LS_ARCH_CORTEX_M
#elif defined(NRF5340_XXAA) || defined(NRF53) || defined(NRF5340_XXAA_APPLICATION)
#define LS_DETECTED_BOARD LS_BOARD_NRF53
#define LS_DETECTED_ARCH LS_ARCH_CORTEX_M
#elif defined(__ARM_ARCH_6M__) || defined(__ARM_ARCH_7M__) || defined(__ARM_ARCH_7EM__) ||         \
    defined(__ARM_ARCH_8M_MAIN__) || defined(__ARM_ARCH_8M_BASE__) || defined(__CORTEX_M)
#define LS_DETECTED_BOARD LS_BOARD_CORTEX_M_OTHER
#define LS_DETECTED_ARCH LS_ARCH_CORTEX_M
#elif defined(__riscv)
#define LS_DETECTED_BOARD LS_BOARD_RISCV
#define LS_DETECTED_ARCH LS_ARCH_RISCV
#elif defined(__linux__) || defined(__APPLE__) || defined(_WIN32)
#define LS_DETECTED_BOARD LS_BOARD_LINUX
#define LS_DETECTED_ARCH LS_ARCH_LINUX
#else
#define LS_DETECTED_BOARD LS_BOARD_UNKNOWN
#define LS_DETECTED_ARCH LS_ARCH_UNKNOWN
#endif

ls_board_t ls_board_detect(void) {
#if defined(LS_BOARD_OVERRIDE)
    return (ls_board_t)LS_BOARD_OVERRIDE;
#else
    return LS_DETECTED_BOARD;
#endif
}

const char *ls_board_name(ls_board_t board) {
    switch (board) {
    case LS_BOARD_HOST:
        return "host";
    case LS_BOARD_ESP32:
        return "esp32";
    case LS_BOARD_STM32:
        return "stm32";
    case LS_BOARD_RP2040:
        return "rp2040";
    case LS_BOARD_NRF52:
        return "nrf52";
    case LS_BOARD_NRF53:
        return "nrf53";
    case LS_BOARD_CORTEX_M_OTHER:
        return "cortex-m";
    case LS_BOARD_RISCV:
        return "riscv";
    case LS_BOARD_LINUX:
        return "linux";
    case LS_BOARD_UNKNOWN:
    default:
        return "unknown";
    }
}

ls_platform_t ls_board_platform(ls_board_t board) {
    ls_platform_t platform;
    /* zero-init */
    platform.architecture = LS_ARCH_UNKNOWN;
    platform.rtos = NULL;
    platform.region = NULL;
    platform.device_group = NULL;
    platform.timestamp_ms = NULL;
    platform.timestamp_context = NULL;
    platform.reset = NULL;
    platform.reset_context = NULL;
    platform.reset_info = NULL;
    platform.reset_info_context = NULL;
    platform.enter_critical = NULL;
    platform.leave_critical = NULL;
    platform.critical_context = NULL;

    switch (board) {
    case LS_BOARD_ESP32:
        platform.architecture = LS_ARCH_XTENSA;
        break;
    case LS_BOARD_STM32:
    case LS_BOARD_RP2040:
    case LS_BOARD_NRF52:
    case LS_BOARD_NRF53:
    case LS_BOARD_CORTEX_M_OTHER:
        platform.architecture = LS_ARCH_CORTEX_M;
        break;
    case LS_BOARD_RISCV:
        platform.architecture = LS_ARCH_RISCV;
        break;
    case LS_BOARD_LINUX:
    case LS_BOARD_HOST:
        platform.architecture = LS_ARCH_LINUX;
        break;
    default:
        platform.architecture = LS_DETECTED_ARCH;
        break;
    }
    /* Per-port strong implementations wire timestamp_ms / reset /
       reset_info / enter_critical from the port SDK (e.g. ESP-IDF
       esp_timer_get_time + esp_restart + portENTER_CRITICAL; STM32
       HAL_GetTick + NVIC_SystemReset; RP2040 time_us_64 + watchdog
       reboot; nRF nrfx_rtc + NVIC_SystemReset). Absent a port, the
       integrator wires the remaining hooks; ls_diagnose() reports
       them. */
    switch (board) {
    case LS_BOARD_ESP32:
        platform.rtos = "freertos";
        break;
    case LS_BOARD_STM32:
    case LS_BOARD_RP2040:
    case LS_BOARD_NRF52:
    case LS_BOARD_NRF53:
    case LS_BOARD_CORTEX_M_OTHER:
        platform.rtos = "freertos";
        break;
    case LS_BOARD_LINUX:
    case LS_BOARD_HOST:
        platform.rtos = "none";
        break;
    default:
        break;
    }
    return platform;
}
