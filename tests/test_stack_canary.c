// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tests/test_stack_canary.c
//
// C3 per-task stack canary (LS_ENABLE_STACK_CANARY).

#include <stdint.h>

#include "laststate/latch.h"
#include "laststate/memory.h"

#if !LS_ENABLE_STACK_CANARY
#error "test_stack_canary must be compiled with LS_ENABLE_STACK_CANARY=1"
#endif

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            return __LINE__;                                                                       \
        }                                                                                          \
    } while (0)

int main(void) {
    volatile uint32_t canary = 0u;
    static volatile uint32_t other = 0u;

    CHECK(ls_stack_canary_arm(NULL, &canary, 0x51ac7e5au) == LS_EINVAL);
    CHECK(ls_stack_canary_arm("task", NULL, 0x51ac7e5au) == LS_EINVAL);

    CHECK(ls_stack_canary_arm("task", &canary, 0x51ac7e5au) == LS_OK);
    CHECK(canary == 0x51ac7e5au);          /* arm writes the canary */
    CHECK(ls_stack_canary_check("task") == LS_OK);

    canary = 0xdeadbeefu;                  /* overflow overwrites it */
    CHECK(ls_stack_canary_check("task") == LS_ECORRUPT);

    CHECK(ls_stack_canary_check("unknown") == LS_EINVAL);
    CHECK(ls_stack_canary_check(NULL) == LS_EINVAL);

    /* re-arm same task name reuses its slot */
    CHECK(ls_stack_canary_arm("task", &other, 1u) == LS_OK);
    CHECK(ls_stack_canary_check("task") == LS_OK);

    return 0;
}
