// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// include/laststate/board.h
//
// Board-integration surface. Ready-made storage backends, transports,
// platform defaults, and configuration diagnostics so an integrator
// wires Latch up in minutes instead of writing per-board boilerplate.
//
// Everything declared here runs in normal runtime context. None of it
// is called from the fault path, and none of it allocates.
//
// Heap-free, bounded, deterministic.

#ifndef LASTSTATE_BOARD_H
#define LASTSTATE_BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "event.h"
#include "flash_storage.h"
#include "identity.h"
#include "noinit.h"
#include "platform.h"
#include "storage.h"
#include "transport.h"

/* ------------------------------------------------------------------ */
/* Platform descriptor                                                 */
/* ------------------------------------------------------------------ */

/*
 * A platform descriptor carries the port-specific callbacks that
 * ls_default_config() copies into an ls_config_t. Each board port
 * exposes one (see ports/<board>/<board>_board.h). Passing NULL to
 * ls_default_config() selects the portable defaults: no timestamp, no
 * reset callback, no critical section, unknown architecture.
 */
typedef struct {
    ls_architecture_t architecture;
    const char *rtos;
    const char *region;
    const char *device_group;
    ls_timestamp_fn timestamp_ms;
    void *timestamp_context;
    ls_reset_fn reset;
    void *reset_context;
    ls_reset_info_t (*reset_info)(void *context);
    void *reset_info_context;
    ls_critical_fn enter_critical;
    ls_critical_fn leave_critical;
    void *critical_context;
} ls_platform_t;

#if LS_ENABLE_BOARD_HELPERS

/*
 * Fills `config` with the defaults described by `platform`.
 *
 * `identity` must stay valid for the lifetime of the runtime: Latch
 * keeps the pointer, it does not copy the struct.
 *
 * Returns LS_EINVAL when config or identity is NULL, LS_EINVAL when
 * the identity has no firmware build id that Latch accepts, and
 * LS_OK otherwise.
 */
ls_result_t ls_default_config(ls_config_t *config, const ls_identity_t *identity,
                              const ls_platform_t *platform);

/* ------------------------------------------------------------------ */
/* Quickstart                                                           */
/* ------------------------------------------------------------------ */

typedef struct {
    const ls_identity_t *identity;
    const ls_platform_t *platform;
    /* Optional. When NULL the runtime still boots but cannot persist
       an envelope; ls_diagnose() reports the gap. */
    ls_storage_backend_t *storage;
    /* Optional. When NULL the runtime captures but cannot deliver. */
    ls_transport_backend_t *transport;
    /* Call ls_capture_minimal_prepare() before ls_boot(). Required for
       the retained fault snapshot to carry the build hash. */
    bool prepare_capture;
} ls_quickstart_options_t;

/*
 * Fills a config, calls ls_init(), registers the optional storage and
 * transport, and calls ls_boot().
 *
 * Returns the first failing step. Use ls_diagnose() afterwards to
 * explain what is still missing.
 */
ls_result_t ls_quickstart(const ls_quickstart_options_t *options);

/* ------------------------------------------------------------------ */
/* Diagnostics                                                          */
/* ------------------------------------------------------------------ */

typedef enum {
    LS_DIAG_OK = 0,
    LS_DIAG_MISSING_IDENTITY,
    LS_DIAG_MISSING_TIMESTAMP,
    LS_DIAG_MISSING_RESET,
    LS_DIAG_MISSING_RESET_INFO,
    LS_DIAG_MISSING_CRITICAL,
    LS_DIAG_MISSING_STORAGE,
    LS_DIAG_MISSING_TRANSPORT,
    LS_DIAG_STORAGE_TOO_SMALL,
    LS_DIAG_INVALID_BUILD_ID
} ls_diagnostic_code_t;

typedef struct {
    ls_diagnostic_code_t code;
    /* Static, actionable text. Never NULL. */
    const char *message;
} ls_diagnostic_t;

/*
 * Lists what the runtime is still missing after ls_init()/ls_boot().
 *
 * Writes at most `capacity` entries and returns how many entries the
 * full report holds, so a caller can detect truncation by comparing the
 * result against the capacity it passed. A return value of 0 means the
 * configuration is complete.
 */
size_t ls_diagnose(ls_diagnostic_t *out, size_t capacity);

/*
 * Validates a configuration before ls_init().
 *
 * Same list contract as ls_diagnose() applied to `config`: writes at
 * most `capacity` entries and returns the full number of findings.
 * Storage and transport are not part of ls_config_t; check those with
 * ls_diagnose() after ls_init()/ls_boot().
 */
size_t ls_config_validate(const ls_config_t *config, ls_diagnostic_t *out, size_t capacity);

/* ------------------------------------------------------------------ */
/* Storage backends                                                     */
/* ------------------------------------------------------------------ */

/*
 * A flash-like device: NOR semantics where a program can only clear
 * bits, and an erase restores a sector to 0xFF. Board ports describe
 * their on-chip flash with this struct, which keeps every board on the
 * same host-testable code path.
 */
typedef struct {
    void *context;
    size_t capacity;
    size_t erase_size;
    size_t write_size;
    ls_result_t (*read)(void *context, size_t offset, void *dst, size_t length);
    ls_result_t (*write)(void *context, size_t offset, const void *src, size_t length);
    ls_result_t (*erase)(void *context, size_t offset, size_t length);
    ls_result_t (*sync)(void *context);
} ls_flash_device_t;

/*
 * Wraps a flash device in the ls_storage_backend_t that Latch consumes.
 * The backend borrows `device`; both objects must outlive the backend.
 */
ls_result_t ls_flash_device_backend(ls_storage_backend_t *backend, const ls_flash_device_t *device);

/*
 * A flash-backed storage backend with the transactional mirror layer
 * applied, so a power loss during a commit never destroys the previous
 * record. `workspace` must hold at least `workspace_size` bytes, which
 * must be at least `logical_capacity`, and both must stay valid for the
 * lifetime of the storage.
 */
typedef struct {
    ls_storage_backend_t backend;
    ls_flash_mirror_t mirror;
    uint8_t *workspace;
    size_t logical_capacity;
} ls_flash_storage_t;

ls_result_t ls_flash_storage_init(ls_flash_storage_t *storage, const ls_flash_device_t *device,
                                  uint8_t *workspace, size_t workspace_size,
                                  size_t logical_capacity);

/*
 * Retained-RAM storage. Survives a warm reset but not a power cycle,
 * so it is only appropriate for boards that also keep a durable copy.
 * The buffer is supplied by the caller and should be declared with
 * LS_NOINIT so it lands in a section the reset path preserves.
 */
typedef struct {
    ls_storage_backend_t backend;
    uint8_t *data;
    size_t size;
} ls_retained_storage_t;

ls_result_t ls_retained_ram_storage(ls_retained_storage_t *storage, uint8_t *buffer, size_t size);

/*
 * Per-board ready-made storage. Thin wrappers over
 * ls_flash_storage_init() with each board's erase geometry; the
 * vendor half stays in a caller/port-supplied ls_flash_device_t.
 * `workspace` (>= logical_capacity) is caller-owned. `logical_capacity`
 * 0 selects the device capacity. NOT hardware-tested unless the board
 * port is; host-tested via a supplied device.
 */
ls_result_t ls_esp32_partition_storage(ls_flash_storage_t *storage,
                                       const ls_flash_device_t *partition, uint8_t *workspace,
                                       size_t workspace_size, size_t logical_capacity);
ls_result_t ls_stm32_flash_storage(ls_flash_storage_t *storage, const ls_flash_device_t *device,
                                   uint8_t *workspace, size_t workspace_size,
                                   size_t logical_capacity);
ls_result_t ls_rp2040_flash_storage(ls_flash_storage_t *storage, const ls_flash_device_t *device,
                                    uint8_t *workspace, size_t workspace_size,
                                    size_t logical_capacity);
ls_result_t ls_nrf_nvs_storage(ls_flash_storage_t *storage, const ls_flash_device_t *device,
                               uint8_t *workspace, size_t workspace_size, size_t logical_capacity);

/* ------------------------------------------------------------------ */
/* Transports                                                           */
/* ------------------------------------------------------------------ */

/* A byte sink: the board-specific half of a serial transport. */
typedef ls_result_t (*ls_sink_write_fn)(void *context, const uint8_t *data, size_t length);

typedef struct {
    ls_transport_backend_t backend;
    ls_sink_write_fn write;
    void *sink_context;
    size_t payload_limit;
} ls_sink_transport_t;

/*
 * A UART transport over a byte sink. The sink is expected to block
 * until the bytes are accepted by the UART driver.
 */
ls_result_t ls_uart_transport(ls_sink_transport_t *transport, ls_sink_write_fn write,
                              void *context);

/*
 * A USB CDC transport over a byte sink. CDC framing is handled by the
 * board's USB stack, so the sink receives raw envelope bytes.
 */
ls_result_t ls_usb_cdc_transport(ls_sink_transport_t *transport, ls_sink_write_fn write,
                                 void *context);

/*
 * A UDP transport over a datagram byte sink. The sink receives one
 * full envelope per call and sends it as a single datagram; `write`
 * must block until the datagram is queued.
 */
ls_result_t ls_udp_transport(ls_sink_transport_t *transport, ls_sink_write_fn write, void *context);

/*
 * Host-only transport emitting raw LEP envelope bytes to stdout.
 * Not freestanding; embedded targets use the byte-sink transports.
 */
ls_result_t ls_stdout_transport(ls_sink_transport_t *transport);

#endif /* LS_ENABLE_BOARD_HELPERS */

/* ------------------------------------------------------------------ */
/* Capabilities                                                         */
/* ------------------------------------------------------------------ */

/* Feature bits reported in the capabilities TLV. */
enum {
    LS_CAPABILITY_BREADCRUMBS = 1u << 0,
    LS_CAPABILITY_METRICS = 1u << 1,
    LS_CAPABILITY_LOGS = 1u << 2,
    LS_CAPABILITY_POWER_SAMPLES = 1u << 3,
    LS_CAPABILITY_STACK_SNAPSHOT = 1u << 4,
    LS_CAPABILITY_POWERFAIL_SEAL = 1u << 5,
    LS_CAPABILITY_WIDE_CONTEXT = 1u << 6,
    LS_CAPABILITY_BOARD_HELPERS = 1u << 7,
    LS_CAPABILITY_CAPABILITIES_TLV = 1u << 8,
    LS_CAPABILITY_DEFAULT_REDACTION = 1u << 9,
    LS_CAPABILITY_TYPED_RECORDING = 1u << 10,
    LS_CAPABILITY_WATCHDOG_LABELS = 1u << 11,
    LS_CAPABILITY_STACK_CANARY = 1u << 12
};

/* The compiled-in feature profile. */
uint8_t ls_profile_id(void);
const char *ls_profile_name(void);

/* The feature bits this build compiled in. */
uint32_t ls_capabilities_feature_bits(void);

#endif
