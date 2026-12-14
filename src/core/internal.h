// SPDX-License-Identifier: Apache-2.0
// Copyright 2024-2026 LastState Contributors
// src/core/internal.h
//
// Internal runtime header shared by src/. Not installed; declares
// the runtime singleton, internal macros, and prototypes used
// across capture, envelope, storage, and transport.
//
// Heap-free, bounded, deterministic.

#ifndef LS_INTERNAL_H
#define LS_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "laststate/latch.h"
#include "laststate/powerfail.h"

/* Bounded nonce history. A period-2 RNG (A,B,A,B) evades a single "last nonce"
 * guard; the ring keeps the most recent values without allocation. */
#define LS_NONCE_HISTORY_DEPTH 8u

typedef struct {
    uint32_t at_ms;
    uint16_t message_id;
    uint8_t severity, value_count;
    uint32_t category_hash, message_hash;
#if LS_STORE_STRINGS
    char category[LS_BREADCRUMB_CATEGORY_MAX];
    char message[LS_BREADCRUMB_MESSAGE_MAX];
#endif
    ls_breadcrumb_kv_t values[LS_BREADCRUMB_KV_MAX];
} ls_breadcrumb_record_t;

typedef struct {
    uint32_t name_hash;
#if LS_STORE_STRINGS
    char name[LS_METRIC_NAME_MAX];
#endif
    int32_t value, previous, minimum, maximum;
    int64_t sum;
    uint32_t count;
    int32_t window[LS_METRIC_WINDOW_SIZE];
    uint8_t window_next, window_count, type;
} ls_metric_record_t;

typedef struct {
    char name[LS_BREADCRUMB_CATEGORY_MAX];
    uint32_t deadline_ms, last_touch_ms, misses, max_lateness_ms;
    bool expired;
} ls_health_record_t;
typedef struct {
    uint16_t id;
    uint32_t started_ms, elapsed_ms;
    bool active;
} ls_span_record_t;
typedef struct {
    const uint8_t *address;
    size_t length;
    ls_redaction_mode_t mode;
} ls_redaction_t;
typedef struct {
    const char *expression, *file, *message;
    int32_t line;
} ls_assert_info_t;
typedef struct {
    uint16_t message_id, format_id;
    uint8_t argument_count;
    uint32_t arguments[LS_LOG_ARG_MAX];
} ls_log_info_t;
typedef struct {
    uint32_t domain_hash;
    uint16_t sampling_permyriad, rate_maximum, rate_count;
    uint32_t rate_period_ms, window_started_ms, seen;
} ls_policy_record_t;
typedef struct {
    uint32_t fingerprint, count, first_seen_ms, last_seen_ms;
} ls_dedup_record_t;

typedef struct {
    ls_event_type_t type;
    ls_priority_t priority;
    uint32_t timestamp_ms, fingerprint;
    const char *domain;
    int32_t code;
    ls_severity_t severity;
    const char *message;
    const ls_arch_context_t *cpu;
    /* Optional full-width state for LEP's additive CPU64 TLV. It is used
       only while a
     * normal-runtime event is being encoded. */
    const ls_riscv64_context_t *riscv64;
    const ls_assert_info_t *assertion;
    const ls_peripheral_fault_t *peripheral;
    const ls_log_info_t *log;
    ls_capture_level_t capture_level;
    uint32_t repeat_count, first_seen_ms, last_seen_ms;
} ls_event_t;

typedef struct {
    uint8_t *data;
    size_t capacity, length;
} ls_writer_t;

typedef struct {
    uint32_t magic, version, boot_count, previous_uptime_ms;
    uint32_t consecutive_failures, first_failure_ms, last_sequence;
    uint32_t pending_crash_id, release_hash;
    uint8_t crash_pending, expected_reset, boot_successful, release_state;
    uint32_t update_version_floor, update_pending_version, update_image_fingerprint;
    uint32_t update_signing_key_id, update_rollback_count;
    uint8_t update_state;
    uint8_t update_reserved[3];
    uint32_t provision_key_id, provision_pending_key_id, provision_generation;
    uint32_t provision_monotonic_counter;
    uint8_t provision_state;
    uint8_t provision_reserved[3];
    uint32_t crc;
} ls_persistent_boot_t;

typedef struct {
    ls_config_t config;
    bool initialized, capturing, previous_crashed, boot_loop, safe_mode;
    uint32_t boot_started_ms, sequence, boot_count;
    ls_reset_info_t reset_info;
    ls_persistent_boot_t persistent;
    ls_storage_backend_t *storage;
    ls_transport_backend_t *transports[LS_MAX_TRANSPORTS];
    size_t transport_count;
    ls_breadcrumb_record_t breadcrumbs[LS_BREADCRUMB_CAPACITY];
    size_t breadcrumb_next, breadcrumb_count;
    ls_severity_t breadcrumb_min_level;
    ls_breadcrumb_policy_t breadcrumb_policy;
    ls_metric_record_t metrics[LS_METRIC_CAPACITY];
    size_t metric_count;
    ls_power_sample_t power_samples[LS_POWER_SAMPLE_CAPACITY];
    size_t power_next, power_count;
    ls_health_record_t health[LS_HEALTH_CAPACITY];
    size_t health_count;
    char active_task[LS_BREADCRUMB_CATEGORY_MAX];
    uint32_t watchdog_last_feed;
    uint16_t watchdog_checkpoint;
    ls_span_record_t spans[LS_SPAN_CAPACITY];
    ls_dump_region_t dump_regions[LS_MAX_DUMP_REGIONS];
    size_t dump_region_count;
    ls_redaction_t redactions[LS_MAX_REDACTIONS];
    size_t redaction_count;
    const uint8_t *stack_lower, *stack_upper;
    ls_heap_stats_t heap_stats;
    ls_assert_policy_t assert_policy;
    ls_assert_callback_t assert_callback;
    ls_log_stream_fn log_stream;
    void *log_stream_context;
    ls_severity_t log_min_level;
    ls_policy_record_t policies[LS_POLICY_CAPACITY];
    size_t policy_count;
    ls_dedup_record_t dedup[LS_DEDUP_CAPACITY];
    size_t dedup_count, dedup_next;
    uint32_t random_state;
    uint8_t security_key[LS_SECURITY_KEY_SIZE];
    size_t security_key_length;
    ls_security_policy_t security_policy;
    ls_crypto_random_fn crypto_random;
    void *crypto_random_context;
    ls_crypto_entropy_provider_t entropy_provider;
    bool has_entropy_provider;
    ls_crypto_provider_t crypto_provider;
    bool has_crypto_provider;
    ls_crypto_pq_provider_t pq_provider;
    bool has_pq_provider;
    uint8_t envelope_nonce_history[LS_NONCE_HISTORY_DEPTH][LS_XCHACHA20_NONCE_SIZE];
    size_t envelope_nonce_count;
    size_t envelope_nonce_next;
    uint32_t replay_highest;
    uint64_t replay_bitmap;
    size_t spool_high_watermark;
    uint32_t spool_dropped_records;
    uint32_t spool_corrupt_records;
    uint32_t spool_transport_failures;
    uint32_t spool_retry_saturated;
    ls_mission_context_t mission;
    ls_time_sync_state_t time_sync;
    ls_environment_summary_t environment;
    ls_supervisor_config_t supervisor_config;
    ls_supervisor_status_t supervisor_status;
    ls_selftest_case_t selftests[LS_SELFTEST_CAPACITY];
    size_t selftest_count;
    ls_fault_injection_state_t fault_injections[LS_FAULT_INJECTION_CAPACITY];
    bool fault_injection_active;
    ls_powerfail_seal_info_t powerfail_last;
    bool powerfail_last_valid;
} ls_runtime_t;
extern ls_runtime_t ls_runtime;

void *ls_memcpy(void *destination, const void *source, size_t length);
void *ls_memset(void *destination, int value, size_t length);
int ls_memcmp(const void *left, const void *right, size_t length);
size_t ls_string_length(const char *text);
uint32_t ls_crc32(const void *data, size_t length);
uint32_t ls_hash_string(const char *text);
void ls_copy_string(char *dst, size_t size, const char *src);
ls_result_t ls_writer_write(ls_writer_t *writer, const void *data, size_t size);
ls_result_t ls_writer_u8(ls_writer_t *writer, uint8_t value);
ls_result_t ls_writer_u16(ls_writer_t *writer, uint16_t value);
ls_result_t ls_writer_u32(ls_writer_t *writer, uint32_t value);
ls_result_t ls_writer_u64(ls_writer_t *writer, uint64_t value);
ls_result_t ls_writer_tlv(ls_writer_t *writer, uint16_t type, const void *value, uint16_t length);
ls_result_t ls_envelope_encode(const ls_event_t *event, uint8_t *out, size_t capacity,
                               uint32_t sequence, size_t *length);
ls_result_t ls_spool_init(void);
ls_result_t ls_spool_append(const uint8_t *data, size_t length, ls_priority_t priority);
ls_result_t ls_spool_flush(void);
size_t ls_spool_storage_size(void);
ls_result_t ls_boot_state_load(void);
ls_result_t ls_boot_state_save(void);
void ls_boot_state_mark_crash(uint32_t event_id);
ls_result_t ls_capture_event(const ls_event_t *event);
bool ls_minimal_snapshot_validate(ls_minimal_snapshot_t *snapshot);
bool ls_policy_apply(ls_event_t *event);
ls_redaction_mode_t ls_redaction_for(const void *address, size_t length, bool *matched);
void ls_enter_critical(void);
void ls_leave_critical(void);
ls_result_t ls_crypto_hkdf_sha256(const uint8_t *salt, size_t salt_length, const uint8_t *ikm,
                                  size_t ikm_length, const uint8_t *info, size_t info_length,
                                  uint8_t *output, size_t output_length);
ls_result_t ls_crypto_xchacha20_poly1305_encrypt(const uint8_t key[32], const uint8_t nonce[24],
                                                 const uint8_t *aad, size_t aad_length,
                                                 const uint8_t *plaintext, uint8_t *ciphertext,
                                                 size_t length, uint8_t tag[16]);
ls_result_t ls_crypto_xchacha20_poly1305_decrypt(const uint8_t key[32], const uint8_t nonce[24],
                                                 const uint8_t *aad, size_t aad_length,
                                                 const uint8_t *ciphertext, uint8_t *plaintext,
                                                 size_t length, const uint8_t tag[16]);
#endif
