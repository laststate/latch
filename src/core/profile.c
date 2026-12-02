// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// src/board/profile.c
//
// Reports the compiled-in feature profile and the feature bits that
// travel in the capabilities TLV. Kept in every profile, including the
// constrained one, because a build needs to be able to describe
// itself.
//
// Heap-free, bounded, deterministic.

#include "laststate/board.h"

uint8_t ls_profile_id(void) {
    return (uint8_t)LS_PROFILE;
}

const char *ls_profile_name(void) {
    switch (LS_PROFILE) {
    case LS_PROFILE_MINIMAL:
        return "minimal";
    case LS_PROFILE_STANDARD:
        return "standard";
    case LS_PROFILE_RICH:
        return "rich";
    default:
        return "unknown";
    }
}

uint32_t ls_capabilities_feature_bits(void) {
    uint32_t bits = 0u;
#if LS_ENABLE_BREADCRUMBS
    bits |= LS_CAPABILITY_BREADCRUMBS;
#endif
#if LS_ENABLE_METRICS
    bits |= LS_CAPABILITY_METRICS;
#endif
#if LS_ENABLE_LOGS
    bits |= LS_CAPABILITY_LOGS;
#endif
#if LS_ENABLE_POWER_SAMPLES
    bits |= LS_CAPABILITY_POWER_SAMPLES;
#endif
#if LS_ENABLE_STACK_SNAPSHOT
    bits |= LS_CAPABILITY_STACK_SNAPSHOT;
#endif
#if LS_ENABLE_POWERFAIL_SEAL
    bits |= LS_CAPABILITY_POWERFAIL_SEAL;
#endif
#if LS_ENABLE_WIDE_CONTEXT
    bits |= LS_CAPABILITY_WIDE_CONTEXT;
#endif
#if LS_ENABLE_BOARD_HELPERS
    bits |= LS_CAPABILITY_BOARD_HELPERS;
#endif
#if LS_ENABLE_CAPABILITIES_TLV
    bits |= LS_CAPABILITY_CAPABILITIES_TLV;
#endif
#if LS_ENABLE_DEFAULT_REDACTION
    bits |= LS_CAPABILITY_DEFAULT_REDACTION;
#endif
#if LS_ENABLE_TYPED_RECORDING
    bits |= LS_CAPABILITY_TYPED_RECORDING;
#endif
#if LS_ENABLE_WATCHDOG_LABELS
    bits |= LS_CAPABILITY_WATCHDOG_LABELS;
#endif
#if LS_ENABLE_STACK_CANARY
    bits |= LS_CAPABILITY_STACK_CANARY;
#endif
    return bits;
}
