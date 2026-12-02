// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// src/core/stack_canary.c
//
// Per-task stack canary (LS_ENABLE_STACK_CANARY). Normal runtime;
// nothing here runs in the fault path; nothing allocates.
//
// Heap-free, bounded, deterministic.

#include "internal.h"

#if LS_ENABLE_STACK_CANARY
#define LS_CANARY_TASKS LS_HEALTH_CAPACITY
static struct {
    uint32_t name_hash;
    volatile uint32_t *address;
    uint32_t value;
    bool used;
} canary_registry[LS_CANARY_TASKS];

ls_result_t ls_stack_canary_arm(const char *task, volatile uint32_t *canary_address,
                                uint32_t canary_value) {
    if (!task || !canary_address)
        return LS_EINVAL;
    uint32_t hash = ls_hash_string(task);
    size_t slot = LS_CANARY_TASKS;
    for (size_t i = 0; i < LS_CANARY_TASKS; i++) {
        if (canary_registry[i].used && canary_registry[i].name_hash == hash) {
            slot = i;
            break;
        }
        if (!canary_registry[i].used && slot == LS_CANARY_TASKS)
            slot = i;
    }
    if (slot == LS_CANARY_TASKS)
        return LS_ENOSPACE;
    canary_registry[slot].name_hash = hash;
    canary_registry[slot].address = canary_address;
    canary_registry[slot].value = canary_value;
    canary_registry[slot].used = true;
    *canary_address = canary_value;
    return LS_OK;
}

ls_result_t ls_stack_canary_check(const char *task) {
    if (!task)
        return LS_EINVAL;
    uint32_t hash = ls_hash_string(task);
    for (size_t i = 0; i < LS_CANARY_TASKS; i++) {
        if (canary_registry[i].used && canary_registry[i].name_hash == hash) {
            if (*canary_registry[i].address != canary_registry[i].value)
                return LS_ECORRUPT;
            return LS_OK;
        }
    }
    return LS_EINVAL;
}
#endif
