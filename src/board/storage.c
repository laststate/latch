// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// src/board/storage.c
//
// Ready-made storage backends. A board describes its flash with an
// ls_flash_device_t and gets the transactional mirror layer for free;
// every board therefore shares the same host-testable code path.
//
// Normal runtime only. Nothing here runs in the fault path and
// nothing here allocates.
//
// Heap-free, bounded, deterministic.

#include "../core/internal.h"
#include "laststate/board.h"

#if LS_ENABLE_BOARD_HELPERS

/* ------------------------------------------------------------------ */
/* Flash device adapter                                                 */
/* ------------------------------------------------------------------ */

ls_result_t ls_flash_device_backend(ls_storage_backend_t *backend,
                                    const ls_flash_device_t *device) {
    if (!backend || !device || !device->read || !device->write || !device->erase)
        return LS_EINVAL;
    if (!device->capacity || !device->erase_size)
        return LS_EINVAL;
    if (device->write_size && device->write_size > device->erase_size)
        return LS_EINVAL;

    ls_memset(backend, 0, sizeof *backend);
    backend->name = "flash";
    backend->context = device->context;
    backend->capacity = device->capacity;
    backend->erase_size = device->erase_size;
    backend->write_size = device->write_size ? device->write_size : 1u;
    backend->read = device->read;
    backend->write = device->write;
    backend->erase = device->erase;
    backend->sync = device->sync;
    return LS_OK;
}

ls_result_t ls_flash_storage_init(ls_flash_storage_t *storage, const ls_flash_device_t *device,
                                  uint8_t *workspace, size_t workspace_size,
                                  size_t logical_capacity) {
    if (!storage || !device || !workspace)
        return LS_EINVAL;
    if (!logical_capacity || workspace_size < logical_capacity)
        return LS_EINVAL;

    ls_storage_backend_t raw;
    ls_result_t result = ls_flash_device_backend(&raw, device);
    if (result != LS_OK)
        return result;

    result = ls_flash_mirror_init(&storage->mirror, &raw, workspace, logical_capacity);
    if (result != LS_OK)
        return result;

    storage->workspace = workspace;
    storage->logical_capacity = logical_capacity;
    storage->backend = storage->mirror.backend;
    return LS_OK;
}

/* ------------------------------------------------------------------ */
/* Retained RAM storage                                                 */
/* ------------------------------------------------------------------ */

static ls_result_t retained_bounds(const ls_retained_storage_t *storage, size_t offset,
                                   size_t length) {
    if (!storage || !storage->data || offset > storage->size || length > storage->size - offset)
        return LS_EINVAL;

    return LS_OK;
}

static ls_result_t retained_read(void *context, size_t offset, void *dst, size_t length) {
    ls_retained_storage_t *storage = (ls_retained_storage_t *)context;
    if (!dst && length)
        return LS_EINVAL;

    ls_result_t result = retained_bounds(storage, offset, length);
    if (result == LS_OK && length)
        ls_memcpy(dst, storage->data + offset, length);

    return result;
}

static ls_result_t retained_write(void *context, size_t offset, const void *src, size_t length) {
    ls_retained_storage_t *storage = (ls_retained_storage_t *)context;
    if (!src && length)
        return LS_EINVAL;

    ls_result_t result = retained_bounds(storage, offset, length);
    if (result == LS_OK && length)
        ls_memcpy(storage->data + offset, src, length);

    return result;
}

static ls_result_t retained_erase(void *context, size_t offset, size_t length) {
    ls_retained_storage_t *storage = (ls_retained_storage_t *)context;

    ls_result_t result = retained_bounds(storage, offset, length);
    if (result == LS_OK && length)
        ls_memset(storage->data + offset, 0xff, length);

    return result;
}

ls_result_t ls_retained_ram_storage(ls_retained_storage_t *storage, uint8_t *buffer, size_t size) {
    if (!storage || !buffer || !size)
        return LS_EINVAL;

    ls_memset(storage, 0, sizeof *storage);
    storage->data = buffer;
    storage->size = size;
    storage->backend.name = "retained-ram";
    storage->backend.context = storage;
    storage->backend.capacity = size;
    storage->backend.erase_size = size;
    storage->backend.write_size = 1u;
    storage->backend.read = retained_read;
    storage->backend.write = retained_write;
    storage->backend.erase = retained_erase;
    return LS_OK;
}

/* ------------------------------------------------------------------ */
/* Per-board ready-made storage backends                                */
/* ------------------------------------------------------------------ */
/*
 * Each board constructor is a thin, host-testable wrapper over
 * ls_flash_storage_init() with that board's flash geometry. The
 * vendor-specific half (reading/writing/erasing the actual device)
 * stays in a caller- or port-supplied ls_flash_device_t named
 * `device`; `workspace` (>= logical_capacity) is caller-owned and must
 * outlive the storage. No allocation. NOT hardware-tested unless the
 * board port is; geometry follows the board's erase unit.
 *
 * `device->erase_size` must be the board's erase sector; on the listed
 * boards this is 4096 bytes. `device->write_size` 1 or the board's
 * minimum program unit. */

static ls_result_t board_flash_storage(ls_flash_storage_t *storage, const ls_flash_device_t *device,
                                       uint8_t *workspace, size_t workspace_size,
                                       size_t logical_capacity, size_t erase_size,
                                       const char *name) {
    ls_flash_device_t local;
    if (!device)
        return LS_EINVAL;
    local = *device;
    if (!local.erase_size)
        local.erase_size = erase_size;
    if (!local.write_size)
        local.write_size = 1u;
    /* name is applied by the caller-visible backend after init */
    ls_result_t result =
        ls_flash_storage_init(storage, &local, workspace, workspace_size,
                              logical_capacity ? logical_capacity : local.capacity);
    if (result == LS_OK && name)
        storage->backend.name = name;
    return result;
}

/* ESP32: partition-backed flash (4 KiB erase sector). On ESP-IDF,
   build `device` from esp_partition_read/write/erase_range; see
   ports/esp-idf. Host-tested via a supplied device. */
ls_result_t ls_esp32_partition_storage(ls_flash_storage_t *storage,
                                       const ls_flash_device_t *partition, uint8_t *workspace,
                                       size_t workspace_size, size_t logical_capacity) {
    return board_flash_storage(storage, partition, workspace, workspace_size, logical_capacity,
                               4096u, "esp32-partition");
}

/* STM32 internal flash (4 KiB erase page; some parts 2 KiB - set
   device->erase_size to match). */
ls_result_t ls_stm32_flash_storage(ls_flash_storage_t *storage, const ls_flash_device_t *device,
                                   uint8_t *workspace, size_t workspace_size,
                                   size_t logical_capacity) {
    return board_flash_storage(storage, device, workspace, workspace_size, logical_capacity, 4096u,
                               "stm32-flash");
}

/* RP2040 internal flash (4 KiB erase sector). */
ls_result_t ls_rp2040_flash_storage(ls_flash_storage_t *storage, const ls_flash_device_t *device,
                                    uint8_t *workspace, size_t workspace_size,
                                    size_t logical_capacity) {
    return board_flash_storage(storage, device, workspace, workspace_size, logical_capacity, 4096u,
                               "rp2040-flash");
}

/* nRF52/53 NVS / flash region (4 KiB page; UICR uses 4 KiB pages). */
ls_result_t ls_nrf_nvs_storage(ls_flash_storage_t *storage, const ls_flash_device_t *device,
                               uint8_t *workspace, size_t workspace_size, size_t logical_capacity) {
    return board_flash_storage(storage, device, workspace, workspace_size, logical_capacity, 4096u,
                               "nrf-nvs");
}

#endif /* LS_ENABLE_BOARD_HELPERS */
