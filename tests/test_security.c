// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tests/test_security.c
//
// Latch runtime source. Part of the heap-free, deterministic,
// embedded failure-capture runtime that ships fault state over LEP
// to the Relay.
//
// Heap-free, bounded, deterministic.

#include <stdio.h>
#include <string.h>

#include "laststate/latch.h"
#include "../src/core/internal.h"
#include "../src/security/crypto_internal.h"

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "security check failed: %s:%d\\n", #expression, __LINE__);             \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

static uint8_t retained[50000];
static uint8_t sent[LS_MAX_EVENT_SIZE];
static size_t sent_length;

static int equal_hex(const uint8_t *data, const char *hex, size_t length) {
    static const char digits[] = "0123456789abcdef";
    for (size_t index = 0; index < length; ++index) {
        if (digits[data[index] >> 4u] != hex[index * 2u] ||
            digits[data[index] & 15u] != hex[index * 2u + 1u]) {
            return 0;
        }
    }
    return 1;
}

static bool available(void *context) {
    (void)context;
    return true;
}

static size_t mtu(void *context) {
    (void)context;
    return LS_MAX_EVENT_SIZE;
}

static ls_result_t send_data(void *context, const uint8_t *data, size_t length) {
    (void)context;
    if (length > sizeof(sent)) {
        return LS_ENOSPACE;
    }
    memcpy(sent, data, length);
    sent_length = length;
    return LS_OK;
}

static ls_result_t random_bytes(void *context, uint8_t *output, size_t length) {
    uint32_t *state = (uint32_t *)context;
    for (size_t index = 0; index < length; ++index) {
        *state = *state * 1664525u + 1013904223u;
        output[index] = (uint8_t)(*state >> 24u);
    }
    return LS_OK;
}

static ls_result_t failing_entropy(void *context, uint8_t *output, size_t length) {
    (void)context;
    if (output && length)
        memset(output, 0xa5, length);
    return LS_EIO;
}

static ls_result_t period2_bytes(void *context, uint8_t *output, size_t length) {
    unsigned int *tick = (unsigned int *)context;
    const uint8_t fill = ((*tick)++ & 1u) != 0u ? 0xB0u : 0xA0u;
    for (size_t index = 0; index < length; ++index) {
        output[index] = (uint8_t)(fill + index);
    }
    return LS_OK;
}

static uint8_t *nonce_output;
static unsigned critical_count;
static bool inject_nonce;

static void inject_nonce_on_second_critical(void *context) {
    (void)context;
    if (!inject_nonce || !nonce_output)
        return;
    ++critical_count;
    if (critical_count != 2u)
        return;
    ls_runtime.envelope_nonce_count = 1u;
    ls_runtime.envelope_nonce_next = 1u;
    ls_memcpy(ls_runtime.envelope_nonce_history[0], nonce_output + LS_LEP_HEADER_SIZE,
              LS_XCHACHA20_NONCE_SIZE);
}

static ls_result_t count_tlv(void *context, uint16_t type, const uint8_t *value, uint16_t length) {
    (void)type;
    (void)value;
    (void)length;
    ++*(unsigned *)context;
    return LS_OK;
}

static int capture_envelope(const char *message, uint8_t *output, size_t *output_length) {
    ls_capture_message(message, LS_SEVERITY_ERROR);
    if (ls_flush() != LS_OK || sent_length == 0u || sent_length > LS_MAX_EVENT_SIZE) {
        return 0;
    }
    memcpy(output, sent, sent_length);
    *output_length = sent_length;
    return 1;
}

int main(void) {
    uint8_t key[20];
    uint8_t digest[32];
    memset(key, 0x0b, sizeof(key));
    ls_hmac_sha256(key, sizeof(key), (const uint8_t *)"Hi There", 8u, digest);
    CHECK(equal_hex(
        digest,
        "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", /* KAT known-answer
                                                                               vector */
        sizeof(digest)));

    uint8_t chacha_key[32];
    uint8_t nonce[12] = {0, 0, 0, 9, 0, 0, 0, 0x4a, 0, 0, 0, 0};
    uint8_t stream[64];
    for (unsigned index = 0; index < sizeof(chacha_key); ++index) {
        chacha_key[index] = (uint8_t)index;
    }
    ls_chacha20_xor(chacha_key, nonce, 1u, NULL, stream, sizeof(stream));
    CHECK(equal_hex(
        stream,
        "10f1e7e4d13b5915500fdd1fa32071c4c7d1f4c733c068030422aa9ac3d46c4" /* KAT known-answer vector
                                                                           */
        "ed2826446079faa0914c2d705d98b02a2b5129cd1de164eb9cbd083e8a2503c4e", /* KAT known-answer
                                                                                vector */
        sizeof(stream)));
    CHECK(ls_replay_accept(10u));
    CHECK(!ls_replay_accept(10u));
    CHECK(ls_replay_accept(9u));
    CHECK(!ls_replay_accept(9u));
    CHECK(ls_replay_accept(100u));
    CHECK(!ls_replay_accept(1u));

    ls_identity_t identity = {
        .project_id = "security",
        .device_id = "one",
        .firmware_build_id = "security01",
    };
    ls_config_t config = {.identity = &identity};
    config.enter_critical = inject_nonce_on_second_critical;
    ls_memory_storage_t memory = {retained, sizeof(retained)};
    ls_storage_backend_t storage = {
        .name = "memory",
        .context = &memory,
        .capacity = sizeof(retained),
        .read = ls_memory_storage_read,
        .write = ls_memory_storage_write,
        .erase = ls_memory_storage_erase,
    };
    ls_transport_backend_t transport = {
        .name = "sink",
        .priority = 1,
        .available = available,
        .send = send_data,
        .max_payload = mtu,
    };
    CHECK(ls_init(&config) == LS_OK);
    ls_storage_register(&storage);
    ls_transport_register(&transport);
    CHECK(ls_boot() == LS_OK);

    uint32_t random_state = 1u;
    ls_security_set_random_provider(random_bytes, &random_state);
    CHECK(ls_security_set_entropy_provider(NULL) == LS_EINVAL);
    CHECK(ls_security_set_key(chacha_key, sizeof(chacha_key)) == LS_OK);

    /* Nonce history regression: a period-2 RNG repeats nonce A on the third
     * encode. A single "last nonce" guard would let it through. */
    unsigned int period_tick = 0u;
    ls_security_set_random_provider(period2_bytes, &period_tick);
    uint8_t period_envelope[LS_MAX_EVENT_SIZE];
    size_t period_length = 0u;
    ls_event_t period_event = {0};
    period_event.type = LS_EVENT_ERROR;
    period_event.priority = LS_PRIORITY_ERROR;
    period_event.timestamp_ms = 1u;
    period_event.domain = "test";
    period_event.code = 7;
    period_event.severity = LS_SEVERITY_ERROR;
    period_event.message = "nonce-history";
    period_event.capture_level = LS_CAPTURE_METADATA;
    CHECK(ls_envelope_encode(&period_event, period_envelope, sizeof period_envelope, 1u,
                             &period_length) == LS_OK);
    CHECK(ls_envelope_encode(&period_event, period_envelope, sizeof period_envelope, 2u,
                             &period_length) == LS_OK);
    CHECK(ls_envelope_encode(&period_event, period_envelope, sizeof period_envelope, 3u,
                             &period_length) == LS_EAUTH);
    ls_security_set_random_provider(random_bytes, &random_state);

    ls_crypto_entropy_provider_t failing_entropy_provider = {
        .name = "failing-test-entropy",
        .version = "1",
        .audit_reference = "test fixture only",
        .assurance = LS_CRYPTO_ASSURANCE_EXTERNAL_AUDITED,
        .random = failing_entropy,
    };
    uint8_t random_output[4] = {0xa5u, 0xa5u, 0xa5u, 0xa5u};
    ls_crypto_entropy_provider_t invalid_entropy = failing_entropy_provider;
    invalid_entropy.name = NULL;
    CHECK(ls_security_set_entropy_provider(&invalid_entropy) == LS_EINVAL);
    invalid_entropy = failing_entropy_provider;
    invalid_entropy.name = "";
    CHECK(ls_security_set_entropy_provider(&invalid_entropy) == LS_EINVAL);
    invalid_entropy = failing_entropy_provider;
    invalid_entropy.version = NULL;
    CHECK(ls_security_set_entropy_provider(&invalid_entropy) == LS_EINVAL);
    invalid_entropy = failing_entropy_provider;
    invalid_entropy.version = "";
    CHECK(ls_security_set_entropy_provider(&invalid_entropy) == LS_EINVAL);
    invalid_entropy = failing_entropy_provider;
    invalid_entropy.audit_reference = NULL;
    CHECK(ls_security_set_entropy_provider(&invalid_entropy) == LS_EINVAL);
    invalid_entropy = failing_entropy_provider;
    invalid_entropy.audit_reference = "";
    CHECK(ls_security_set_entropy_provider(&invalid_entropy) == LS_EINVAL);
    invalid_entropy = failing_entropy_provider;
    invalid_entropy.random = NULL;
    CHECK(ls_security_set_entropy_provider(&invalid_entropy) == LS_EINVAL);
    CHECK(ls_security_set_entropy_provider(&failing_entropy_provider) == LS_OK);
    CHECK(ls_security_entropy_provider_ready());
    CHECK(ls_security_random(random_output, sizeof random_output) == LS_EIO);
    CHECK(random_output[0] == 0u && random_output[1] == 0u && random_output[2] == 0u &&
          random_output[3] == 0u);
    ls_security_clear_entropy_provider();

    /* A nonce recorded between the initial check and critical commit must be rejected. */
    ls_security_set_random_provider(random_bytes, &random_state);
    ls_runtime.envelope_nonce_count = 0u;
    ls_runtime.envelope_nonce_next = 0u;
    memset(ls_runtime.envelope_nonce_history, 0, sizeof ls_runtime.envelope_nonce_history);
    uint8_t race_envelope[LS_MAX_EVENT_SIZE];
    size_t race_length = 0u;
    nonce_output = race_envelope;
    inject_nonce = true;
    critical_count = 0u;
    CHECK(ls_envelope_encode(&period_event, race_envelope, sizeof race_envelope, 4u,
                             &race_length) == LS_EAUTH);
    inject_nonce = false;
    nonce_output = NULL;
    CHECK(race_length == 0u);

    uint8_t envelope[LS_MAX_EVENT_SIZE];
    size_t envelope_length = 0u;
    CHECK(capture_envelope("authenticated", envelope, &envelope_length));
    CHECK(envelope_length > LS_AEAD_TAG_SIZE);
    CHECK(ls_envelope_verify_auth(envelope, envelope_length) == LS_OK);

    uint8_t plaintext[LS_MAX_EVENT_SIZE];
    size_t plaintext_length = 0u;
    CHECK(ls_envelope_decrypt_payload(envelope, envelope_length, plaintext, sizeof(plaintext),
                                      &plaintext_length) == LS_OK);
    CHECK(plaintext_length > 0u);
    size_t rejected_length = 123u;
    CHECK(ls_envelope_decrypt_payload(envelope, envelope_length, plaintext, 1u, &rejected_length) ==
          LS_ENOSPACE);
    CHECK(ls_envelope_decrypt_payload(envelope, envelope_length, NULL, 1u, &rejected_length) ==
          LS_EINVAL);
    uint8_t wrong_key_id[LS_MAX_EVENT_SIZE];
    memcpy(wrong_key_id, envelope, envelope_length);
    wrong_key_id[LS_LEP_HEADER_SIZE + LS_XCHACHA20_NONCE_SIZE] ^= 1u;
    uint32_t encrypted_payload_length =
        (uint32_t)wrong_key_id[16] | ((uint32_t)wrong_key_id[17] << 8) |
        ((uint32_t)wrong_key_id[18] << 16) | ((uint32_t)wrong_key_id[19] << 24);
    size_t encrypted_crc_offset =
        LS_LEP_HEADER_SIZE + LS_ENVELOPE_SECURITY_METADATA_SIZE + encrypted_payload_length;
    uint32_t metadata_crc = ls_crc32(wrong_key_id + LS_LEP_HEADER_SIZE,
                                     LS_ENVELOPE_SECURITY_METADATA_SIZE + encrypted_payload_length);
    wrong_key_id[encrypted_crc_offset] = (uint8_t)metadata_crc;
    wrong_key_id[encrypted_crc_offset + 1u] = (uint8_t)(metadata_crc >> 8);
    wrong_key_id[encrypted_crc_offset + 2u] = (uint8_t)(metadata_crc >> 16);
    wrong_key_id[encrypted_crc_offset + 3u] = (uint8_t)(metadata_crc >> 24);
    CHECK(ls_envelope_decrypt_payload(wrong_key_id, envelope_length, plaintext, sizeof(plaintext),
                                      &rejected_length) == LS_EAUTH);
    CHECK(ls_envelope_visit(envelope, envelope_length, count_tlv, NULL) == LS_EAUTH);
    unsigned tlvs = 0u;
    memset(plaintext, 0xa5, sizeof(plaintext));
    CHECK(ls_envelope_visit_secure(envelope, envelope_length, plaintext, sizeof(plaintext),
                                   count_tlv, &tlvs) == LS_OK);
    CHECK(tlvs > 0u);
    CHECK(ls_envelope_visit_secure(envelope, envelope_length, plaintext, 1u, count_tlv, &tlvs) ==
          LS_ENOSPACE);

    /* Regression: verify-only callers pass NULL. A visiting API must reject
     * that instead of dereferencing it after the AEAD tag verifies. */
    ls_envelope_replay_t null_workspace_window;
    ls_envelope_replay_reset(&null_workspace_window);
    CHECK(ls_envelope_visit_secure(envelope, envelope_length, NULL, 0u, count_tlv, &tlvs) ==
          LS_EINVAL);
    const ls_envelope_replay_t before_rejection = null_workspace_window;
    CHECK(ls_envelope_visit_secure_replay(envelope, envelope_length, &null_workspace_window, NULL,
                                          0u, count_tlv, &tlvs) == LS_EINVAL);
    /* Compare fields, not bytes: the struct has unspecified padding. */
    CHECK(null_workspace_window.highest_sequence == before_rejection.highest_sequence &&
          null_workspace_window.seen_sequences == before_rejection.seen_sequences &&
          null_workspace_window.initialized == before_rejection.initialized);
    for (size_t index = 0; index < plaintext_length; ++index) {
        CHECK(plaintext[index] == 0u);
    }

    ls_envelope_replay_t tamper_window;
    ls_envelope_replay_reset(&tamper_window);
    uint8_t tampered[LS_MAX_EVENT_SIZE];
    memcpy(tampered, envelope, envelope_length);
    tampered[envelope_length - 1u] ^= 1u;
    tlvs = 0u;
    CHECK(ls_envelope_visit_secure_replay(tampered, envelope_length, &tamper_window, plaintext,
                                          sizeof(plaintext), count_tlv, &tlvs) == LS_EAUTH);
    CHECK(tlvs == 0u);
    CHECK(ls_envelope_visit_secure_replay(envelope, envelope_length, &tamper_window, plaintext,
                                          sizeof(plaintext), count_tlv, &tlvs) == LS_OK);
    CHECK(tlvs > 0u);
    CHECK(ls_envelope_visit_secure_replay(envelope, envelope_length, &tamper_window, plaintext,
                                          sizeof(plaintext), count_tlv, &tlvs) == LS_EAUTH);

    uint8_t older[LS_MAX_EVENT_SIZE];
    uint8_t newer[LS_MAX_EVENT_SIZE];
    size_t older_length = 0u;
    size_t newer_length = 0u;
    ls_envelope_info_t older_info;
    ls_envelope_info_t newer_info;
    CHECK(capture_envelope("replay-older", older, &older_length));
    CHECK(capture_envelope("replay-newer", newer, &newer_length));
    CHECK(ls_envelope_validate(older, older_length, &older_info) == LS_OK);
    CHECK(ls_envelope_validate(newer, newer_length, &newer_info) == LS_OK);
    CHECK(newer_info.sequence == older_info.sequence + 1u);

    ls_envelope_replay_t out_of_order_window = {0};
    tlvs = 0u;
    CHECK(ls_envelope_visit_secure_replay(newer, newer_length, &out_of_order_window, plaintext,
                                          sizeof(plaintext), count_tlv, &tlvs) == LS_OK);
    CHECK(ls_envelope_visit_secure_replay(older, older_length, &out_of_order_window, plaintext,
                                          sizeof(plaintext), count_tlv, &tlvs) == LS_OK);
    CHECK(ls_envelope_visit_secure_replay(older, older_length, &out_of_order_window, plaintext,
                                          sizeof(plaintext), count_tlv, &tlvs) == LS_EAUTH);

    uint8_t expired[LS_MAX_EVENT_SIZE];
    uint8_t advancing[LS_MAX_EVENT_SIZE];
    size_t expired_length = 0u;
    size_t advancing_length = 0u;
    ls_envelope_info_t expired_info;
    ls_envelope_info_t advancing_info;
    CHECK(capture_envelope("replay-expired", expired, &expired_length));
    CHECK(ls_envelope_validate(expired, expired_length, &expired_info) == LS_OK);

    ls_envelope_replay_t expiry_window = {0};
    for (unsigned index = 0; index < LS_ENVELOPE_REPLAY_WINDOW_SIZE + 1u; ++index) {
        char message[32];
        int written = snprintf(message, sizeof(message), "replay-advance-%u", index);
        CHECK(written > 0 && (size_t)written < sizeof(message));
        CHECK(capture_envelope(message, advancing, &advancing_length));
        CHECK(ls_envelope_visit_secure_replay(advancing, advancing_length, &expiry_window,
                                              plaintext, sizeof(plaintext), count_tlv,
                                              &tlvs) == LS_OK);
    }
    CHECK(ls_envelope_validate(advancing, advancing_length, &advancing_info) == LS_OK);
    CHECK((uint32_t)(advancing_info.sequence - expired_info.sequence) >
          LS_ENVELOPE_REPLAY_WINDOW_SIZE);
    CHECK(ls_envelope_visit_secure_replay(expired, expired_length, &expiry_window, plaintext,
                                          sizeof(plaintext), count_tlv, &tlvs) == LS_EAUTH);

    ls_security_policy_t hmac_policy = {
        .algorithm = LS_SECURITY_HMAC_SHA256,
        .key_id = 1u,
        .reject_plaintext = true,
        .allow_legacy_hmac = true,
    };
    CHECK(ls_security_set_policy(&hmac_policy) == LS_OK);
    uint8_t hmac_envelope[LS_MAX_EVENT_SIZE];
    size_t hmac_length = 0u;
    CHECK(capture_envelope("hmac-replay", hmac_envelope, &hmac_length));
    ls_envelope_replay_t hmac_window = {0};
    tlvs = 0u;
    CHECK(ls_envelope_visit_secure_replay(hmac_envelope, hmac_length, &hmac_window, NULL, 0u,
                                          count_tlv, &tlvs) == LS_OK);
    CHECK(tlvs > 0u);
    CHECK(ls_envelope_visit_secure_replay(hmac_envelope, hmac_length, &hmac_window, NULL, 0u,
                                          count_tlv, &tlvs) == LS_EAUTH);

    memcpy(tampered, hmac_envelope, hmac_length);
    tampered[hmac_length - 1u] ^= 1u;
    ls_envelope_replay_t hmac_tamper_window = {0};
    CHECK(ls_envelope_visit_secure_replay(tampered, hmac_length, &hmac_tamper_window, NULL, 0u,
                                          count_tlv, &tlvs) == LS_EAUTH);
    CHECK(ls_envelope_visit_secure_replay(hmac_envelope, hmac_length, &hmac_tamper_window, NULL, 0u,
                                          count_tlv, &tlvs) == LS_OK);

    CHECK(ls_envelope_visit_secure_replay(envelope, envelope_length, NULL, plaintext,
                                          sizeof(plaintext), count_tlv, &tlvs) == LS_EINVAL);
    /* HMAC pads/scratch are zeroized; scratch is caller-visible for white-box check. */
    uint8_t scratch[128], hmac_tag[32];
    memset(scratch, 0xA5, sizeof scratch);
    const uint8_t hmac_key[4] = {1u, 2u, 3u, 4u};
    ls_hmac_sha256_with_scratch(hmac_key, sizeof hmac_key, (const uint8_t *)"x", 1u, hmac_tag,
                                scratch);
    for (size_t i = 0u; i < sizeof scratch; ++i)
        CHECK(scratch[i] == 0u);
    ls_security_clear_key();
    CHECK(!ls_security_enabled());
    return 0;
}
