#ifndef LASTSTATE_LIBSODIUM_PROVIDER_H
#define LASTSTATE_LIBSODIUM_PROVIDER_H
#include "laststate/security.h"
/* Returns a provider backed by libsodium. The provider is marked externally
 * audited because libsodium documents a completed third-party security audit.
 * Integrators remain responsible for pinning/qualifying the exact version used. */
ls_crypto_provider_t ls_libsodium_crypto_provider(void);
/* Installs libsodium as the audited crypto provider. */
ls_result_t ls_libsodium_set_crypto_provider(void);
/* Installs libsodium's randombytes_buf as the audited entropy provider. */
ls_result_t ls_libsodium_set_entropy_provider(void);
#endif
