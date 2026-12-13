// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 LastState Contributors

#include "laststate/security.h"
#include <assert.h>
#include <string.h>

static ls_result_t stub(void *context, const uint8_t *message, size_t length, uint8_t *out) {
    (void)context;
    (void)message;
    (void)length;
    (void)out;
    return LS_OK;
}

static ls_result_t x_public(void *c, const uint8_t *s, uint8_t *p) {
    return stub(c, s, LS_X25519_SECRET_SIZE, p);
}
static ls_result_t x_agree(void *c, const uint8_t *s, const uint8_t *p, uint8_t *o) {
    (void)p;
    return stub(c, s, LS_X25519_SECRET_SIZE, o);
}
static ls_result_t kem_enc(void *c, const uint8_t *p, uint8_t *ct, uint8_t *o) {
    (void)p;
    (void)ct;
    return stub(c, p, 0, o);
}
static ls_result_t kem_dec(void *c, const uint8_t *ct, uint8_t *o) {
    return stub(c, ct, LS_MLKEM768_CIPHERTEXT_SIZE, o);
}
static ls_result_t ed_sign(void *c, const uint8_t *m, size_t n, uint8_t *o) {
    return stub(c, m, n, o);
}
static ls_result_t ed_verify(void *c, const uint8_t *m, size_t n, const uint8_t *o) {
    return stub(c, m, n, (uint8_t *)o);
}
static ls_result_t ml_sign(void *c, const uint8_t *m, size_t n, const char *label, uint8_t *o) {
    (void)label;
    return stub(c, m, n, o);
}
static ls_result_t ml_verify(void *c, const uint8_t *m, size_t n, const char *label,
                             const uint8_t *o) {
    (void)label;
    return stub(c, m, n, (uint8_t *)o);
}

static ls_crypto_pq_provider_t make_provider(void) {
    ls_crypto_pq_provider_t p;
    memset(&p, 0, sizeof p);
    p.name = "test-pq-provider";
    p.version = "1.0";
    p.audit_reference = "test-only";
    p.assurance = LS_CRYPTO_ASSURANCE_TEST_ONLY;
    p.x25519_public = x_public;
    p.x25519_agree = x_agree;
    p.mlkem768_encapsulate = kem_enc;
    p.mlkem768_decapsulate = kem_dec;
    p.ed25519_sign = ed_sign;
    p.ed25519_verify = ed_verify;
    p.mldsa65_sign = ml_sign;
    p.mldsa65_verify = ml_verify;
    return p;
}

int main(void) {
    assert(!ls_security_pq_provider_ready());

    ls_crypto_pq_provider_t incomplete = make_provider();
    incomplete.mldsa65_verify = NULL;
    assert(ls_security_set_pq_provider(&incomplete) == LS_EINVAL);
    assert(!ls_security_pq_provider_ready());

    ls_crypto_pq_provider_t provider = make_provider();
    assert(ls_security_set_pq_provider(&provider) == LS_OK);
    assert(ls_security_pq_provider_ready());
    assert(strcmp(ls_security_pq_provider_name(), "test-pq-provider") == 0);
    assert(ls_security_pq_provider_assurance() == LS_CRYPTO_ASSURANCE_TEST_ONLY);

    ls_security_clear_pq_provider();
    assert(!ls_security_pq_provider_ready());
    assert(strcmp(ls_security_pq_provider_name(), "none") == 0);
    return 0;
}
