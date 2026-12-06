// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tests/test_crypto_commercial.c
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
ls_result_t ls_crypto_xchacha20_poly1305_encrypt(const uint8_t key[32], const uint8_t nonce[24],
                                                 const uint8_t *aad, size_t aad_length,
                                                 const uint8_t *plaintext, uint8_t *ciphertext,
                                                 size_t length, uint8_t tag[16]);
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "commercial crypto failed: %s:%d\n", #x, __LINE__);                    \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
static ls_result_t hk(void *c, const uint8_t *s, size_t sl, const uint8_t *i, size_t il,
                      const uint8_t *n, size_t nl, uint8_t *o, size_t ol) {
    (void)c;
    return ls_hkdf_sha256(s, sl, i, il, n, nl, o, ol);
}
static ls_result_t enc(void *c, const uint8_t k[32], const uint8_t n[24], const uint8_t *a,
                       size_t al, const uint8_t *p, uint8_t *x, size_t l, uint8_t t[16]) {
    (void)c;
    return ls_xchacha20_poly1305_encrypt(k, n, a, al, p, x, l, t);
}
static ls_result_t dec(void *c, const uint8_t k[32], const uint8_t n[24], const uint8_t *a,
                       size_t al, const uint8_t *x, uint8_t *p, size_t l, const uint8_t t[16]) {
    (void)c;
    return ls_xchacha20_poly1305_decrypt(k, n, a, al, x, p, l, t);
}

static ls_result_t bad_hk(void *c, const uint8_t *s, size_t sl, const uint8_t *i, size_t il,
                          const uint8_t *n, size_t nl, uint8_t *o, size_t ol) {
    (void)c;
    (void)s;
    (void)sl;
    (void)i;
    (void)il;
    (void)n;
    (void)nl;
    memset(o, 0, ol);
    return LS_OK;
}
static ls_result_t bad_enc(void *c, const uint8_t k[32], const uint8_t n[24], const uint8_t *a,
                           size_t al, const uint8_t *p, uint8_t *x, size_t l, uint8_t t[16]) {
    ls_result_t r = enc(c, k, n, a, al, p, x, l, t);
    if (r == LS_OK && l)
        x[0] ^= 1u;
    return r;
}
static ls_result_t bad_dec(void *c, const uint8_t k[32], const uint8_t n[24], const uint8_t *a,
                           size_t al, const uint8_t *x, uint8_t *p, size_t l, const uint8_t t[16]) {
    uint8_t tmp[32];
    if (l > sizeof tmp)
        return LS_EOVERFLOW;
    memcpy(tmp, x, l);
    if (l)
        tmp[0] ^= 1u;
    return dec(c, k, n, a, al, tmp, p, l, t);
}

static ls_result_t entropy(void *c, uint8_t *output, size_t length) {
    (void)c;
    for (size_t i = 0u; i < length; ++i)
        output[i] = (uint8_t)(0xA5u + i);
    return LS_OK;
}

static ls_result_t failing_entropy(void *c, uint8_t *output, size_t length) {
    (void)c;
    if (output && length)
        memset(output, 0xa5, length);
    return LS_EIO;
}

int main(void) {
    ls_identity_t identity = {
        .project_id = "commercial", .device_id = "test", .firmware_build_id = "commercial1"};
    ls_config_t config = {.identity = &identity};
    CHECK(ls_init(&config) == LS_OK);
    uint8_t key[32] = {0}, nonce[24] = {0}, out[1], tag[16];
    const uint8_t in[1] = {7};
    CHECK(!ls_security_crypto_provider_ready());
    ls_security_policy_t legacy = {.algorithm = LS_SECURITY_HMAC_SHA256,
                                   .key_id = 1u,
                                   .reject_plaintext = true,
                                   .allow_legacy_hmac = true};
    CHECK(ls_security_set_policy(&legacy) == LS_ENOTSUP);
    CHECK(ls_crypto_xchacha20_poly1305_encrypt(key, nonce, NULL, 0, in, out, 1, tag) == LS_EAUTH);
    ls_crypto_provider_t bad = {.name = "bad-kat",
                                .version = "1",
                                .audit_reference = "external-audit-ref",
                                .assurance = LS_CRYPTO_ASSURANCE_EXTERNAL_AUDITED,
                                .hkdf_sha256 = bad_hk,
                                .xchacha20_poly1305_encrypt = enc,
                                .xchacha20_poly1305_decrypt = dec};
    CHECK(ls_security_set_crypto_provider(&bad) == LS_EAUTH);
    bad.hkdf_sha256 = hk;
    bad.xchacha20_poly1305_encrypt = bad_enc;
    bad.xchacha20_poly1305_decrypt = bad_dec;
    CHECK(ls_security_set_crypto_provider(&bad) == LS_EAUTH);
    ls_crypto_provider_t weak = {.name = "weak",
                                 .version = "1",
                                 .audit_reference = "none",
                                 .assurance = LS_CRYPTO_ASSURANCE_TEST_ONLY,
                                 .hkdf_sha256 = hk,
                                 .xchacha20_poly1305_encrypt = enc,
                                 .xchacha20_poly1305_decrypt = dec};
    CHECK(ls_security_set_crypto_provider(&weak) == LS_EAUTH);
    ls_crypto_provider_t audited = weak;
    audited.name = "audited-fixture";
    audited.audit_reference = "external-audit-ref";
    audited.assurance = LS_CRYPTO_ASSURANCE_EXTERNAL_AUDITED;
    CHECK(ls_security_set_crypto_provider(&audited) == LS_OK);
    CHECK(ls_security_crypto_provider_ready());
    CHECK(ls_crypto_xchacha20_poly1305_encrypt(key, nonce, NULL, 0, in, out, 1, tag) == LS_OK);
    ls_security_clear_crypto_provider();
    CHECK(!ls_security_crypto_provider_ready());
    /* Entropy is gated independently of the audited crypto provider. */
    uint8_t rnd[4] = {0};
    CHECK(!ls_security_entropy_provider_ready());
    CHECK(ls_security_random(rnd, sizeof rnd) == LS_EAUTH);
    ls_crypto_entropy_provider_t weak_entropy = {.name = "weak",
                                                 .version = "1",
                                                 .audit_reference = "none",
                                                 .assurance = LS_CRYPTO_ASSURANCE_TEST_ONLY,
                                                 .context = NULL,
                                                 .random = entropy};
    CHECK(ls_security_set_entropy_provider(&weak_entropy) == LS_EAUTH);
    ls_crypto_entropy_provider_t invalid_entropy = weak_entropy;
    invalid_entropy.assurance = LS_CRYPTO_ASSURANCE_EXTERNAL_AUDITED;
    invalid_entropy.name = NULL;
    CHECK(ls_security_set_entropy_provider(&invalid_entropy) == LS_EINVAL);
    invalid_entropy = weak_entropy;
    invalid_entropy.assurance = LS_CRYPTO_ASSURANCE_EXTERNAL_AUDITED;
    invalid_entropy.version = NULL;
    CHECK(ls_security_set_entropy_provider(&invalid_entropy) == LS_EINVAL);
    invalid_entropy = weak_entropy;
    invalid_entropy.assurance = LS_CRYPTO_ASSURANCE_EXTERNAL_AUDITED;
    invalid_entropy.audit_reference = NULL;
    CHECK(ls_security_set_entropy_provider(&invalid_entropy) == LS_EINVAL);
    invalid_entropy = weak_entropy;
    invalid_entropy.assurance = LS_CRYPTO_ASSURANCE_EXTERNAL_AUDITED;
    invalid_entropy.random = NULL;
    CHECK(ls_security_set_entropy_provider(&invalid_entropy) == LS_EINVAL);
    ls_crypto_entropy_provider_t audited_entropy = weak_entropy;
    audited_entropy.name = "audited-entropy-fixture";
    audited_entropy.audit_reference = "external-audit-ref";
    audited_entropy.assurance = LS_CRYPTO_ASSURANCE_EXTERNAL_AUDITED;
    CHECK(ls_security_set_entropy_provider(&audited_entropy) == LS_OK);
    CHECK(ls_security_entropy_provider_ready());
    memset(rnd, 0, sizeof rnd);
    CHECK(ls_security_random(rnd, sizeof rnd) == LS_OK);
    CHECK(rnd[0] == 0xA5u && rnd[1] == 0xA6u);
    audited_entropy.random = failing_entropy;
    CHECK(ls_security_set_entropy_provider(&audited_entropy) == LS_OK);
    memset(rnd, 0xa5, sizeof rnd);
    CHECK(ls_security_random(rnd, sizeof rnd) == LS_EIO);
    CHECK(rnd[0] == 0u && rnd[1] == 0u && rnd[2] == 0u && rnd[3] == 0u);
    audited_entropy.random = entropy;
    CHECK(ls_security_set_entropy_provider(&audited_entropy) == LS_OK);
    ls_security_clear_entropy_provider();
    CHECK(!ls_security_entropy_provider_ready());
    CHECK(ls_security_random(rnd, sizeof rnd) == LS_EAUTH);
    uint8_t auth_key[32];
    memset(auth_key, 0x42, sizeof auth_key);
    uint8_t envelope[256];
    size_t envelope_length = 0u;
    ls_event_t event = {.type = LS_EVENT_ERROR,
                        .priority = LS_PRIORITY_ERROR,
                        .message = "authenticated",
                        .severity = LS_SEVERITY_ERROR};
    ls_security_policy_t policy = {.algorithm = LS_SECURITY_XCHACHA20_POLY1305,
                                   .key_id = 1u,
                                   .reject_plaintext = true,
                                   .allow_legacy_hmac = false};
    audited_entropy.random = entropy;
    CHECK(ls_security_set_entropy_provider(&audited_entropy) == LS_OK);
    /* provider and entropy are both ready */
    CHECK(ls_security_set_policy(&policy) == LS_OK);
    /* security policy is ready */
    CHECK(ls_security_set_key(auth_key, sizeof auth_key) == LS_OK);
    CHECK(ls_security_set_crypto_provider(&audited) == LS_OK);
    CHECK(ls_envelope_encode(&event, envelope, sizeof envelope, 1u, &envelope_length) == LS_OK);
    /* Production requires replay-checked visiting for authenticated input. */
    CHECK(ls_envelope_visit_secure(envelope, envelope_length, NULL, 0u, NULL, NULL) == LS_EAUTH);
    ls_security_clear_entropy_provider();

    /* Commercial profile forbids disabling plaintext rejection. */
    CHECK(ls_security_set_policy(NULL) == LS_EINVAL);
    ls_security_policy_t weak_policy = {.algorithm = LS_SECURITY_XCHACHA20_POLY1305,
                                        .key_id = 1u,
                                        .reject_plaintext = false,
                                        .allow_legacy_hmac = false};
    CHECK(ls_security_set_policy(&weak_policy) == LS_EINVAL);
    /* Commercial profile forbids enabling legacy HMAC verification. */
    ls_security_policy_t weak_legacy = {.algorithm = LS_SECURITY_XCHACHA20_POLY1305,
                                        .key_id = 1u,
                                        .reject_plaintext = true,
                                        .allow_legacy_hmac = true};
    CHECK(ls_security_set_policy(&weak_legacy) == LS_EINVAL);
    /* Even if the in-memory flag were set, commercial verify rejects legacy HMAC. */
    uint8_t legacy_key[32];
    memset(legacy_key, 0x42, sizeof legacy_key);
    CHECK(ls_security_set_key(legacy_key, sizeof legacy_key) == LS_OK);
    uint8_t legacy_env[LS_LEP_HEADER_SIZE + 4u + LS_HMAC_SHA256_SIZE];
    memset(legacy_env, 0, sizeof legacy_env);
    legacy_env[0] = (uint8_t)(LS_MAGIC & 0xffu);
    legacy_env[1] = (uint8_t)((LS_MAGIC >> 8) & 0xffu);
    legacy_env[2] = (uint8_t)((LS_MAGIC >> 16) & 0xffu);
    legacy_env[3] = (uint8_t)((LS_MAGIC >> 24) & 0xffu);
    legacy_env[4] = (uint8_t)LS_LEP_CURRENT_VERSION;
    legacy_env[5] = (uint8_t)LS_EVENT_ERROR;
    legacy_env[7] = (uint8_t)LS_ENVELOPE_AUTHENTICATED;
    uint32_t header_crc = ls_crc32(legacy_env, 20u);
    legacy_env[20] = (uint8_t)(header_crc);
    legacy_env[21] = (uint8_t)(header_crc >> 8);
    legacy_env[22] = (uint8_t)(header_crc >> 16);
    legacy_env[23] = (uint8_t)(header_crc >> 24);
    /* payload_length = 0, payload_crc = 0; append HMAC-SHA256 over header+crc. */
    ls_hmac_sha256(legacy_key, sizeof legacy_key, legacy_env, LS_LEP_HEADER_SIZE + 4u,
                   legacy_env + LS_LEP_HEADER_SIZE + 4u);
    ls_runtime.security_policy.allow_legacy_hmac = true;
    CHECK(ls_envelope_verify_auth(legacy_env, sizeof legacy_env) == LS_EAUTH);
    return 0;
}
