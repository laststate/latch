// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tools/redteam/redteam_harness.c
//
// Optional C harness for the red-team simulation suite. Drives the real LEP,
// crypto, replay, storage and transport entry points with fixed, bounded
// inputs and prints exactly one `RESULT <TOKEN>` line on stdout.
//
// Usage: redteam-harness
//   <lep|lep-null|crypto|crypto-kat|replay|storage|storage-kat|transport|transport-kat>
//   <input-file>
//
// Input formats (read buffer allows real oversize attacks; modes re-check caps):
//   lep       binary LEP envelope (validation + secure TLV visits)
//   lep-null  binary encrypted LEP envelope; visit_secure() must reject a
//             NULL workspace with LS_EINVAL before any decryption
//   crypto    binary LEP envelope, authenticated/encrypted with the fixed
//             TEST-ONLY known-answer key below
//   crypto-kat ASCII case name; the harness builds the envelope in C from the
//             TEST-ONLY key below so no key material crosses into Python
//   replay    ASCII decimal sequence numbers separated by spaces, commas or
//             newlines; a duplicate or out-of-window sequence is rejected
//   storage   one ASCII fault-stage digit ('0' none, '1' spool.before_header,
//             '2' spool.before_payload, '3' spool.before_commit,
//             '4' storage.program.before) followed by a binary LEP envelope
//   storage-kat ASCII case name; the harness builds every image in C from
//             TEST-ONLY material so no keys or captured bytes cross into Python
//   transport a complete LS stream frame or a 12-byte LSAK message; both
//             parsers are always invoked and either success is reported
//   transport-kat ASCII case name; the harness builds each envelope and
//             fragment in C before calling the reassembly and re-entrant
//             stream-send entry points
//
// Heap-free, bounded, deterministic.

#include <stdio.h>
#include <string.h>

#include "laststate/latch.h"
#include "../../src/core/internal.h"

#define REDTEAM_MAX_SEQUENCES 256u

/* TEST ONLY: known-answer ChaCha20 key recreated from the 0x80 + i loop in
 * tests/test_crypto_vectors.c (0x80..0x9f). Not a production key, credential
 * or captured value; never use it outside this harness. */
static void load_test_only_key(uint8_t key[LS_SECURITY_KEY_SIZE]) {
    for (size_t index = 0u; index < LS_SECURITY_KEY_SIZE; ++index) {
        key[index] = (uint8_t)(0x80u + index);
    }
}

static const char *result_token(ls_result_t result) {
    switch (result) {
    case LS_OK:
        return "OK";
    case LS_EINVAL:
        return "EINVAL";
    case LS_ENOSPACE:
        return "ENOSPACE";
    case LS_EIO:
        return "EIO";
    case LS_ECORRUPT:
        return "ECORRUPT";
    case LS_EAGAIN:
        return "EAGAIN";
    case LS_ENOTSUP:
        return "ENOTSUP";
    case LS_EBUSY:
        return "EBUSY";
    case LS_EAUTH:
        return "EAUTH";
    case LS_EOVERFLOW:
        return "EOVERFLOW";
    default:
        return "UNKNOWN";
    }
}

static ls_result_t read_input(const char *path, uint8_t *data, size_t capacity, size_t *length) {
    if (!path || !data || !length) {
        return LS_EINVAL;
    }
    FILE *file = fopen(path, "rb");
    if (!file) {
        return LS_EIO;
    }
    *length = 0u;
    for (;;) {
        size_t remaining = capacity - *length;
        if (remaining == 0u) {
            int character = fgetc(file);
            if (character != EOF || ferror(file)) {
                fclose(file);
                return LS_ENOSPACE;
            }
            break;
        }
        size_t read = fread(data + *length, 1u, remaining, file);
        *length += read;
        if (read < remaining) {
            if (ferror(file)) {
                fclose(file);
                return LS_EIO;
            }
            break;
        }
    }
    if (fclose(file) != 0) {
        return LS_EIO;
    }
    return LS_OK;
}

static ls_result_t init_runtime(void) {
    static const ls_identity_t identity = {.project_id = "redteam",
                                           .device_id = "host-harness",
                                           .firmware_build_id = "redteam-harness"};
    ls_config_t config = {.identity = &identity};
    return ls_init(&config);
}

static ls_result_t count_tlv(void *context, uint16_t type, const uint8_t *value, uint16_t length) {
    size_t *count = (size_t *)context;
    (void)type;
    (void)value;
    (void)length;
    ++*count;
    return LS_OK;
}

static ls_result_t run_lep(const uint8_t *data, size_t length) {
    static uint8_t workspace[LS_MAX_EVENT_SIZE];
    size_t visits = 0u;
    ls_result_t result = init_runtime();
    if (result != LS_OK) {
        return result;
    }
    ls_envelope_info_t info;
    result = ls_envelope_validate(data, length, &info);
    if (result != LS_OK) {
        return result;
    }
    /* NULL workspace is only safe for plaintext: encrypted envelopes need a
     * real buffer because the visitor reads the decrypted bytes. */
    if (!(info.flags & LS_ENVELOPE_ENCRYPTED)) {
        result = ls_envelope_visit_secure(data, length, NULL, 0u, count_tlv, &visits);
        if (result != LS_OK) {
            return result;
        }
    }
    result =
        ls_envelope_visit_secure(data, length, workspace, sizeof workspace, count_tlv, &visits);
    ls_secure_zero(workspace, sizeof workspace);
    return result;
}

static ls_result_t run_lep_null(const uint8_t *data, size_t length) {
    ls_result_t result = init_runtime();
    if (result != LS_OK) {
        return result;
    }
    ls_envelope_info_t info;
    result = ls_envelope_validate(data, length, &info);
    if (result != LS_OK) {
        return result;
    }
    if (!(info.flags & LS_ENVELOPE_ENCRYPTED)) {
        /* This mode exists only for the encrypted-envelope NULL guard. */
        return LS_EINVAL;
    }
    size_t visits = 0u;
    return ls_envelope_visit_secure(data, length, NULL, 0u, count_tlv, &visits);
}

static ls_result_t run_crypto(const uint8_t *data, size_t length) {
    uint8_t key[LS_SECURITY_KEY_SIZE];
    load_test_only_key(key);
    ls_result_t result = init_runtime();
    if (result != LS_OK) {
        ls_secure_zero(key, sizeof key);
        return result;
    }
    result = ls_security_set_key(key, sizeof key);
    ls_secure_zero(key, sizeof key);
    if (result != LS_OK) {
        return result;
    }
    result = ls_envelope_verify_auth(data, length);
    if (result == LS_OK) {
        size_t plaintext_length = 0u;
        result = ls_envelope_decrypt_payload(data, length, NULL, 0u, &plaintext_length);
        if (result == LS_OK && plaintext_length > LS_MAX_EVENT_SIZE) {
            result = LS_ECORRUPT;
        }
    }
    ls_security_clear_key();
    return result;
}

/* TEST-ONLY KAT path. Python sends only an ASCII case name; the fixed key and
 * every envelope byte stay in this translation unit. No fallback material. */
#define REDTEAM_CASE_NAME_MAX 64u

static uint8_t crypto_envelope[LS_MAX_EVENT_SIZE];
static uint8_t crypto_workspace[LS_MAX_EVENT_SIZE];

static ls_result_t load_kat_key(void) {
    uint8_t key[LS_SECURITY_KEY_SIZE];
    load_test_only_key(key);
    ls_result_t result = ls_security_set_key(key, sizeof key);
    ls_secure_zero(key, sizeof key);
    return result;
}

static ls_result_t set_kat_policy(ls_security_algorithm_t algorithm, bool allow_legacy_hmac) {
    ls_security_policy_t policy = {
        .algorithm = algorithm,
        .key_id = 1u,
        .reject_plaintext = true,
        .allow_legacy_hmac = allow_legacy_hmac,
    };
    return ls_security_set_policy(&policy);
}

/* Deterministic nonce provider: always the same 24 bytes. The second encode in
 * the nonce-reuse case must therefore be rejected before any tag is produced. */
static ls_result_t fixed_random(void *context, uint8_t *output, size_t length) {
    (void)context;
    if (!output) {
        return length == 0u ? LS_OK : LS_EINVAL;
    }
    for (size_t index = 0u; index < length; ++index) {
        output[index] = (uint8_t)(0xA0u + index);
    }
    return LS_OK;
}

/* Period-2 RNG (A,B,A,B...). A guard that remembers only the last nonce would
 * accept the third envelope; the history ring must reject it with LS_EAUTH. */
static ls_result_t period2_random(void *context, uint8_t *output, size_t length) {
    unsigned int *tick = (unsigned int *)context;
    if (!output || !tick) {
        return length == 0u ? LS_OK : LS_EINVAL;
    }
    const uint8_t fill = ((*tick)++ & 1u) != 0u ? 0xB0u : 0xA0u;
    for (size_t index = 0u; index < length; ++index) {
        output[index] = (uint8_t)(fill + index);
    }
    return LS_OK;
}

static uint32_t read_u32(const uint8_t *data) {
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) |
           ((uint32_t)data[3] << 24);
}

static void write_u32(uint8_t *data, uint32_t value) {
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
    data[2] = (uint8_t)(value >> 16);
    data[3] = (uint8_t)(value >> 24);
}

static ls_result_t build_kat_envelope(size_t *length, uint32_t sequence) {
    ls_event_t event = {0};
    event.type = LS_EVENT_ERROR;
    event.priority = LS_PRIORITY_ERROR;
    event.timestamp_ms = 1u;
    event.domain = "redteam";
    event.code = 7;
    event.severity = LS_SEVERITY_ERROR;
    event.message = "kat";
    event.capture_level = LS_CAPTURE_METADATA;
    return ls_envelope_encode(&event, crypto_envelope, sizeof crypto_envelope, sequence, length);
}

static ls_result_t run_crypto_kat(const uint8_t *data, size_t length) {
    if (length == 0u || length >= REDTEAM_CASE_NAME_MAX) {
        return LS_EINVAL;
    }
    char name[REDTEAM_CASE_NAME_MAX];
    memcpy(name, data, length);
    name[length] = '\0';

    ls_result_t result = init_runtime();
    if (result != LS_OK) {
        return result;
    }
    ls_security_set_random_provider(fixed_random, NULL);

    /* Plaintext is encoded with no key, then the default policy (which rejects
     * plaintext) is armed before the secure visit. */
    if (strcmp(name, "plaintext") == 0) {
        size_t envelope_length = 0u;
        result = build_kat_envelope(&envelope_length, 42u);
        if (result != LS_OK) {
            return result;
        }
        result = load_kat_key();
        if (result != LS_OK) {
            return result;
        }
        size_t visits = 0u;
        result = ls_envelope_visit_secure(crypto_envelope, envelope_length, crypto_workspace,
                                          sizeof crypto_workspace, count_tlv, &visits);
        ls_security_clear_key();
        ls_secure_zero(crypto_workspace, sizeof crypto_workspace);
        return result;
    }

    bool legacy = strcmp(name, "legacy-hmac") == 0 || strcmp(name, "legacy-hmac-tampered") == 0;
    result =
        set_kat_policy(legacy ? LS_SECURITY_HMAC_SHA256 : LS_SECURITY_XCHACHA20_POLY1305, legacy);
    if (result != LS_OK) {
        return result;
    }
    result = load_kat_key();
    if (result != LS_OK) {
        return result;
    }

    if (strcmp(name, "nonce-reuse") == 0) {
        size_t first_length = 0u;
        result = build_kat_envelope(&first_length, 1u);
        if (result == LS_OK) {
            size_t second_length = 0u;
            result = build_kat_envelope(&second_length, 2u);
        }
        ls_security_clear_key();
        return result;
    }

    if (strcmp(name, "rng-period-2") == 0) {
        unsigned int tick = 0u;
        ls_security_set_random_provider(period2_random, &tick);
        size_t first_length = 0u, second_length = 0u, third_length = 0u;
        result = build_kat_envelope(&first_length, 1u);  /* nonce A */
        if (result == LS_OK) {
            result = build_kat_envelope(&second_length, 2u); /* nonce B */
        }
        if (result == LS_OK) {
            result = build_kat_envelope(&third_length, 3u);  /* nonce A again -> EAUTH */
        }
        ls_security_clear_key();
        return result;
    }

    size_t envelope_length = 0u;
    result = build_kat_envelope(&envelope_length, 1u);
    if (result != LS_OK) {
        ls_security_clear_key();
        return result;
    }

    if (strcmp(name, "tag-flip") == 0 || strcmp(name, "legacy-hmac-tampered") == 0) {
        if (envelope_length == 0u) {
            ls_security_clear_key();
            return LS_ECORRUPT;
        }
        crypto_envelope[envelope_length - 1u] ^= 1u;
    } else if (strcmp(name, "wrong-key-id") == 0) {
        size_t metadata_size = LS_LEP_HEADER_SIZE + LS_ENVELOPE_SECURITY_METADATA_SIZE;
        if (envelope_length < metadata_size + 4u + LS_AEAD_TAG_SIZE) {
            ls_security_clear_key();
            return LS_ECORRUPT;
        }
        uint32_t payload_length = read_u32(crypto_envelope + 16u);
        size_t crc_offset = metadata_size + payload_length;
        if (crc_offset > envelope_length - 4u) {
            ls_security_clear_key();
            return LS_ECORRUPT;
        }
        crypto_envelope[LS_LEP_HEADER_SIZE + LS_XCHACHA20_NONCE_SIZE] ^= 1u;
        write_u32(crypto_envelope + crc_offset,
                  ls_crc32(crypto_envelope + LS_LEP_HEADER_SIZE,
                           LS_ENVELOPE_SECURITY_METADATA_SIZE + payload_length));
    } else if (strcmp(name, "verify-only") != 0 && strcmp(name, "legacy-hmac") != 0) {
        ls_security_clear_key();
        return LS_EINVAL;
    }

    result = ls_envelope_verify_auth(crypto_envelope, envelope_length);
    if (result == LS_OK && strcmp(name, "verify-only") == 0) {
        size_t plaintext_length = 0u;
        result = ls_envelope_decrypt_payload(crypto_envelope, envelope_length, NULL, 0u,
                                             &plaintext_length);
    }
    ls_security_clear_key();
    return result;
}

static bool replay_separator(uint8_t character) {
    return character == (uint8_t)' ' || character == (uint8_t)'\t' || character == (uint8_t)'\r' ||
           character == (uint8_t)'\n' || character == (uint8_t)',';
}

static ls_result_t run_replay(const uint8_t *data, size_t length) {
    ls_result_t result = init_runtime();
    if (result != LS_OK) {
        return result;
    }
    if (length == 0u) {
        return LS_EINVAL;
    }
    ls_envelope_replay_t replay;
    ls_envelope_replay_reset(&replay);
    size_t index = 0u;
    unsigned count = 0u;
    while (index < length) {
        while (index < length && replay_separator(data[index])) {
            ++index;
        }
        if (index >= length) {
            break;
        }
        if (count >= REDTEAM_MAX_SEQUENCES) {
            return LS_ENOSPACE;
        }
        uint32_t sequence = 0u;
        size_t digits = 0u;
        while (index < length && data[index] >= (uint8_t)'0' && data[index] <= (uint8_t)'9') {
            uint32_t digit = (uint32_t)(data[index] - (uint8_t)'0');
            if (sequence > (UINT32_MAX - digit) / 10u) {
                return LS_EOVERFLOW;
            }
            sequence = sequence * 10u + digit;
            ++index;
            ++digits;
        }
        if (digits == 0u || !ls_envelope_replay_accept(&replay, sequence)) {
            return digits == 0u ? LS_EINVAL : LS_EAUTH;
        }
        ++count;
    }
    return count == 0u ? LS_EINVAL : LS_OK;
}

#define REDTEAM_STORAGE_SIZE (LS_SPOOL_MAX_RECORDS * (LS_MAX_EVENT_SIZE + 128u) + 4096u)

static uint8_t storage_bytes[REDTEAM_STORAGE_SIZE];
static uint8_t backup_ram[256u];

static ls_result_t setup_storage(void) {
    static const ls_identity_t identity = {.project_id = "redteam",
                                           .device_id = "storage-harness",
                                           .firmware_build_id = "redteam-harness"};
    ls_config_t config = {.identity = &identity};
    ls_result_t result = ls_init(&config);
    if (result != LS_OK) {
        return result;
    }
    if (ls_storage_required_size() > sizeof storage_bytes) {
        return LS_ENOSPACE;
    }
    memset(storage_bytes, 0xff, sizeof storage_bytes);
    static ls_memory_storage_t memory;
    static ls_storage_backend_t backend;
    memory = (ls_memory_storage_t){storage_bytes, sizeof storage_bytes};
    backend = (ls_storage_backend_t){.name = "redteam-ram",
                                     .context = &memory,
                                     .capacity = sizeof storage_bytes,
                                     .read = ls_memory_storage_read,
                                     .write = ls_memory_storage_write,
                                     .erase = ls_memory_storage_erase};
    ls_storage_register(&backend);
    ls_powerfail_install_backup(backup_ram, sizeof backup_ram);
    ls_powerfail_sealed_clear();
    ls_fault_injection_clear();
    return ls_spool_init();
}

static ls_result_t run_storage(const uint8_t *data, size_t length) {
    if (length < 2u) {
        return LS_EINVAL;
    }
    const char *hook = NULL;
    switch (data[0]) {
    case (uint8_t)'0':
        break;
    case (uint8_t)'1':
        hook = "spool.before_header";
        break;
    case (uint8_t)'2':
        hook = "spool.before_payload";
        break;
    case (uint8_t)'3':
        hook = "spool.before_commit";
        break;
    case (uint8_t)'4':
        hook = "storage.program.before";
        break;
    default:
        return LS_EINVAL;
    }
    ls_result_t result = setup_storage();
    if (result != LS_OK) {
        return result;
    }
    if (hook) {
        result = ls_fault_injection_arm(hook, 1u, LS_EIO);
        if (result != LS_OK) {
            return result;
        }
    }
    result = ls_spool_append(data + 1u, length - 1u, LS_PRIORITY_ERROR);
    ls_fault_injection_clear();
    if (result != LS_OK) {
        return result;
    }
    /* Promote a synthetic brownout seal after the append so recovery runs the
     * real capture-and-commit path with no fault left armed. */
    ls_powerfail_seal(LS_POWERFAIL_BROWNOUT, 3000u);
    return ls_powerfail_recover();
}

/* Additive KAT path for storage/power-loss cases. Python sends only an ASCII
 * case name; every envelope, image, key and corruption stays in this file.
 * A case returns the real C result token, or LS_ECORRUPT when a host-model
 * invariant (for example the last committed image) is not upheld. */
#define REDTEAM_STORAGE_KAT_FLASH_SIZE 32768u
#define REDTEAM_STORAGE_KAT_IMAGE_SIZE 64u
#define REDTEAM_STORAGE_KAT_SLOTS 8u

static uint8_t storage_kat_storage[REDTEAM_STORAGE_SIZE];
static uint8_t storage_kat_backup[256u];
static uint8_t storage_kat_flash[REDTEAM_STORAGE_KAT_FLASH_SIZE];
static uint8_t storage_kat_workspace[2048u];
static uint8_t storage_kat_recovery[2048u];
static uint8_t storage_kat_envelope[LS_MAX_EVENT_SIZE];
static uint8_t storage_kat_expected[LS_MAX_EVENT_SIZE];
static uint8_t storage_kat_captured[LS_MAX_EVENT_SIZE];
static size_t storage_kat_captured_length;
static unsigned storage_kat_sends;
static uint32_t storage_kat_cfsr;
static uint32_t storage_kat_fault_address;
static bool storage_kat_fault_seen;

static bool storage_kat_available(void *context) {
    (void)context;
    return true;
}

static size_t storage_kat_mtu(void *context) {
    (void)context;
    return LS_MAX_EVENT_SIZE;
}

static ls_result_t storage_kat_send(void *context, const uint8_t *data, size_t length) {
    (void)context;
    if (!data || length > sizeof storage_kat_captured) {
        return LS_EINVAL;
    }
    memcpy(storage_kat_captured, data, length);
    storage_kat_captured_length = length;
    ++storage_kat_sends;
    return LS_OK;
}

static ls_result_t storage_kat_boot(bool wipe) {
    static const ls_identity_t identity = {
        .project_id = "redteam",
        .device_id = "storage-kat",
        .firmware_build_id = "redteam-harness",
    };
    static ls_memory_storage_t memory;
    static ls_storage_backend_t backend;
    static ls_transport_backend_t transport;
    ls_config_t config = {.identity = &identity};
    ls_result_t result = ls_init(&config);
    if (result != LS_OK) {
        return result;
    }
    if (wipe) {
        memset(storage_kat_storage, 0xff, sizeof storage_kat_storage);
    }
    memory = (ls_memory_storage_t){storage_kat_storage, sizeof storage_kat_storage};
    backend = (ls_storage_backend_t){.name = "redteam-storage",
                                     .context = &memory,
                                     .capacity = sizeof storage_kat_storage,
                                     .erase_size = 1u,
                                     .write_size = 1u,
                                     .read = ls_memory_storage_read,
                                     .write = ls_memory_storage_write,
                                     .erase = ls_memory_storage_erase};
    transport = (ls_transport_backend_t){.name = "redteam-sink",
                                         .priority = 1u,
                                         .available = storage_kat_available,
                                         .send = storage_kat_send,
                                         .max_payload = storage_kat_mtu};
    ls_storage_register(&backend);
    ls_transport_register(&transport);
    ls_powerfail_install_backup(storage_kat_backup, sizeof storage_kat_backup);
    return ls_boot();
}

static ls_result_t storage_kat_encode(uint32_t sequence, const char *message, size_t *length) {
    ls_event_t event = {0};
    event.type = LS_EVENT_ERROR;
    event.priority = LS_PRIORITY_ERROR;
    event.timestamp_ms = 1u;
    event.domain = "redteam";
    event.code = (int32_t)sequence;
    event.severity = LS_SEVERITY_ERROR;
    event.message = message;
    event.capture_level = LS_CAPTURE_METADATA;
    return ls_envelope_encode(&event, storage_kat_envelope, sizeof storage_kat_envelope, sequence,
                              length);
}

static size_t storage_kat_find(const uint8_t *haystack, size_t length, const char *needle) {
    size_t needle_length = strlen(needle);
    if (needle_length == 0u || needle_length > length) {
        return length;
    }
    for (size_t index = 0u; index <= length - needle_length; ++index) {
        if (memcmp(haystack + index, needle, needle_length) == 0) {
            return index;
        }
    }
    return length;
}

static ls_storage_backend_t storage_kat_raw_backend(ls_storage_sim_t *simulator) {
    return (ls_storage_backend_t){.name = "redteam-nor",
                                  .context = simulator,
                                  .capacity = REDTEAM_STORAGE_KAT_FLASH_SIZE,
                                  .erase_size = 2048u,
                                  .write_size = 1u,
                                  .read = ls_storage_sim_read,
                                  .write = ls_storage_sim_write,
                                  .erase = ls_storage_sim_erase,
                                  .sync = ls_storage_sim_sync};
}

static void storage_kat_reset_sink(void) {
    storage_kat_sends = 0u;
    storage_kat_captured_length = 0u;
}

static bool storage_kat_sent_envelope(const uint8_t *expected, size_t length) {
    return storage_kat_sends == 1u && storage_kat_captured_length == length &&
           memcmp(storage_kat_captured, expected, length) == 0;
}

/* A partial payload write must not replace the last committed record. */
static ls_result_t storage_kat_torn_commit(void) {
    size_t first_length = 0u;
    size_t second_length = 0u;
    ls_result_t result = storage_kat_boot(true);
    if (result != LS_OK) {
        return result;
    }
    result = storage_kat_encode(1u, "torn-commit-first", &first_length);
    if (result != LS_OK) {
        return result;
    }
    memcpy(storage_kat_expected, storage_kat_envelope, first_length);
    result = ls_spool_append(storage_kat_envelope, first_length, LS_PRIORITY_ERROR);
    if (result != LS_OK) {
        return result;
    }
    result = storage_kat_encode(2u, "torn-commit-second", &second_length);
    if (result != LS_OK) {
        return result;
    }
    result = ls_fault_injection_arm("spool.before_payload", 1u, LS_EIO);
    if (result != LS_OK) {
        return result;
    }
    result = ls_spool_append(storage_kat_envelope, second_length, LS_PRIORITY_ERROR);
    ls_fault_injection_clear();
    if (result != LS_EIO) {
        return LS_ECORRUPT;
    }
    result = storage_kat_boot(false);
    if (result != LS_OK) {
        return result;
    }
    ls_spool_stats_t stats;
    if (ls_spool_get_stats(&stats) != LS_OK || stats.committed != 1u) {
        return LS_ECORRUPT;
    }
    storage_kat_reset_sink();
    if (ls_flush() != LS_OK || !storage_kat_sent_envelope(storage_kat_expected, first_length)) {
        return LS_ECORRUPT;
    }
    return LS_OK;
}

/* Plaintext envelope with a literal marker in its payload. Event messages are
 * hashed by ls_envelope_encode(), so a hand-built TLV is the deterministic way
 * to corrupt payload bytes at a known position without touching the header. */
static size_t storage_kat_marked_envelope(void) {
    memset(storage_kat_envelope, 0, LS_LEP_HEADER_SIZE + 12u);
    write_u32(storage_kat_envelope, LS_MAGIC);
    storage_kat_envelope[4u] = 1u;
    storage_kat_envelope[5u] = (uint8_t)LS_EVENT_ERROR;
    storage_kat_envelope[6u] = 1u;
    storage_kat_envelope[7u] = 0u;
    write_u32(storage_kat_envelope + 8u, 1u);
    write_u32(storage_kat_envelope + 12u, 0u);
    write_u32(storage_kat_envelope + 16u, 8u);
    write_u32(storage_kat_envelope + 20u, ls_crc32(storage_kat_envelope, 20u));
    storage_kat_envelope[24u] = 3u;
    storage_kat_envelope[25u] = 0u;
    storage_kat_envelope[26u] = 4u;
    storage_kat_envelope[27u] = 0u;
    memcpy(storage_kat_envelope + 28u, "CRC!", 4u);
    write_u32(storage_kat_envelope + 32u, ls_crc32(storage_kat_envelope + 24u, 8u));
    return LS_LEP_HEADER_SIZE + 8u + 4u;
}

/* A committed record whose payload CRC fails must be dropped, not sent. */
static ls_result_t storage_kat_crc_corruption(void) {
    ls_result_t result = storage_kat_boot(true);
    if (result != LS_OK) {
        return result;
    }
    size_t length = storage_kat_marked_envelope();
    result = ls_spool_append(storage_kat_envelope, length, LS_PRIORITY_ERROR);
    if (result != LS_OK) {
        return result;
    }
    size_t position = storage_kat_find(storage_kat_storage, sizeof storage_kat_storage, "CRC!");
    if (position >= sizeof storage_kat_storage) {
        return LS_ECORRUPT;
    }
    storage_kat_storage[position] ^= 1u;
    ls_spool_stats_t stats;
    if (ls_spool_get_stats(&stats) != LS_OK || stats.corrupt_records != 0u) {
        return LS_ECORRUPT;
    }
    storage_kat_reset_sink();
    if (ls_flush() != LS_OK || storage_kat_sends != 0u) {
        return LS_ECORRUPT;
    }
    if (ls_spool_get_stats(&stats) != LS_OK || stats.corrupt_records != 1u) {
        return LS_ECORRUPT;
    }
    return LS_OK;
}

/* A fully written record without its commit marker must stay invisible. */
static ls_result_t storage_kat_missing_commit(void) {
    size_t first_length = 0u;
    size_t second_length = 0u;
    ls_result_t result = storage_kat_boot(true);
    if (result != LS_OK) {
        return result;
    }
    result = storage_kat_encode(1u, "commit-marker-first", &first_length);
    if (result != LS_OK) {
        return result;
    }
    memcpy(storage_kat_expected, storage_kat_envelope, first_length);
    result = ls_spool_append(storage_kat_envelope, first_length, LS_PRIORITY_ERROR);
    if (result != LS_OK) {
        return result;
    }
    result = storage_kat_encode(2u, "commit-marker-second", &second_length);
    if (result != LS_OK) {
        return result;
    }
    result = ls_fault_injection_arm("spool.before_commit", 1u, LS_EIO);
    if (result != LS_OK) {
        return result;
    }
    result = ls_spool_append(storage_kat_envelope, second_length, LS_PRIORITY_ERROR);
    ls_fault_injection_clear();
    if (result != LS_EIO) {
        return LS_ECORRUPT;
    }
    result = storage_kat_boot(false);
    if (result != LS_OK) {
        return result;
    }
    storage_kat_reset_sink();
    if (ls_flush() != LS_OK || !storage_kat_sent_envelope(storage_kat_expected, first_length)) {
        return LS_ECORRUPT;
    }
    return LS_OK;
}

/* A torn newest wear slot must fall back to the previous valid slot. */
static ls_result_t storage_kat_corrupted_wear(void) {
    uint8_t old_value[REDTEAM_STORAGE_KAT_IMAGE_SIZE];
    uint8_t new_value[REDTEAM_STORAGE_KAT_IMAGE_SIZE];
    uint8_t readback[REDTEAM_STORAGE_KAT_IMAGE_SIZE];
    memset(storage_kat_flash, 0xff, sizeof storage_kat_flash);
    memset(old_value, 0x11, sizeof old_value);
    memset(new_value, 0x77, sizeof new_value);
    ls_storage_sim_t simulator = {storage_kat_flash, sizeof storage_kat_flash, true, 0u, 0u, 0u};
    ls_storage_backend_t raw = storage_kat_raw_backend(&simulator);
    ls_flash_wear_level_t wear;
    ls_result_t result = ls_flash_wear_init(&wear, &raw, storage_kat_workspace, sizeof old_value,
                                            REDTEAM_STORAGE_KAT_SLOTS);
    if (result != LS_OK) {
        return result;
    }
    result = wear.backend.write(wear.backend.context, 0u, old_value, sizeof old_value);
    if (result != LS_OK) {
        return result;
    }
    result = wear.backend.write(wear.backend.context, 0u, new_value, sizeof new_value);
    if (result != LS_OK) {
        return result;
    }
    size_t offset = (size_t)wear.active_slot * wear.slot_size + wear.payload_offset;
    uint8_t damaged = 0u;
    result = raw.read(raw.context, offset, &damaged, sizeof damaged);
    if (result != LS_OK) {
        return result;
    }
    damaged ^= 1u;
    result = raw.write(raw.context, offset, &damaged, sizeof damaged);
    if (result != LS_OK) {
        return result;
    }
    ls_flash_wear_level_t recovered;
    result = ls_flash_wear_init(&recovered, &raw, storage_kat_recovery, sizeof old_value,
                                REDTEAM_STORAGE_KAT_SLOTS);
    if (result != LS_OK) {
        return result;
    }
    result = recovered.backend.read(recovered.backend.context, 0u, readback, sizeof readback);
    if (result != LS_OK) {
        return result;
    }
    return memcmp(readback, old_value, sizeof old_value) == 0 ? LS_OK : LS_ECORRUPT;
}

/* A bank with a missing commit marker must not outrank its mirrored peer. */
static ls_result_t storage_kat_mirror_fallback(void) {
    uint8_t old_value[REDTEAM_STORAGE_KAT_IMAGE_SIZE];
    uint8_t new_value[REDTEAM_STORAGE_KAT_IMAGE_SIZE];
    uint8_t readback[REDTEAM_STORAGE_KAT_IMAGE_SIZE];
    memset(storage_kat_flash, 0xff, sizeof storage_kat_flash);
    memset(old_value, 0x22, sizeof old_value);
    memset(new_value, 0x88, sizeof new_value);
    ls_storage_sim_t simulator = {storage_kat_flash, sizeof storage_kat_flash, true, 0u, 0u, 0u};
    ls_storage_backend_t raw = storage_kat_raw_backend(&simulator);
    ls_flash_mirror_t mirror;
    ls_result_t result =
        ls_flash_mirror_init(&mirror, &raw, storage_kat_workspace, sizeof old_value);
    if (result != LS_OK) {
        return result;
    }
    result = mirror.backend.write(mirror.backend.context, 0u, old_value, sizeof old_value);
    if (result != LS_OK) {
        return result;
    }
    result = mirror.backend.write(mirror.backend.context, 0u, new_value, sizeof new_value);
    if (result != LS_OK) {
        return result;
    }
    size_t offset = (size_t)mirror.active_bank * mirror.bank_size + mirror.commit_offset;
    result = raw.erase(raw.context, offset, 1u);
    if (result != LS_OK) {
        return result;
    }
    ls_flash_mirror_t recovered;
    result = ls_flash_mirror_init(&recovered, &raw, storage_kat_recovery, sizeof old_value);
    if (result != LS_OK) {
        return result;
    }
    result = recovered.backend.read(recovered.backend.context, 0u, readback, sizeof readback);
    if (result != LS_OK) {
        return result;
    }
    return memcmp(readback, old_value, sizeof old_value) == 0 ? LS_OK : LS_ECORRUPT;
}

/* Normal-priority appends must stop at the reserved-slot boundary. */
static ls_result_t storage_kat_spool_cap(void) {
    size_t limit = (size_t)LS_SPOOL_MAX_RECORDS - (size_t)LS_SPOOL_RESERVED_CRITICAL;
    size_t length = 0u;
    ls_result_t result = storage_kat_boot(true);
    if (result != LS_OK) {
        return result;
    }
    for (size_t index = 0u; index < limit; ++index) {
        result = storage_kat_encode((uint32_t)(index + 1u), "spool-cap", &length);
        if (result != LS_OK) {
            return result;
        }
        result = ls_spool_append(storage_kat_envelope, length, LS_PRIORITY_ERROR);
        if (result != LS_OK) {
            return result;
        }
    }
    result = storage_kat_encode((uint32_t)(limit + 1u), "spool-cap-overflow", &length);
    if (result != LS_OK) {
        return result;
    }
    return ls_spool_append(storage_kat_envelope, length, LS_PRIORITY_ERROR);
}

static ls_result_t storage_kat_zero_random(void *context, uint8_t *out, size_t length) {
    (void)context;
    if (!out && length) {
        return LS_EINVAL;
    }
    memset(out, 0, length);
    return LS_OK;
}

/* The all-zero random provider makes the seal after init reuse the consumed
 * nonce; the second secure write must be rejected with LS_EAUTH. */
static ls_result_t storage_kat_nonce_reuse(void) {
    uint8_t key[LS_SECURITY_KEY_SIZE];
    load_test_only_key(key);
    memset(storage_kat_flash, 0xff, sizeof storage_kat_flash);
    ls_memory_storage_t plain = {storage_kat_flash, sizeof storage_kat_flash};
    ls_storage_backend_t backend = {.name = "redteam-plain",
                                    .context = &plain,
                                    .capacity = sizeof storage_kat_flash,
                                    .read = ls_memory_storage_read,
                                    .write = ls_memory_storage_write,
                                    .erase = ls_memory_storage_erase};
    ls_secure_storage_t secure;
    ls_result_t result = ls_secure_storage_init(&secure, &backend, storage_kat_workspace,
                                                sizeof storage_kat_workspace, 64u, key, 5u,
                                                storage_kat_zero_random, NULL);
    if (result != LS_OK) {
        ls_secure_zero(key, sizeof key);
        return result;
    }
    uint8_t probe = 0x5au;
    result = secure.backend.write(secure.backend.context, 0u, &probe, sizeof probe);
    ls_secure_storage_destroy(&secure);
    ls_secure_zero(key, sizeof key);
    return result;
}

/* LS_TLV_FAULT is 13 little-endian u32 words: index 0 is CFSR and index 11 is
 * fault_address. A non-zero CFSR makes the field-mixup regression visible. */
static ls_result_t storage_kat_read_fault(void *context, uint16_t type, const uint8_t *value,
                                          uint16_t length) {
    (void)context;
    if (type == LS_TLV_FAULT && length >= 12u * 4u) {
        storage_kat_cfsr = read_u32(value);
        storage_kat_fault_address = read_u32(value + 11u * 4u);
        storage_kat_fault_seen = true;
    }
    return LS_OK;
}

static ls_result_t storage_kat_powerfail_seal(void) {
    ls_powerfail_seal_info_t info;
    storage_kat_reset_sink();
    ls_result_t result = storage_kat_boot(true);
    if (result != LS_OK) {
        return result;
    }
    ls_minimal_snapshot_clear();
    ls_capture_minimal_fault(0x0800f001u, 0x0800f101u, 0x20001000u, 0x20002000u, 0x82u, 0x40u,
                             LS_FAULT_HARD, 0xfffffff9u, 0x21000000u, 0u,
                             LS_MINIMAL_SNAPSHOT_FRAME_VALID, 0u, 1u);
    ls_powerfail_seal(LS_POWERFAIL_BROWNOUT, 2100u);
    ls_minimal_snapshot_clear();
    if (!ls_powerfail_sealed_read(&info)) {
        return LS_ECORRUPT;
    }
    result = storage_kat_boot(false);
    if (result != LS_OK) {
        return result;
    }
    if (!ls_powerfail_last_seal().sealed_ok) {
        return LS_ECORRUPT;
    }
    storage_kat_reset_sink();
    result = ls_flush();
    if (result != LS_OK || storage_kat_sends != 1u || storage_kat_captured_length == 0u) {
        return LS_ECORRUPT;
    }
    storage_kat_cfsr = 0u;
    storage_kat_fault_address = 0xffffffffu;
    storage_kat_fault_seen = false;
    result = ls_envelope_visit(storage_kat_captured, storage_kat_captured_length,
                               storage_kat_read_fault, NULL);
    if (result != LS_OK) {
        return result;
    }
    if (!storage_kat_fault_seen || storage_kat_cfsr != 0x82u || storage_kat_fault_address != 0u) {
        return LS_ECORRUPT;
    }
    return LS_OK;
}

static ls_result_t run_storage_kat(const uint8_t *data, size_t length) {
    if (length == 0u || length >= REDTEAM_CASE_NAME_MAX) {
        return LS_EINVAL;
    }
    char name[REDTEAM_CASE_NAME_MAX];
    memcpy(name, data, length);
    name[length] = '\0';

    /* Each invocation handles one case; start from a clean retained state. */
    ls_fault_injection_clear();
    ls_powerfail_sealed_clear();
    ls_minimal_snapshot_clear();
    memset(storage_kat_backup, 0, sizeof storage_kat_backup);
    storage_kat_reset_sink();

    if (strcmp(name, "torn-commit") == 0) {
        return storage_kat_torn_commit();
    }
    if (strcmp(name, "crc-corruption") == 0) {
        return storage_kat_crc_corruption();
    }
    if (strcmp(name, "missing-commit-marker") == 0) {
        return storage_kat_missing_commit();
    }
    if (strcmp(name, "corrupted-wear-candidate") == 0) {
        return storage_kat_corrupted_wear();
    }
    if (strcmp(name, "mirror-fallback") == 0) {
        return storage_kat_mirror_fallback();
    }
    if (strcmp(name, "spool-cap-rejection") == 0) {
        return storage_kat_spool_cap();
    }
    if (strcmp(name, "secure-nonce-reuse") == 0) {
        return storage_kat_nonce_reuse();
    }
    if (strcmp(name, "powerfail-seal-cfsr") == 0) {
        return storage_kat_powerfail_seal();
    }
    return LS_EINVAL;
}

static ls_result_t run_transport(const uint8_t *data, size_t length) {
    ls_result_t result = init_runtime();
    if (result != LS_OK) {
        return result;
    }
    ls_lsak_t lsak;
    ls_stream_frame_t frame;
    /* Both parsers are driven on every input, including malformed input. */
    ls_result_t lsak_result = ls_lsak_parse(data, length, &lsak);
    ls_result_t frame_result = ls_stream_frame_parse(data, length, 0u, &frame);
    if (lsak_result == LS_OK || frame_result == LS_OK) {
        return LS_OK;
    }
    return frame_result;
}

/* Additive KAT path for fragment reassembly and re-entrant sending. Python
 * sends only an ASCII case name; every fragment and envelope stays in this
 * translation unit. Each case returns the exact real C API token. */
static uint8_t transport_kat_envelope[LS_MAX_EVENT_SIZE];
static uint8_t transport_kat_reassembly[LS_MAX_EVENT_SIZE];
static uint8_t transport_kat_received[16u];
static ls_stream_transport_t transport_kat_stream;
static const uint8_t *transport_kat_send_data;
static size_t transport_kat_send_length;
static ls_result_t transport_kat_reentrant_result;
static bool transport_kat_reentered;

static ls_result_t transport_kat_encode(size_t *length) {
    ls_event_t event = {0};
    event.type = LS_EVENT_ERROR;
    event.priority = LS_PRIORITY_ERROR;
    event.timestamp_ms = 1u;
    event.domain = "redteam";
    event.code = 9;
    event.severity = LS_SEVERITY_ERROR;
    event.message = "transport-kat";
    event.capture_level = LS_CAPTURE_METADATA;
    return ls_envelope_encode(&event, transport_kat_envelope, sizeof transport_kat_envelope, 9u,
                              length);
}

/* A duplicate fragment with identical bytes is absorbed idempotently, while a
 * duplicate with different bytes is rejected and resets the reassembly. */
static ls_result_t transport_kat_fragments(bool conflict) {
    uint8_t payload[8u];
    for (size_t index = 0u; index < sizeof payload; ++index) {
        payload[index] = (uint8_t)(0x10u + index);
    }
    ls_transport_reassembly_t reassembly;
    ls_transport_reassembly_init(&reassembly, transport_kat_reassembly,
                                 sizeof transport_kat_reassembly, transport_kat_received,
                                 sizeof transport_kat_received);
    ls_transport_fragment_t fragment = {0};
    fragment.event_id = 7u;
    fragment.envelope_crc = ls_crc32(payload, sizeof payload);
    fragment.total_length = (uint32_t)sizeof payload;
    fragment.fragment_capacity = 4u;
    fragment.fragment_crc = ls_crc32(payload, 4u);
    fragment.fragment_index = 0u;
    fragment.fragment_count = 2u;
    fragment.offset = 0u;
    fragment.data = payload;
    fragment.length = 4u;

    size_t envelope_length = 1u;
    ls_result_t result = ls_transport_reassembly_push(&reassembly, &fragment, &envelope_length);
    if (result != LS_OK || envelope_length != 0u) {
        return result != LS_OK ? result : LS_ECORRUPT;
    }
    uint8_t second[4u];
    memcpy(second, payload, sizeof second);
    if (conflict) {
        second[0u] ^= 1u;
        fragment.fragment_crc = ls_crc32(second, sizeof second);
    }
    fragment.data = second;
    result = ls_transport_reassembly_push(&reassembly, &fragment, &envelope_length);
    if (conflict) {
        return result;
    }
    if (result != LS_OK) {
        return result;
    }
    return envelope_length == 0u ? LS_OK : LS_ECORRUPT;
}

/* The write callback re-enters send() while the outer send still owns the
 * stream. acquire_stream() must return LS_EBUSY without taking ownership. */
static ls_result_t transport_kat_write(void *context, const uint8_t *data, size_t length) {
    (void)data;
    (void)length;
    ls_stream_transport_t *stream = (ls_stream_transport_t *)context;
    if (!transport_kat_reentered) {
        transport_kat_reentered = true;
        transport_kat_reentrant_result =
            ls_stream_transport_send(stream, transport_kat_send_data, transport_kat_send_length);
    }
    return LS_OK;
}

static ls_result_t transport_kat_reentrant_send(void) {
    size_t length = 0u;
    ls_result_t result = transport_kat_encode(&length);
    if (result != LS_OK) {
        return result;
    }
    memset(&transport_kat_stream, 0, sizeof transport_kat_stream);
    result = ls_stream_transport_init(&transport_kat_stream);
    if (result != LS_OK) {
        return result;
    }
    transport_kat_stream.context = &transport_kat_stream;
    transport_kat_stream.write = transport_kat_write;
    transport_kat_stream.wait_ack = NULL;
    transport_kat_stream.maximum_envelope = 0u;
    transport_kat_send_data = transport_kat_envelope;
    transport_kat_send_length = length;
    transport_kat_reentered = false;
    transport_kat_reentrant_result = LS_EINVAL;
    result = ls_stream_transport_send(&transport_kat_stream, transport_kat_envelope, length);
    if (result != LS_OK) {
        return result;
    }
    return transport_kat_reentrant_result;
}

static ls_result_t run_transport_kat(const uint8_t *data, size_t length) {
    if (length == 0u || length >= REDTEAM_CASE_NAME_MAX) {
        return LS_EINVAL;
    }
    char name[REDTEAM_CASE_NAME_MAX];
    memcpy(name, data, length);
    name[length] = '\0';

    ls_result_t result = init_runtime();
    if (result != LS_OK) {
        return result;
    }
    if (strcmp(name, "duplicate-fragment") == 0) {
        return transport_kat_fragments(false);
    }
    if (strcmp(name, "conflicting-fragment") == 0) {
        return transport_kat_fragments(true);
    }
    if (strcmp(name, "reentrant-send") == 0) {
        return transport_kat_reentrant_send();
    }
    return LS_EINVAL;
}

static bool known_subcommand(const char *name) {
    return strcmp(name, "lep") == 0 || strcmp(name, "lep-null") == 0 ||
           strcmp(name, "crypto") == 0 || strcmp(name, "crypto-kat") == 0 ||
           strcmp(name, "replay") == 0 || strcmp(name, "storage") == 0 ||
           strcmp(name, "storage-kat") == 0 || strcmp(name, "transport") == 0 ||
           strcmp(name, "transport-kat") == 0;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: redteam-harness "
                        "<lep|lep-null|crypto|crypto-kat|replay|storage|storage-kat|transport|"
                        "transport-kat> <input-file>\n");
        return 2;
    }
    /* Reject an unknown subcommand before touching the input file so a bad
     * invocation is always a usage error, not an unrelated RESULT EIO. */
    if (!known_subcommand(argv[1])) {
        fprintf(stderr, "unknown subcommand: %s\n", argv[1]);
        return 2;
    }
    /* Oversize attacks need real bytes beyond the runtime cap, not only a
     * forged declared length. Every mode re-checks its own internal buffer. */
    static uint8_t input[2u * LS_MAX_EVENT_SIZE + 64u];
    size_t length = 0u;
    ls_result_t result = read_input(argv[2], input, sizeof input, &length);
    if (result == LS_OK) {
        if (strcmp(argv[1], "lep") == 0) {
            result = run_lep(input, length);
        } else if (strcmp(argv[1], "lep-null") == 0) {
            result = run_lep_null(input, length);
        } else if (strcmp(argv[1], "crypto") == 0) {
            result = run_crypto(input, length);
        } else if (strcmp(argv[1], "crypto-kat") == 0) {
            result = run_crypto_kat(input, length);
        } else if (strcmp(argv[1], "replay") == 0) {
            result = run_replay(input, length);
        } else if (strcmp(argv[1], "storage") == 0) {
            result = run_storage(input, length);
        } else if (strcmp(argv[1], "storage-kat") == 0) {
            result = run_storage_kat(input, length);
        } else if (strcmp(argv[1], "transport-kat") == 0) {
            result = run_transport_kat(input, length);
        } else {
            result = run_transport(input, length);
        }
    }
    printf("RESULT %s\n", result_token(result));
    if (fflush(stdout) != 0) {
        return 2;
    }
    return 0;
}
