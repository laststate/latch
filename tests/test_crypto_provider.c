// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tests/test_crypto_provider.c
//
// Provider dispatch tests. Switches between software and secure-
// element backends at runtime.
//
// Heap-free, bounded, deterministic.

#include <stdio.h>
#include <string.h>

#include "laststate/latch.h"
#include "../src/core/internal.h"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "crypto provider failed: %s:%d\n", #condition, __LINE__);              \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

typedef struct {
    unsigned hkdf_calls;
    unsigned encrypt_calls;
    unsigned decrypt_calls;
    ls_result_t hkdf_result;
    ls_result_t encrypt_result;
    ls_result_t decrypt_result;
    unsigned verify_only_fail;
    unsigned accept_tampered_aad;
    unsigned accept_tampered_ciphertext;
} provider_state_t;

static uint8_t storage_bytes[50000];
static uint8_t delivered[LS_MAX_EVENT_SIZE];
static size_t delivered_length;
static uint8_t random_counter;

static ls_result_t random_bytes(void *context, uint8_t *output, size_t length) {
    (void)context;
    while (length--) {
        *output++ = ++random_counter;
    }
    return LS_OK;
}

static ls_result_t provider_hkdf(void *context, const uint8_t *salt, size_t salt_length,
                                 const uint8_t *ikm, size_t ikm_length, const uint8_t *info,
                                 size_t info_length, uint8_t *output, size_t output_length) {
    provider_state_t *state = context;
    state->hkdf_calls++;
    if (state->hkdf_result != LS_OK) {
        return state->hkdf_result;
    }
    return ls_hkdf_sha256(salt, salt_length, ikm, ikm_length, info, info_length, output,
                          output_length);
}

static ls_result_t provider_encrypt(void *context, const uint8_t key[32], const uint8_t nonce[24],
                                    const uint8_t *aad, size_t aad_length, const uint8_t *plaintext,
                                    uint8_t *ciphertext, size_t length, uint8_t tag[16]) {
    provider_state_t *state = context;
    state->encrypt_calls++;
    if (state->encrypt_result != LS_OK) {
        return state->encrypt_result;
    }
    return ls_xchacha20_poly1305_encrypt(key, nonce, aad, aad_length, plaintext, ciphertext, length,
                                         tag);
}

static ls_result_t provider_decrypt(void *context, const uint8_t key[32], const uint8_t nonce[24],
                                    const uint8_t *aad, size_t aad_length,
                                    const uint8_t *ciphertext, uint8_t *plaintext, size_t length,
                                    const uint8_t tag[16]) {
    provider_state_t *state = context;
    state->decrypt_calls++;
    if (state->verify_only_fail && plaintext == NULL && state->decrypt_calls == 2u)
        return LS_EIO;
    if (state->accept_tampered_aad && plaintext == NULL && state->decrypt_calls == 3u)
        return LS_OK;
    if (state->accept_tampered_ciphertext && plaintext == NULL && state->decrypt_calls == 4u)
        return LS_OK;
    if (state->decrypt_result != LS_OK) {
        return state->decrypt_result;
    }
    return ls_xchacha20_poly1305_decrypt(key, nonce, aad, aad_length, ciphertext, plaintext, length,
                                         tag);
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
    if (length > sizeof delivered) {
        return LS_ENOSPACE;
    }
    memcpy(delivered, data, length);
    delivered_length = length;
    return LS_OK;
}

static uint32_t header_event_id(const uint8_t *envelope) {
    return (uint32_t)envelope[12] | ((uint32_t)envelope[13] << 8) | ((uint32_t)envelope[14] << 16) |
           ((uint32_t)envelope[15] << 24);
}

int main(void) {
    static const ls_identity_t identity = {
        .project_id = "provider",
        .device_id = "host",
        .firmware_build_id = "provider1",
    };
    ls_config_t config = {.identity = &identity};
    memset(storage_bytes, 0xff, sizeof storage_bytes);
    ls_memory_storage_t memory = {storage_bytes, sizeof storage_bytes};
    ls_storage_backend_t storage = {
        .name = "ram",
        .context = &memory,
        .capacity = sizeof storage_bytes,
        .read = ls_memory_storage_read,
        .write = ls_memory_storage_write,
        .erase = ls_memory_storage_erase,
    };
    ls_transport_backend_t transport = {
        .name = "sink",
        .priority = 1u,
        .available = available,
        .send = send_data,
        .max_payload = mtu,
    };
    provider_state_t state = {0};
    ls_crypto_provider_t provider = {
        .name = "test-provider",
        .version = "1.0-test",
        .audit_reference = "test fixture only",
        .assurance = LS_CRYPTO_ASSURANCE_EXTERNAL_AUDITED,
        .context = &state,
        .hkdf_sha256 = provider_hkdf,
        .xchacha20_poly1305_encrypt = provider_encrypt,
        .xchacha20_poly1305_decrypt = provider_decrypt,
    };
    uint8_t key[LS_SECURITY_KEY_SIZE];
    memset(key, 0x42, sizeof key);

    CHECK(ls_init(&config) == LS_OK);
    ls_storage_register(&storage);
    ls_transport_register(&transport);
    CHECK(ls_boot() == LS_OK);
    CHECK(strcmp(ls_security_crypto_provider_name(), "builtin-unqualified") == 0);
    CHECK(ls_security_set_crypto_provider(NULL) == LS_EINVAL);
    ls_crypto_provider_t incomplete = provider;
    incomplete.hkdf_sha256 = NULL;
    CHECK(ls_security_set_crypto_provider(&incomplete) == LS_EINVAL);

    provider_state_t kat_state = {0};
    ls_crypto_provider_t kat_provider = provider;
    kat_provider.context = &kat_state;
    kat_state.verify_only_fail = 1u;
    CHECK(ls_security_set_crypto_provider(&kat_provider) == LS_EAUTH);
    kat_state.verify_only_fail = 0u;
    kat_state.decrypt_calls = 0u;
    kat_state.accept_tampered_aad = 1u;
    CHECK(ls_security_set_crypto_provider(&kat_provider) == LS_EAUTH);
    kat_state.accept_tampered_aad = 0u;
    kat_state.decrypt_calls = 0u;
    kat_state.accept_tampered_ciphertext = 1u;
    CHECK(ls_security_set_crypto_provider(&kat_provider) == LS_EAUTH);
    kat_state.accept_tampered_ciphertext = 0u;

    CHECK(ls_security_set_crypto_provider(&provider) == LS_OK);
    CHECK(strcmp(ls_security_crypto_provider_name(), "test-provider") == 0);
    CHECK(ls_security_crypto_provider_assurance() == LS_CRYPTO_ASSURANCE_EXTERNAL_AUDITED);
    CHECK(strcmp(ls_security_crypto_provider_audit_reference(), "test fixture only") == 0);
    CHECK(ls_security_crypto_provider_ready());
    state.hkdf_calls = state.encrypt_calls = state.decrypt_calls = 0u;
    CHECK(ls_security_set_key(key, sizeof key) == LS_OK);
    ls_security_set_random_provider(random_bytes, NULL);

    delivered_length = 0u;
    ls_capture_message("provider path", LS_SEVERITY_ERROR);
    CHECK(ls_flush() == LS_OK);
    CHECK(delivered_length > LS_LEP_HEADER_SIZE);
    CHECK(state.hkdf_calls >= 1u);
    CHECK(state.encrypt_calls == 1u);

    uint8_t plaintext[LS_MAX_EVENT_SIZE];
    size_t plaintext_length = 0u;
    CHECK(ls_envelope_decrypt_payload(delivered, delivered_length, plaintext, sizeof plaintext,
                                      &plaintext_length) == LS_OK);
    CHECK(plaintext_length > 0u);
    CHECK(state.decrypt_calls == 1u);

    state.decrypt_result = LS_EIO;
    CHECK(ls_envelope_decrypt_payload(delivered, delivered_length, plaintext, sizeof plaintext,
                                      &plaintext_length) == LS_EIO);
    CHECK(state.decrypt_calls == 2u);

    ls_security_clear_crypto_provider();
    CHECK(strcmp(ls_security_crypto_provider_name(), "builtin-unqualified") == 0);
    state.decrypt_result = LS_OK;
    CHECK(ls_envelope_decrypt_payload(delivered, delivered_length, plaintext, sizeof plaintext,
                                      &plaintext_length) == LS_OK);

    /* event_id must not be a plaintext-CRC oracle: changing the key changes it. */
    uint8_t key_a[LS_SECURITY_KEY_SIZE], key_b[LS_SECURITY_KEY_SIZE];
    uint8_t envelope_a[256], envelope_b[256];
    size_t length_a = 0u, length_b = 0u;
    ls_event_t event = {.type = LS_EVENT_ERROR,
                        .priority = LS_PRIORITY_ERROR,
                        .message = "event-id-oracle",
                        .severity = LS_SEVERITY_ERROR};
    memset(key_a, 0x11, sizeof key_a);
    memset(key_b, 0x22, sizeof key_b);
    ls_event_t event_other = {.type = LS_EVENT_ERROR,
                              .priority = LS_PRIORITY_ERROR,
                              .message = "event-id-oracle-other",
                              .severity = LS_SEVERITY_ERROR};
    /* A keyless observer may use a cleartext envelope as the CRC oracle. */
    ls_security_clear_key();
    CHECK(ls_envelope_encode(&event, envelope_b, sizeof envelope_b, 7u, &length_b) == LS_OK);
    uint32_t oracle_id = header_event_id(envelope_b);
    CHECK(ls_security_set_key(key_a, sizeof key_a) == LS_OK);
    CHECK(ls_envelope_encode(&event, envelope_a, sizeof envelope_a, 7u, &length_a) == LS_OK);
    CHECK(header_event_id(envelope_a) != oracle_id);
    /* Same key and sequence but different payload must still differ. */
    CHECK(ls_envelope_encode(&event_other, envelope_b, sizeof envelope_b, 7u, &length_b) == LS_OK);
    CHECK(header_event_id(envelope_a) != header_event_id(envelope_b));
    /* Different key with the same payload and sequence must differ too. */
    CHECK(ls_security_set_key(key_b, sizeof key_b) == LS_OK);
    CHECK(ls_envelope_encode(&event, envelope_b, sizeof envelope_b, 7u, &length_b) == LS_OK);
    CHECK(header_event_id(envelope_a) != header_event_id(envelope_b));
    return 0;
}
