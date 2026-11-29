// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// tools/redteam/redteam_harness.c
//
// Optional C harness for the red-team simulation suite. Drives the real LEP,
// crypto, replay, storage and transport entry points with fixed, bounded
// inputs and prints exactly one `RESULT <TOKEN>` line on stdout.
//
// Usage: redteam-harness
//   <lep|lep-null|crypto|crypto-kat|replay|storage|transport> <input-file>
//
// Input formats (all capped at LS_MAX_EVENT_SIZE bytes):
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
//   transport a complete LS stream frame or a 12-byte LSAK message; both
//             parsers are always invoked and either success is reported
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
    result = ls_envelope_visit_secure(data, length, workspace, sizeof workspace, count_tlv, &visits);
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
    result = set_kat_policy(legacy ? LS_SECURITY_HMAC_SHA256 : LS_SECURITY_XCHACHA20_POLY1305,
                            legacy);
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
    return character == (uint8_t)' ' || character == (uint8_t)'\t' ||
           character == (uint8_t)'\r' || character == (uint8_t)'\n' ||
           character == (uint8_t)',';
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

static bool known_subcommand(const char *name) {
    return strcmp(name, "lep") == 0 || strcmp(name, "lep-null") == 0 ||
           strcmp(name, "crypto") == 0 || strcmp(name, "crypto-kat") == 0 ||
           strcmp(name, "replay") == 0 || strcmp(name, "storage") == 0 ||
           strcmp(name, "transport") == 0;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr,
                "usage: redteam-harness "
                "<lep|lep-null|crypto|crypto-kat|replay|storage|transport> <input-file>\n");
        return 2;
    }
    /* Reject an unknown subcommand before touching the input file so a bad
     * invocation is always a usage error, not an unrelated RESULT EIO. */
    if (!known_subcommand(argv[1])) {
        fprintf(stderr, "unknown subcommand: %s\n", argv[1]);
        return 2;
    }
    static uint8_t input[LS_MAX_EVENT_SIZE];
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
