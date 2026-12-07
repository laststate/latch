// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tests/test_envelope_errors.c
//
// LEP envelope negative tests. Malformed, truncated, and oversized
// frames must be rejected without panic.
//
// Heap-free, bounded, deterministic.

#include <stdio.h>
#include <string.h>
#include "laststate/latch.h"
#include "../src/core/internal.h"
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "envelope errors failed: %s:%d\n", #x, __LINE__);                      \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
static uint8_t retained[40000], captured[LS_MAX_EVENT_SIZE];
static size_t captured_length;
static bool available(void *x) {
    (void)x;
    return true;
}
static size_t mtu(void *x) {
    (void)x;
    return sizeof captured;
}
static ls_result_t send_data(void *x, const uint8_t *data, size_t length) {
    (void)x;
    memcpy(captured, data, length);
    captured_length = length;
    return LS_OK;
}
static ls_result_t accept_visit(void *c, uint16_t t, const uint8_t *v, uint16_t l) {
    (void)t;
    (void)v;
    (void)l;
    if (c)
        ++*(unsigned *)c;
    return LS_OK;
}
static void write_u32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}
static ls_result_t stop_visit(void *c, uint16_t t, const uint8_t *v, uint16_t l) {
    (void)c;
    (void)t;
    (void)v;
    (void)l;
    return LS_EAGAIN;
}
/* Visitor that records the first type-1 (IDENTITY) value seen, skipping unknown
 * TLV types by length as any receiver must. */
typedef struct {
    unsigned type1_seen;
    uint8_t first[2];
    uint16_t unknown_seen;
} tlv_probe_t;
static ls_result_t probe_visit(void *c, uint16_t t, const uint8_t *v, uint16_t l) {
    tlv_probe_t *probe = c;
    if (t == 1u) {
        ++probe->type1_seen;
        if (l == 2u && probe->type1_seen == 1u) {
            probe->first[0] = v[0];
            probe->first[1] = v[1];
        }
    } else if (t != LS_TLV_RESET && t != LS_TLV_EVENT) {
        ++probe->unknown_seen;
    }
    return LS_OK;
}
/* Build a minimal AEAD-sealed empty-payload envelope for `version` with
 * version-bound HKDF, mirroring the runtime construction. Returns total size. */
#define SEALED_MIN_SIZE                                                                            \
    (LS_LEP_HEADER_SIZE + LS_ENVELOPE_SECURITY_METADATA_SIZE + 4u + LS_AEAD_TAG_SIZE)
static size_t seal_minimal(uint8_t version, const uint8_t key[LS_SECURITY_KEY_SIZE],
                           uint32_t key_id, uint8_t out[SEALED_MIN_SIZE]) {
    const size_t meta = LS_ENVELOPE_SECURITY_METADATA_SIZE;
    memset(out, 0, SEALED_MIN_SIZE);
    write_u32(out, LS_MAGIC);
    out[4] = version;
    out[5] = (uint8_t)LS_EVENT_ERROR;
    out[6] = 0u;
    out[7] = (uint8_t)(LS_ENVELOPE_AUTHENTICATED | LS_ENVELOPE_ENCRYPTED | LS_ENVELOPE_AEAD);
    write_u32(out + 8u, 7u);  /* sequence */
    write_u32(out + 12u, 9u); /* event_id */
    write_u32(out + 16u, 0u); /* payload_length */
    write_u32(out + 20u, ls_crc32(out, 20u));
    uint8_t *metadata = out + LS_LEP_HEADER_SIZE;
    for (size_t i = 0; i < LS_XCHACHA20_NONCE_SIZE; ++i)
        metadata[i] = (uint8_t)(0x10u + i + version);
    write_u32(metadata + LS_XCHACHA20_NONCE_SIZE, key_id);
    const char *label = envelope_hkdf_label(version);
    uint8_t salt[12];
    write_u32(salt, key_id);
    write_u32(salt + 4u, 7u);
    write_u32(salt + 8u, 9u);
    uint8_t derived[32];
    ls_result_t r =
        ls_hkdf_sha256(salt, sizeof salt, key, LS_SECURITY_KEY_SIZE, (const uint8_t *)label,
                       ls_string_length(label), derived, sizeof derived);
    if (r != LS_OK) {
        ls_secure_zero(derived, sizeof derived);
        return 0u;
    }
    write_u32(out + LS_LEP_HEADER_SIZE + meta, ls_crc32(metadata, meta));
    ls_result_t sealed =
        ls_xchacha20_poly1305_encrypt(derived, metadata, out, LS_LEP_HEADER_SIZE + meta, NULL, NULL,
                                      0u, out + LS_LEP_HEADER_SIZE + meta + 4u);
    ls_secure_zero(derived, sizeof derived);
    if (sealed != LS_OK)
        return 0u;
    return SEALED_MIN_SIZE;
}
static const uint8_t golden_vector[] = {0x4c, 0x53, 0x54, 0x50, 0x01, 0x02, 0x00, 0x00, 0x07,
                                        0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x06, 0x00,
                                        0x00, 0x00, 0x74, 0xdd, 0xc4, 0x89, 0x01, 0x00, 0x02,
                                        0x00, 0xaa, 0xbb, 0xea, 0x84, 0xcc, 0xd8};
/* Canonical 34-byte LEP v2 golden; byte-identical to tests/vectors/lep-v2-basic.hex
 * and protocol/test-vectors/valid/lep-v2-basic.hex. */
static const uint8_t golden_vector_v2[] = {0x4c, 0x53, 0x54, 0x50, 0x02, 0x02, 0x00, 0x00, 0x07,
                                           0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x06, 0x00,
                                           0x00, 0x00, 0x86, 0x69, 0x0c, 0xa0, 0x01, 0x00, 0x02,
                                           0x00, 0xaa, 0xbb, 0xea, 0x84, 0xcc, 0xd8};
static const uint8_t truncated_vector[] = {0x4c, 0x53, 0x54, 0x50, 0x01, 0x02, 0x00, 0x08, 0x07,
                                           0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x06, 0x00,
                                           0x00, 0x00, 0x19, 0x0e, 0xc7, 0xd3, 0x01, 0x00, 0x02,
                                           0x00, 0xaa, 0xbb, 0xea, 0x84, 0xcc, 0xd8};
static const uint8_t unknown_flag_vector[] = {0x4c, 0x53, 0x54, 0x50, 0x01, 0x02, 0x00, 0x80, 0x07,
                                              0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x06, 0x00,
                                              0x00, 0x00, 0x63, 0xf8, 0xae, 0x29, 0x01, 0x00, 0x02,
                                              0x00, 0xaa, 0xbb, 0xea, 0x84, 0xcc, 0xd8};
static const uint8_t malformed_tlv_vector[] = {0x4c, 0x53, 0x54, 0x50, 0x01, 0x02, 0x00, 0x00, 0x07,
                                               0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x06, 0x00,
                                               0x00, 0x00, 0x74, 0xdd, 0xc4, 0x89, 0x00, 0x00, 0x02,
                                               0x00, 0xaa, 0xbb, 0x4f, 0x57, 0x90, 0x13};
int main(void) {
    /* LEP v2 promotion constants. */
    CHECK(LS_LEP_CURRENT_VERSION == 2u);
    CHECK(LS_LEP_MIN_SUPPORTED_VERSION == 1u);
    CHECK(LS_LEP_MAX_SUPPORTED_VERSION == 2u);
    CHECK(LS_LEP_VERSION_1 == 1u);
    CHECK(LS_LEP_VERSION_2 == 2u);
    CHECK(LS_PROTOCOL_VERSION == 2u);
    CHECK(LS_ENVELOPE_KNOWN_FLAGS == 0x1F);
    CHECK(LS_ENVELOPE_COMPRESSED == 16u);
    CHECK(LS_ENVELOPE_AUTHENTICATED == 1u && LS_ENVELOPE_ENCRYPTED == 2u);
    CHECK(LS_ENVELOPE_AEAD == 4u && LS_ENVELOPE_TRUNCATED == 8u);
    /* Version-bound HKDF info labels; never shared across versions. */
    CHECK(strcmp(envelope_hkdf_label(LS_LEP_VERSION_1), "laststate/latch/envelope/v1") == 0);
    CHECK(strcmp(envelope_hkdf_label(LS_LEP_VERSION_2), "laststate/latch/envelope/v2") == 0);
    CHECK(envelope_hkdf_label(0u) == NULL);
    CHECK(envelope_hkdf_label(3u) == NULL);
    CHECK(envelope_hkdf_label(0xffu) == NULL);
    ls_envelope_info_t golden;
    /* v1 golden still valid. */
    CHECK(ls_envelope_validate(golden_vector, sizeof golden_vector, &golden) == LS_OK);
    CHECK(golden.version == LS_LEP_VERSION_1 && golden.sequence == 7 && golden.event_id == 9);
    CHECK(!ls_envelope_is_truncated(&golden));
    /* accept v2 golden. */
    ls_envelope_info_t golden_v2;
    CHECK(ls_envelope_validate(golden_vector_v2, sizeof golden_vector_v2, &golden_v2) == LS_OK);
    CHECK(golden_v2.version == LS_LEP_VERSION_2 && golden_v2.sequence == 7 &&
          golden_v2.event_id == 9);
    CHECK(golden_v2.payload_length == 6u && !ls_envelope_is_truncated(&golden_v2));
    /* reject version==3 with recalculated header CRC. */
    uint8_t version3[sizeof golden_vector_v2];
    memcpy(version3, golden_vector_v2, sizeof version3);
    version3[4] = 3u;
    write_u32(version3 + 20u, ls_crc32(version3, 20u));
    CHECK(ls_envelope_validate(version3, sizeof version3, NULL) == LS_ECORRUPT);
    /* reject unknown flag bit 0x20 with recalculated header CRC. */
    uint8_t bad_flags[sizeof golden_vector_v2];
    memcpy(bad_flags, golden_vector_v2, sizeof bad_flags);
    bad_flags[7] = 0x20u;
    write_u32(bad_flags + 20u, ls_crc32(bad_flags, 20u));
    CHECK(ls_envelope_validate(bad_flags, sizeof bad_flags, NULL) == LS_ECORRUPT);
    CHECK(ls_envelope_validate(truncated_vector, sizeof truncated_vector, &golden) == LS_OK &&
          ls_envelope_is_truncated(&golden));
    CHECK(!ls_envelope_is_truncated(NULL));
    ls_envelope_replay_reset(NULL);
    CHECK(!ls_envelope_replay_accept(NULL, 1u));
    ls_envelope_replay_t replay = {0};
    ls_envelope_replay_reset(&replay);
    CHECK(ls_envelope_replay_accept(&replay, 10u));
    CHECK(ls_envelope_replay_accept(&replay, 100u));
    CHECK(!ls_envelope_replay_accept(&replay, 10u));
    CHECK(ls_envelope_replay_accept(&replay, 99u));
    CHECK(ls_envelope_validate(unknown_flag_vector, sizeof unknown_flag_vector, 0) == LS_ECORRUPT);
    CHECK(ls_envelope_validate(malformed_tlv_vector, sizeof malformed_tlv_vector, 0) ==
          LS_ECORRUPT);
    ls_identity_t identity = {.firmware_build_id = "enverror"};
    ls_config_t config = {.identity = &identity};
    ls_memory_storage_t memory = {retained, sizeof retained};
    ls_storage_backend_t storage = {.context = &memory,
                                    .capacity = sizeof retained,
                                    .read = ls_memory_storage_read,
                                    .write = ls_memory_storage_write,
                                    .erase = ls_memory_storage_erase};
    ls_transport_backend_t transport = {
        .priority = 1, .available = available, .send = send_data, .max_payload = mtu};
    CHECK(ls_init(&config) == LS_OK);
    ls_storage_register(&storage);
    ls_transport_register(&transport);
    CHECK(ls_boot() == LS_OK);
    ls_event_t encode_event = {.type = LS_EVENT_MESSAGE,
                               .priority = LS_PRIORITY_WARNING,
                               .timestamp_ms = 1u,
                               .domain = "encode",
                               .severity = LS_SEVERITY_WARNING,
                               .message = "invalid",
                               .capture_level = LS_CAPTURE_METADATA};
    size_t invalid_length = 0u;
    uint8_t invalid_out[LS_MAX_EVENT_SIZE];
    CHECK(ls_envelope_encode(NULL, invalid_out, sizeof invalid_out, 1u, &invalid_length) ==
          LS_EINVAL);
    CHECK(ls_envelope_encode(&encode_event, NULL, sizeof invalid_out, 1u, &invalid_length) ==
          LS_EINVAL);
    CHECK(ls_envelope_encode(&encode_event, invalid_out, sizeof invalid_out, 1u, NULL) ==
          LS_EINVAL);
    CHECK(ls_envelope_encode(&encode_event, invalid_out, LS_LEP_HEADER_SIZE, 1u, &invalid_length) ==
          LS_EINVAL);
    ls_capture_message("x", LS_SEVERITY_ERROR);
    CHECK(ls_flush() == LS_OK && captured_length > 28);
    /* ls_flush() emits the current LEP version in the fixed header. */
    CHECK(captured[4] == LS_LEP_CURRENT_VERSION);
    CHECK(captured[4] == LS_LEP_VERSION_2);
    CHECK(ls_envelope_validate(0, 0, 0) == LS_EINVAL);
    CHECK(ls_envelope_validate(captured, 23, 0) == LS_ECORRUPT);
    CHECK(ls_envelope_visit(captured, captured_length, 0, 0) == LS_EINVAL);
    CHECK(ls_envelope_visit(captured, captured_length, stop_visit, 0) == LS_EAGAIN);
    uint8_t changed[LS_MAX_EVENT_SIZE];
    memcpy(changed, captured, captured_length);
    changed[0] ^= 1;
    CHECK(ls_envelope_validate(changed, captured_length, 0) == LS_ECORRUPT);
    memcpy(changed, captured, captured_length);
    changed[4] = 99;
    CHECK(ls_envelope_validate(changed, captured_length, 0) == LS_ECORRUPT);
    memcpy(changed, captured, captured_length);
    changed[16] = 0xff;
    CHECK(ls_envelope_validate(changed, captured_length, 0) == LS_ECORRUPT);
    memcpy(changed, captured, captured_length);
    changed[7] = LS_ENVELOPE_ENCRYPTED;
    CHECK(ls_envelope_validate(changed, captured_length, 0) == LS_ECORRUPT);
    memcpy(changed, captured, captured_length);
    changed[7] = LS_ENVELOPE_AEAD;
    CHECK(ls_envelope_validate(changed, captured_length, 0) == LS_ECORRUPT);
    memcpy(changed, captured, captured_length);
    changed[7] = LS_ENVELOPE_AUTHENTICATED;
    CHECK(ls_envelope_validate(changed, captured_length, 0) == LS_ECORRUPT);
    CHECK(ls_envelope_validate(captured, captured_length + 1u, 0) == LS_ECORRUPT);
    memcpy(changed, captured, captured_length);
    changed[8] ^= 1u;
    CHECK(ls_envelope_validate(changed, captured_length, 0) == LS_ECORRUPT);
    memcpy(changed, captured, captured_length);
    changed[LS_LEP_HEADER_SIZE + 4u] ^= 1u;
    CHECK(ls_envelope_validate(changed, captured_length, 0) == LS_ECORRUPT);

    /* Build bounded malformed plaintext payloads with otherwise valid CRCs. */
    uint8_t malformed[64] = {0};
    memcpy(malformed, captured, LS_LEP_HEADER_SIZE);
    malformed[7] = 0u;
    write_u32(malformed + 16u, 1u);
    malformed[LS_LEP_HEADER_SIZE] = 0x11u;
    write_u32(malformed + 20u, ls_crc32(malformed, 20u));
    write_u32(malformed + LS_LEP_HEADER_SIZE + 1u, ls_crc32(malformed + LS_LEP_HEADER_SIZE, 1u));
    CHECK(ls_envelope_validate(malformed, LS_LEP_HEADER_SIZE + 1u + 4u, 0) == LS_ECORRUPT);
    write_u32(malformed + 16u, 4u);
    malformed[LS_LEP_HEADER_SIZE + 0] = 1u;
    malformed[LS_LEP_HEADER_SIZE + 1] = 0u;
    malformed[LS_LEP_HEADER_SIZE + 2] = 5u;
    malformed[LS_LEP_HEADER_SIZE + 3] = 0u;
    write_u32(malformed + 20u, ls_crc32(malformed, 20u));
    write_u32(malformed + LS_LEP_HEADER_SIZE + 4u, ls_crc32(malformed + LS_LEP_HEADER_SIZE, 4u));
    CHECK(ls_envelope_validate(malformed, LS_LEP_HEADER_SIZE + 4u + 4u, 0) == LS_ECORRUPT);

    CHECK(ls_envelope_decrypt_payload(captured, captured_length, NULL, 0u, NULL) == LS_EINVAL);
    uint8_t invalid_public[LS_MAX_EVENT_SIZE];
    memcpy(invalid_public, captured, captured_length);
    invalid_public[0] ^= 1u;
    uint8_t public_workspace[LS_MAX_EVENT_SIZE];
    ls_envelope_replay_t invalid_replay = {0};
    CHECK(ls_envelope_decrypt_payload(invalid_public, captured_length, public_workspace,
                                      sizeof public_workspace, &invalid_length) == LS_ECORRUPT);
    CHECK(ls_envelope_visit(invalid_public, captured_length, accept_visit, NULL) == LS_ECORRUPT);
    CHECK(ls_envelope_visit_secure(invalid_public, captured_length, public_workspace,
                                   sizeof public_workspace, accept_visit, NULL) == LS_ECORRUPT);
    CHECK(ls_envelope_visit_secure_replay(invalid_public, captured_length, &invalid_replay,
                                          public_workspace, sizeof public_workspace, accept_visit,
                                          NULL) == LS_ECORRUPT);
    size_t plain_length = 0u;
    CHECK(ls_envelope_decrypt_payload(captured, captured_length, NULL, 0u, &plain_length) ==
          LS_EAUTH);
    CHECK(ls_envelope_verify_auth(captured, captured_length) == LS_EAUTH);

    uint8_t key[LS_SECURITY_KEY_SIZE] = {0};
    CHECK(ls_security_set_key(key, sizeof key) == LS_OK);
    unsigned visits = 0u;
    CHECK(ls_envelope_visit_secure(captured, captured_length, NULL, 0u, accept_visit, &visits) ==
          LS_EAUTH);
    ls_envelope_replay_t plaintext_replay = {0};
    CHECK(ls_envelope_visit_secure_replay(captured, captured_length, &plaintext_replay, NULL, 0u,
                                          accept_visit, &visits) == LS_EAUTH);
    ls_security_policy_t permissive = {.algorithm = LS_SECURITY_XCHACHA20_POLY1305,
                                       .key_id = 1u,
                                       .reject_plaintext = false,
                                       .allow_legacy_hmac = false};
    CHECK(ls_security_set_policy(&permissive) == LS_OK);
    CHECK(ls_envelope_visit_secure(captured, captured_length, NULL, 0u, accept_visit, &visits) ==
          LS_OK);
    CHECK(visits > 0u);
    ls_security_policy_t hmac = {.algorithm = LS_SECURITY_HMAC_SHA256,
                                 .key_id = 1u,
                                 .reject_plaintext = true,
                                 .allow_legacy_hmac = true};
    CHECK(ls_security_set_policy(&hmac) == LS_OK);
    captured_length = 0u;
    ls_capture_message("hmac", LS_SEVERITY_ERROR);
    CHECK(ls_flush() == LS_OK && captured_length > LS_HMAC_SHA256_SIZE);
    CHECK(ls_envelope_verify_auth(captured, captured_length) == LS_OK);
    visits = 0u;
    CHECK(ls_envelope_visit_secure(captured, captured_length, NULL, 0u, accept_visit, &visits) ==
          LS_OK);
    ls_envelope_replay_t hmac_replay = {0};
    CHECK(ls_envelope_visit_secure_replay(captured, captured_length, &hmac_replay, NULL, 0u,
                                          accept_visit, &visits) == LS_OK);
    CHECK(ls_envelope_visit_secure_replay(captured, captured_length, &hmac_replay, NULL, 0u,
                                          accept_visit, &visits) == LS_EAUTH);
    memcpy(changed, captured, captured_length);
    changed[captured_length - 1u] ^= 1u;
    CHECK(ls_envelope_visit_secure(changed, captured_length, NULL, 0u, accept_visit, &visits) ==
          LS_EAUTH);

    /* v2 + COMPRESSED flag + unknown TLV: unknown type skipped by length,
     * no allocation, known TLVs still parsed. */
    uint8_t compressed[64];
    memset(compressed, 0, sizeof compressed);
    write_u32(compressed, LS_MAGIC);
    compressed[4] = (uint8_t)LS_LEP_VERSION_2;
    compressed[5] = (uint8_t)LS_EVENT_ERROR;
    compressed[6] = 0u;
    compressed[7] = (uint8_t)LS_ENVELOPE_COMPRESSED;
    write_u32(compressed + 8u, 7u);
    write_u32(compressed + 12u, 9u);
    /* payload: unknown TLV type 0xF00D len=4 + 4 bytes, then known type1 len2 aa bb */
    uint8_t *payload = compressed + LS_LEP_HEADER_SIZE;
    payload[0] = 0x0du;
    payload[1] = 0xf0u;
    payload[2] = 4u;
    payload[3] = 0u;
    payload[4] = 0xdeu;
    payload[5] = 0xadu;
    payload[6] = 0xbeu;
    payload[7] = 0xefu;
    payload[8] = 1u;
    payload[9] = 0u;
    payload[10] = 2u;
    payload[11] = 0u;
    payload[12] = 0xaau;
    payload[13] = 0xbbu;
    const uint16_t payload_length = 14u;
    write_u32(compressed + 16u, payload_length);
    write_u32(compressed + 20u, ls_crc32(compressed, 20u));
    write_u32(compressed + LS_LEP_HEADER_SIZE + payload_length,
              ls_crc32(compressed + LS_LEP_HEADER_SIZE, payload_length));
    size_t compressed_total = LS_LEP_HEADER_SIZE + payload_length + 4u;
    ls_envelope_info_t compressed_info;
    CHECK(ls_envelope_validate(compressed, compressed_total, &compressed_info) == LS_OK);
    CHECK(compressed_info.version == LS_LEP_VERSION_2);
    CHECK((compressed_info.flags & LS_ENVELOPE_COMPRESSED) != 0u);
    tlv_probe_t probe = {0};
    CHECK(ls_envelope_visit(compressed, compressed_total, probe_visit, &probe) == LS_OK);
    CHECK(probe.type1_seen == 1u && probe.first[0] == 0xaau && probe.first[1] == 0xbbu);

    /* v1-sealed must not verify as v2 and vice-versa (version-bound HKDF). */
    static const uint8_t seal_key[LS_SECURITY_KEY_SIZE] = {0};
    ls_security_policy_t aead_policy = {.algorithm = LS_SECURITY_XCHACHA20_POLY1305,
                                        .key_id = 1u,
                                        .reject_plaintext = true,
                                        .allow_legacy_hmac = false};
    CHECK(ls_security_set_policy(&aead_policy) == LS_OK);
    CHECK(ls_security_set_key(seal_key, sizeof seal_key) == LS_OK);
    uint8_t sealed_v1[SEALED_MIN_SIZE];
    uint8_t sealed_v2[SEALED_MIN_SIZE];
    CHECK(seal_minimal(LS_LEP_VERSION_1, seal_key, 1u, sealed_v1) == SEALED_MIN_SIZE);
    CHECK(seal_minimal(LS_LEP_VERSION_2, seal_key, 1u, sealed_v2) == SEALED_MIN_SIZE);
    /* each verifies under its own version ... */
    CHECK(ls_envelope_verify_auth(sealed_v1, sizeof sealed_v1) == LS_OK);
    CHECK(ls_envelope_verify_auth(sealed_v2, sizeof sealed_v2) == LS_OK);
    /* ... but not re-labelled as the other version (header CRC recalculated). */
    uint8_t relabelled[SEALED_MIN_SIZE];
    memcpy(relabelled, sealed_v1, sizeof relabelled);
    relabelled[4] = (uint8_t)LS_LEP_VERSION_2;
    write_u32(relabelled + 20u, ls_crc32(relabelled, 20u));
    CHECK(ls_envelope_verify_auth(relabelled, sizeof relabelled) != LS_OK);
    memcpy(relabelled, sealed_v2, sizeof relabelled);
    relabelled[4] = (uint8_t)LS_LEP_VERSION_1;
    write_u32(relabelled + 20u, ls_crc32(relabelled, 20u));
    CHECK(ls_envelope_verify_auth(relabelled, sizeof relabelled) != LS_OK);
    /* version-bound keys differ: v1 seal != v2 seal of the same empty payload */
    CHECK(memcmp(sealed_v1, sealed_v2, sizeof sealed_v1) != 0);
    /* cross-version sealed ciphertext/tag is never accepted verbatim */
    CHECK(ls_envelope_verify_auth(sealed_v1, sizeof sealed_v1) == LS_OK);
    CHECK(ls_envelope_verify_auth(sealed_v2, sizeof sealed_v2) == LS_OK);

    ls_security_clear_key();
    return 0;
}
