// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// include/laststate/envelope.h
//
// LEP envelope API. Wraps a captured fault with identity, build,
// severity, and flags; this is the unit that gets authenticated,
// stored, and shipped to the Relay.
//
// Heap-free, bounded, deterministic.

#ifndef LASTSTATE_ENVELOPE_H
#define LASTSTATE_ENVELOPE_H

#include <stddef.h>
#include <stdint.h>
#include "event.h"
#define LS_LEP_HEADER_SIZE 24u
#define LS_LEP_VERSION_1 1u
#define LS_LEP_VERSION_2 2u
#define LS_LEP_MIN_SUPPORTED_VERSION 1u
#define LS_LEP_CURRENT_VERSION 2u
#define LS_LEP_MAX_SUPPORTED_VERSION 2u

#define LS_ENVELOPE_AUTHENTICATED 1u
#define LS_ENVELOPE_ENCRYPTED 2u
#define LS_ENVELOPE_AEAD 4u
#define LS_ENVELOPE_TRUNCATED 8u
#define LS_ENVELOPE_COMPRESSED 16u
/* Known flag bits: AUTHENTICATED | ENCRYPTED | AEAD | TRUNCATED | COMPRESSED. */
#define LS_ENVELOPE_KNOWN_FLAGS 0x1F
#define LS_ENVELOPE_SECURITY_METADATA_SIZE 28u
#define LS_ENVELOPE_REPLAY_WINDOW_SIZE 64u
typedef enum {
    LS_TLV_IDENTITY = 1,
    LS_TLV_RESET,
    LS_TLV_EVENT,
    LS_TLV_CPU,
    LS_TLV_FAULT,
    LS_TLV_BREADCRUMB,
    LS_TLV_METRIC,
    LS_TLV_POWER,
    LS_TLV_HEALTH,
    LS_TLV_ASSERT,
    LS_TLV_PERIPHERAL,
    LS_TLV_LOG,
    LS_TLV_MEMORY,
    LS_TLV_STACK,
    LS_TLV_HEAP,
    /* LEP v1 additive extensions. Legacy decoders skip unknown TLVs by length. */
    LS_TLV_CPU64,
    LS_TLV_BLACKBOX,
    LS_TLV_MISSION,
    LS_TLV_TIME_SYNC,
    LS_TLV_PROVISIONING,
    LS_TLV_SUPERVISOR,
    LS_TLV_ENVIRONMENT,
    /* Additive power-fail seal (TLV 23). Legacy decoders skip by length. */
    LS_TLV_POWERFAIL_SEAL = 23,
    /* Additive self-description (TLV 24). Legacy decoders skip by length. */
    LS_TLV_CAPABILITIES = 24
} ls_tlv_type_t;
typedef struct {
    uint8_t version, type, architecture, flags;
    uint32_t sequence, event_id, payload_length;
} ls_envelope_info_t;
typedef struct {
    uint32_t highest_sequence;
    uint64_t seen_sequences;
    bool initialized;
} ls_envelope_replay_t;
typedef ls_result_t (*ls_tlv_visitor_t)(void *context, uint16_t type, const uint8_t *value,
                                        uint16_t length);
/* Version-bound HKDF info label (ASCII, no NUL) for envelope key derivation:
 * "laststate/latch/envelope/v1" for LS_LEP_VERSION_1, "laststate/latch/envelope/v2"
 * for LS_LEP_VERSION_2, NULL for any other version. v1 and v2 never share
 * derived keys; no cross-version translation is performed. */
const char *envelope_hkdf_label(uint8_t version);
ls_result_t ls_envelope_validate(const uint8_t *data, size_t length, ls_envelope_info_t *info);
bool ls_envelope_is_truncated(const ls_envelope_info_t *info);
void ls_envelope_replay_reset(ls_envelope_replay_t *replay);
bool ls_envelope_replay_accept(ls_envelope_replay_t *replay, uint32_t sequence);
/* RECEIVE PATH: use ls_envelope_visit_secure() instead. This function bypasses
 * the reject_plaintext security policy: a plaintext envelope is visited even
 * when reject_plaintext is armed, so a collector calling this API can ingest
 * unauthenticated plaintext. It exists for device-side and diagnostics use. */
ls_result_t ls_envelope_visit(const uint8_t *data, size_t length, ls_tlv_visitor_t visitor,
                              void *context);
ls_result_t ls_envelope_decrypt_payload(const uint8_t *data, size_t length, uint8_t *plaintext,
                                        size_t capacity, size_t *plaintext_length);
/* Decrypts into workspace (which must be at least info.payload_length bytes)
 * and visits the plaintext TLVs. For encrypted envelopes a NULL workspace is
 * rejected with LS_EINVAL: this API always visits bytes, so verify-only callers should use
 * ls_envelope_decrypt_payload(data, length, NULL, 0, &len) or
 * ls_envelope_verify_auth() instead. In production (LS_REQUIRE_EXTERNAL_CRYPTO_PROVIDER)
 * replay-checked ls_envelope_visit_secure_replay() is required for authenticated envelopes. */
ls_result_t ls_envelope_visit_secure(const uint8_t *data, size_t length, uint8_t *workspace,
                                     size_t workspace_size, ls_tlv_visitor_t visitor,
                                     void *context);
/* Recommended collector receive path. As ls_envelope_visit_secure(), with replay-window acceptance
 * checked after authentication and before the visitor runs. NULL workspace is rejected with
 * LS_EINVAL for encrypted envelopes. */
ls_result_t ls_envelope_visit_secure_replay(const uint8_t *data, size_t length,
                                            ls_envelope_replay_t *replay, uint8_t *workspace,
                                            size_t workspace_size, ls_tlv_visitor_t visitor,
                                            void *context);
#endif
