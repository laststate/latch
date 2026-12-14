// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 LastState Contributors
// tests/test_crypto_pq_provider.c
//
// Provider dispatch tests for the LEP v3 hybrid suite. The callbacks below
// are stubs: this file verifies registration, validation and lifecycle, not
// the primitives themselves.
//
// Heap-free, bounded, deterministic.

#include <stdio.h>
#include <string.h>

#include "laststate/security.h"
#include "../src/core/internal.h"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "pq provider failed: %s:%d\n", #condition, __LINE__);                  \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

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

static int check_invalid_field(ls_crypto_pq_provider_t base,
                               void (*clear_field)(ls_crypto_pq_provider_t *)) {
    ls_crypto_pq_provider_t bad = base;
    clear_field(&bad);
    CHECK(ls_security_set_pq_provider(&bad) == LS_EINVAL);
    CHECK(!ls_security_pq_provider_ready());
    return 0;
}

static void null_name(ls_crypto_pq_provider_t *p) {
    p->name = NULL;
}
static void empty_name(ls_crypto_pq_provider_t *p) {
    p->name = "";
}
static void null_version(ls_crypto_pq_provider_t *p) {
    p->version = NULL;
}
static void empty_version(ls_crypto_pq_provider_t *p) {
    p->version = "";
}
static void null_audit(ls_crypto_pq_provider_t *p) {
    p->audit_reference = NULL;
}
static void empty_audit(ls_crypto_pq_provider_t *p) {
    p->audit_reference = "";
}
static void null_x_public(ls_crypto_pq_provider_t *p) {
    p->x25519_public = NULL;
}
static void null_x_agree(ls_crypto_pq_provider_t *p) {
    p->x25519_agree = NULL;
}
static void null_kem_enc(ls_crypto_pq_provider_t *p) {
    p->mlkem768_encapsulate = NULL;
}
static void null_kem_dec(ls_crypto_pq_provider_t *p) {
    p->mlkem768_decapsulate = NULL;
}
static void null_ed_sign(ls_crypto_pq_provider_t *p) {
    p->ed25519_sign = NULL;
}
static void null_ed_verify(ls_crypto_pq_provider_t *p) {
    p->ed25519_verify = NULL;
}
static void null_ml_sign(ls_crypto_pq_provider_t *p) {
    p->mldsa65_sign = NULL;
}
static void null_ml_verify(ls_crypto_pq_provider_t *p) {
    p->mldsa65_verify = NULL;
}

int main(void) {
    ls_crypto_pq_provider_t base = make_provider();

    CHECK(!ls_security_pq_provider_ready());
    CHECK(strcmp(ls_security_pq_provider_name(), "none") == 0);
    CHECK(ls_security_pq_provider_assurance() == LS_CRYPTO_ASSURANCE_UNSPECIFIED);

    CHECK(ls_security_set_pq_provider(NULL) == LS_EINVAL);
    CHECK(check_invalid_field(base, null_name) == 0);
    CHECK(check_invalid_field(base, empty_name) == 0);
    CHECK(check_invalid_field(base, null_version) == 0);
    CHECK(check_invalid_field(base, empty_version) == 0);
    CHECK(check_invalid_field(base, null_audit) == 0);
    CHECK(check_invalid_field(base, empty_audit) == 0);
    CHECK(check_invalid_field(base, null_x_public) == 0);
    CHECK(check_invalid_field(base, null_x_agree) == 0);
    CHECK(check_invalid_field(base, null_kem_enc) == 0);
    CHECK(check_invalid_field(base, null_kem_dec) == 0);
    CHECK(check_invalid_field(base, null_ed_sign) == 0);
    CHECK(check_invalid_field(base, null_ed_verify) == 0);
    CHECK(check_invalid_field(base, null_ml_sign) == 0);
    CHECK(check_invalid_field(base, null_ml_verify) == 0);

    CHECK(ls_security_set_pq_provider(&base) == LS_OK);
    CHECK(ls_security_pq_provider_ready());
    CHECK(strcmp(ls_security_pq_provider_name(), "test-pq-provider") == 0);
    CHECK(ls_security_pq_provider_assurance() == LS_CRYPTO_ASSURANCE_TEST_ONLY);

    /* Reinstall is allowed and replaces the previous profile. */
    ls_crypto_pq_provider_t second = make_provider();
    second.name = "test-pq-provider-2";
    CHECK(ls_security_set_pq_provider(&second) == LS_OK);
    CHECK(strcmp(ls_security_pq_provider_name(), "test-pq-provider-2") == 0);

    ls_security_clear_pq_provider();
    CHECK(!ls_security_pq_provider_ready());
    CHECK(strcmp(ls_security_pq_provider_name(), "none") == 0);
    CHECK(ls_security_pq_provider_assurance() == LS_CRYPTO_ASSURANCE_UNSPECIFIED);
    ls_security_clear_pq_provider();
    return 0;
}
