// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// include/laststate/security.h
//
// Security primitives façade. Re-exports the cryptography entry
// points used by Latch so a port can satisfy them either via the
// built-in software provider or a secure element.
//
// Heap-free, bounded, deterministic.

#ifndef LASTSTATE_SECURITY_H
#define LASTSTATE_SECURITY_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "event.h"
#define LS_HMAC_SHA256_SIZE 32u
#define LS_SECURITY_KEY_SIZE 32u
#define LS_AEAD_TAG_SIZE 16u
#define LS_CHACHA20_NONCE_SIZE 12u
#define LS_XCHACHA20_NONCE_SIZE 24u
#define LS_HKDF_MAX_INFO_SIZE 128u
#define LS_X25519_PUBLIC_KEY_SIZE 32u
#define LS_X25519_SECRET_SIZE 32u
#define LS_MLKEM768_CIPHERTEXT_SIZE 1088u
#define LS_MLKEM768_PUBLIC_KEY_SIZE 1184u
#define LS_MLKEM768_SHARED_KEY_SIZE 32u
#define LS_ED25519_SIGNATURE_SIZE 64u
#define LS_MLDSA65_SIGNATURE_SIZE 3309u
#define LS_V3_SIGNATURE_CONTEXT "laststate/lep/v3"
typedef ls_result_t (*ls_crypto_random_fn)(void *context, uint8_t *output, size_t length);
typedef ls_result_t (*ls_crypto_hkdf_sha256_fn)(void *context, const uint8_t *salt,
                                                size_t salt_length, const uint8_t *ikm,
                                                size_t ikm_length, const uint8_t *info,
                                                size_t info_length, uint8_t *output,
                                                size_t output_length);
typedef ls_result_t (*ls_crypto_xchacha20_poly1305_encrypt_fn)(
    void *context, const uint8_t key[32], const uint8_t nonce[24], const uint8_t *aad,
    size_t aad_length, const uint8_t *plaintext, uint8_t *ciphertext, size_t length,
    uint8_t tag[16]);
/* `plaintext` may be NULL for verify-only decryption: the provider must then
 * authenticate the tag and ciphertext/AAD without writing or dereferencing
 * the output pointer. `length` still describes the ciphertext and tag check;
 * providers that cannot support verify-only mode must return LS_ENOTSUP. */
typedef ls_result_t (*ls_crypto_xchacha20_poly1305_decrypt_fn)(
    void *context, const uint8_t key[32], const uint8_t nonce[24], const uint8_t *aad,
    size_t aad_length, const uint8_t *ciphertext, uint8_t *plaintext, size_t length,
    const uint8_t tag[16]);
typedef enum {
    LS_CRYPTO_ASSURANCE_UNSPECIFIED = 0,
    LS_CRYPTO_ASSURANCE_TEST_ONLY = 1,
    LS_CRYPTO_ASSURANCE_EXTERNAL_REVIEWED = 2,
    LS_CRYPTO_ASSURANCE_EXTERNAL_AUDITED = 3
} ls_crypto_assurance_t;
/* Additive entropy provider. Layout is separate from ls_crypto_provider_t. */
typedef struct {
    const char *name;
    const char *version;
    const char *audit_reference;
    ls_crypto_assurance_t assurance;
    void *context;
    ls_crypto_random_fn random;
} ls_crypto_entropy_provider_t;

typedef struct {
    const char *name;
    const char *version;
    const char *audit_reference;
    ls_crypto_assurance_t assurance;
    void *context;
    ls_crypto_hkdf_sha256_fn hkdf_sha256;
    ls_crypto_xchacha20_poly1305_encrypt_fn xchacha20_poly1305_encrypt;
    ls_crypto_xchacha20_poly1305_decrypt_fn xchacha20_poly1305_decrypt;
} ls_crypto_provider_t;
/* Additive post-quantum provider for the LEP v3 hybrid suite. Latch does not
 * implement these primitives: the callbacks must come from a maintained
 * provider (PSA, mbedTLS, libsodium plus a PQ backend, or a secure element).
 * A callback error is propagated; there is no silent software fallback. */
typedef ls_result_t (*ls_crypto_x25519_public_fn)(void *context,
                                                  const uint8_t secret[LS_X25519_SECRET_SIZE],
                                                  uint8_t public_key[LS_X25519_PUBLIC_KEY_SIZE]);
typedef ls_result_t (*ls_crypto_x25519_agree_fn)(void *context,
                                                 const uint8_t secret[LS_X25519_SECRET_SIZE],
                                                 const uint8_t peer_public[LS_X25519_PUBLIC_KEY_SIZE],
                                                 uint8_t shared[LS_SECURITY_KEY_SIZE]);
typedef ls_result_t (*ls_crypto_mlkem768_encapsulate_fn)(
    void *context, const uint8_t public_key[LS_MLKEM768_PUBLIC_KEY_SIZE],
    uint8_t ciphertext[LS_MLKEM768_CIPHERTEXT_SIZE], uint8_t shared[LS_MLKEM768_SHARED_KEY_SIZE]);
typedef ls_result_t (*ls_crypto_mlkem768_decapsulate_fn)(
    void *context, const uint8_t ciphertext[LS_MLKEM768_CIPHERTEXT_SIZE],
    uint8_t shared[LS_MLKEM768_SHARED_KEY_SIZE]);
typedef ls_result_t (*ls_crypto_ed25519_sign_fn)(void *context, const uint8_t *message,
                                                 size_t length,
                                                 uint8_t signature[LS_ED25519_SIGNATURE_SIZE]);
typedef ls_result_t (*ls_crypto_ed25519_verify_fn)(void *context, const uint8_t *message,
                                                   size_t length,
                                                   const uint8_t signature[LS_ED25519_SIGNATURE_SIZE]);
typedef ls_result_t (*ls_crypto_mldsa65_sign_fn)(void *context, const uint8_t *message,
                                                 size_t length, const char *label,
                                                 uint8_t signature[LS_MLDSA65_SIGNATURE_SIZE]);
typedef ls_result_t (*ls_crypto_mldsa65_verify_fn)(void *context, const uint8_t *message,
                                                   size_t length, const char *label,
                                                   const uint8_t signature[LS_MLDSA65_SIGNATURE_SIZE]);
typedef struct {
    const char *name;
    const char *version;
    const char *audit_reference;
    ls_crypto_assurance_t assurance;
    void *context;
    ls_crypto_x25519_public_fn x25519_public;
    ls_crypto_x25519_agree_fn x25519_agree;
    ls_crypto_mlkem768_encapsulate_fn mlkem768_encapsulate;
    ls_crypto_mlkem768_decapsulate_fn mlkem768_decapsulate;
    ls_crypto_ed25519_sign_fn ed25519_sign;
    ls_crypto_ed25519_verify_fn ed25519_verify;
    ls_crypto_mldsa65_sign_fn mldsa65_sign;
    ls_crypto_mldsa65_verify_fn mldsa65_verify;
} ls_crypto_pq_provider_t;
typedef enum {
    LS_SECURITY_HMAC_SHA256 = 1,
    LS_SECURITY_XCHACHA20_POLY1305 = 2
} ls_security_algorithm_t;
typedef struct {
    ls_security_algorithm_t algorithm;
    uint32_t key_id;
    bool reject_plaintext;
    bool allow_legacy_hmac;
} ls_security_policy_t;
ls_result_t ls_security_set_key(const uint8_t *key, size_t length);
void ls_security_clear_key(void);
bool ls_security_enabled(void);
ls_result_t ls_security_set_policy(const ls_security_policy_t *policy);
ls_security_policy_t ls_security_get_policy(void);
void ls_security_set_random_provider(ls_crypto_random_fn random, void *context);
/* Production/commercial builds require an audited entropy provider; no silent fallback. */
ls_result_t ls_security_set_entropy_provider(const ls_crypto_entropy_provider_t *provider);
void ls_security_clear_entropy_provider(void);
bool ls_security_entropy_provider_ready(void);
/* Installs an optional normal-runtime crypto backend (PSA, mbedTLS wrapper,
 * secure coprocessor, etc.). All callbacks are mandatory; a callback error is
 * propagated and never falls back silently to the built-in implementation. */
ls_result_t ls_security_set_crypto_provider(const ls_crypto_provider_t *provider);
void ls_security_clear_crypto_provider(void);
const char *ls_security_crypto_provider_name(void);
ls_crypto_assurance_t ls_security_crypto_provider_assurance(void);
const char *ls_security_crypto_provider_audit_reference(void);
bool ls_security_crypto_provider_ready(void);
/* Installs the optional LEP v3 hybrid provider. Every callback is mandatory;
 * the provider is rejected if any is missing or below the policy assurance. */
ls_result_t ls_security_set_pq_provider(const ls_crypto_pq_provider_t *provider);
void ls_security_clear_pq_provider(void);
bool ls_security_pq_provider_ready(void);
const char *ls_security_pq_provider_name(void);
ls_crypto_assurance_t ls_security_pq_provider_assurance(void);
ls_result_t ls_security_random(uint8_t *output, size_t length);
void ls_secure_zero(void *data, size_t length);
bool ls_constant_time_equal(const uint8_t *left, const uint8_t *right, size_t length);
void ls_sha256(const uint8_t *data, size_t length, uint8_t output[32]);
void ls_hmac_sha256(const uint8_t *key, size_t key_length, const uint8_t *data, size_t length,
                    uint8_t output[LS_HMAC_SHA256_SIZE]);
ls_result_t ls_hkdf_sha256(const uint8_t *salt, size_t salt_length, const uint8_t *ikm,
                           size_t ikm_length, const uint8_t *info, size_t info_length,
                           uint8_t *output, size_t output_length);
void ls_poly1305_auth(const uint8_t key[32], const uint8_t *message, size_t length,
                      uint8_t tag[LS_AEAD_TAG_SIZE]);
ls_result_t ls_chacha20_poly1305_encrypt(const uint8_t key[32], const uint8_t nonce[12],
                                         const uint8_t *aad, size_t aad_length,
                                         const uint8_t *plaintext, uint8_t *ciphertext,
                                         size_t length, uint8_t tag[16]);
ls_result_t ls_chacha20_poly1305_decrypt(const uint8_t key[32], const uint8_t nonce[12],
                                         const uint8_t *aad, size_t aad_length,
                                         const uint8_t *ciphertext, uint8_t *plaintext,
                                         size_t length, const uint8_t tag[16]);
ls_result_t ls_xchacha20_poly1305_encrypt(const uint8_t key[32], const uint8_t nonce[24],
                                          const uint8_t *aad, size_t aad_length,
                                          const uint8_t *plaintext, uint8_t *ciphertext,
                                          size_t length, uint8_t tag[16]);
ls_result_t ls_xchacha20_poly1305_decrypt(const uint8_t key[32], const uint8_t nonce[24],
                                          const uint8_t *aad, size_t aad_length,
                                          const uint8_t *ciphertext, uint8_t *plaintext,
                                          size_t length, const uint8_t tag[16]);
ls_result_t ls_envelope_verify_auth(const uint8_t *data, size_t length);
bool ls_replay_accept(uint32_t sequence);
void ls_chacha20_xor(const uint8_t key[32], const uint8_t nonce[12], uint32_t counter,
                     const uint8_t *input, uint8_t *output, size_t length);
void ls_hchacha20(const uint8_t key[32], const uint8_t nonce[16], uint8_t subkey[32]);
#endif
