// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// ls_rp2040_install_fault_handler - one-call fault-entry install. NOT hardware-tested.
// Normal runtime only; not called from the fault path; no allocation.

#include "laststate/fault_handler.h"

ls_result_t ls_rp2040_install_fault_handler(void) {
    return ls_arch_install_fault_handler();
}
