// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// src/board/transport_stdout.c
//
// Host stdout transport. NOT freestanding: writes LEP envelope bytes
// to stdout. Only active in hosted builds (__STDC_HOSTED__); on
// freestanding embedded targets ls_stdout_transport returns
// LS_ENOTSUP and embedded targets use ls_uart_transport/
// ls_usb_cdc_transport/ls_udp_transport.
//
// Normal runtime only; nothing here runs in the fault path.

#include <stddef.h>

#include "laststate/board.h"

#if defined(__STDC_HOSTED__) && (__STDC_HOSTED__)
#include <stdio.h>
#define LS_STDOUT_AVAILABLE 1
#else
#define LS_STDOUT_AVAILABLE 0
#endif

#if LS_ENABLE_BOARD_HELPERS

#if LS_STDOUT_AVAILABLE
/* ls_sink_write_fn sink: emit raw envelope bytes to stdout. */
static ls_result_t stdout_write(void *context, const uint8_t *data, size_t length) {
    (void)context;
    if (!data && length)
        return LS_EINVAL;
    if (length) {
        size_t written = fwrite(data, 1u, length, stdout);
        if (written != length)
            return LS_EIO;
    }
    (void)fflush(stdout);
    return LS_OK;
}
#endif

/* Ready-made host transport: raw LEP envelope bytes to stdout. */
ls_result_t ls_stdout_transport(ls_sink_transport_t *transport) {
    if (!transport)
        return LS_EINVAL;
#if LS_STDOUT_AVAILABLE
    /* Reuse the sink-transport machinery with a built-in stdout sink. */
    ls_result_t result = ls_uart_transport(transport, stdout_write, NULL);
    if (result != LS_OK)
        return result;
    transport->backend.name = "stdout";
    return LS_OK;
#else
    return LS_ENOTSUP;
#endif
}

#endif /* LS_ENABLE_BOARD_HELPERS */
