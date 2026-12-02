// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// src/board/transport.c
//
// Ready-made transports over a byte sink. The board supplies the
// half that touches hardware; Latch supplies framing, availability,
// and payload accounting.
//
// Normal runtime only. Nothing here runs in the fault path and
// nothing here allocates.
//
// Heap-free, bounded, deterministic.

#include "../core/internal.h"
#include "laststate/board.h"

#if LS_ENABLE_BOARD_HELPERS

/* A serial link moves bytes in small frames. 256 bytes keeps a UART
   envelope inside a typical driver buffer without assuming a link
   speed. Boards with a faster pipe raise the limit explicitly. */
#ifndef LS_SERIAL_MAX_PAYLOAD
#define LS_SERIAL_MAX_PAYLOAD 256u
#endif

static ls_result_t sink_send(void *context, const uint8_t *data, size_t length) {
    ls_sink_transport_t *transport = (ls_sink_transport_t *)context;
    if (!transport || !transport->write)
        return LS_EINVAL;
    if (!data && length)
        return LS_EINVAL;

    return transport->write(transport->sink_context, data, length);
}

static size_t sink_max_payload(void *context) {
    ls_sink_transport_t *transport = (ls_sink_transport_t *)context;
    if (!transport)
        return 0;

    return transport->payload_limit;
}

static bool sink_available(void *context) {
    ls_sink_transport_t *transport = (ls_sink_transport_t *)context;

    return transport != NULL && transport->write != NULL;
}

static ls_result_t sink_transport_init(ls_sink_transport_t *transport, ls_sink_write_fn write,
                                       void *context, const char *name, size_t payload_limit) {
    if (!transport || !write || !payload_limit)
        return LS_EINVAL;

    ls_memset(transport, 0, sizeof *transport);
    transport->write = write;
    transport->sink_context = context;
    transport->payload_limit = payload_limit;
    transport->backend.name = name;
    transport->backend.priority = 10;
    transport->backend.available = sink_available;
    transport->backend.send = sink_send;
    transport->backend.max_payload = sink_max_payload;
    transport->backend.context = transport;
    transport->backend.capabilities = LS_TRANSPORT_STREAM;
    return LS_OK;
}

ls_result_t ls_uart_transport(ls_sink_transport_t *transport, ls_sink_write_fn write,
                              void *context) {
    return sink_transport_init(transport, write, context, "uart", LS_SERIAL_MAX_PAYLOAD);
}

ls_result_t ls_usb_cdc_transport(ls_sink_transport_t *transport, ls_sink_write_fn write,
                                 void *context) {
    return sink_transport_init(transport, write, context, "usb-cdc", LS_SERIAL_MAX_PAYLOAD);
}

ls_result_t ls_udp_transport(ls_sink_transport_t *transport, ls_sink_write_fn write,
                             void *context) {
    /* UDP datagrams are not reordered-safe inside Latch; the sink sends
       one complete envelope per datagram. MTU kept conservative. */
    return sink_transport_init(transport, write, context, "udp", LS_SERIAL_MAX_PAYLOAD);
}

#endif /* LS_ENABLE_BOARD_HELPERS */
