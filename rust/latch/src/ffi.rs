// SPDX-License-Identifier: Apache-2.0
#![allow(non_camel_case_types)]
//! Raw C FFI mirrors. Layout is a compatibility contract with `include/laststate/`.
use core::ffi::{c_char, c_void};

pub type ls_result_t = i32;
pub const LS_OK: ls_result_t = 0;
pub const LS_EINVAL: ls_result_t = -1;
pub const LS_ENOSPC: ls_result_t = -2;
pub const LS_EIO: ls_result_t = -3;
pub const LS_ECORRUPT: ls_result_t = -4;
pub const LS_EAGAIN: ls_result_t = -5;
pub const LS_ENOTSUP: ls_result_t = -6;
pub const LS_EBUSY: ls_result_t = -7;
pub const LS_EAUTH: ls_result_t = -8;
pub const LS_EOVERFLOW: ls_result_t = -9;

#[repr(i32)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ResultCode {
    Ok = 0,
    Invalid = -1,
    NoSpace = -2,
    Io = -3,
    Corrupt = -4,
    Again = -5,
    NotSupported = -6,
    Busy = -7,
    Auth = -8,
    Overflow = -9,
}

#[repr(i32)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Severity {
    Debug = 0,
    Info = 1,
    Warning = 2,
    Error = 3,
    Fatal = 4,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Identity {
    pub project_id: *const c_char,
    pub device_id: *const c_char,
    pub product: *const c_char,
    pub hardware_revision: *const c_char,
    pub bom_revision: *const c_char,
    pub manufacturing_batch: *const c_char,
    pub firmware_version: *const c_char,
    pub firmware_build_id: *const c_char,
    pub bootloader_version: *const c_char,
    pub git_commit: *const c_char,
    pub variant: *const c_char,
    pub architecture: *const c_char,
    pub rtos: *const c_char,
    pub region: *const c_char,
    pub device_group: *const c_char,
}

pub type OpaqueContext = *mut c_void;
pub type Architecture = i32;
pub type ResetReason = i32;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct ResetInfo {
    pub reason: ResetReason,
    pub raw_reason: u32,
    pub boot_count: u32,
    pub previous_uptime_ms: u32,
    pub expected: bool,
    pub crash_pending: bool,
    pub boot_loop: bool,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Platform {
    pub architecture: Architecture,
    pub rtos: *const c_char,
    pub region: *const c_char,
    pub device_group: *const c_char,
    pub timestamp_ms: Option<unsafe extern "C" fn(*mut c_void) -> u32>,
    pub timestamp_context: *mut c_void,
    pub reset: Option<unsafe extern "C" fn(*mut c_void)>,
    pub reset_context: *mut c_void,
    pub reset_info: Option<unsafe extern "C" fn(*mut c_void) -> ResetInfo>,
    pub reset_info_context: *mut c_void,
    pub enter_critical: Option<unsafe extern "C" fn(*mut c_void)>,
    pub leave_critical: Option<unsafe extern "C" fn(*mut c_void)>,
    pub critical_context: *mut c_void,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct StorageBackend {
    pub name: *const c_char,
    pub context: *mut c_void,
    pub capacity: usize,
    pub erase_size: usize,
    pub write_size: usize,
    pub read: Option<unsafe extern "C" fn(*mut c_void, usize, *mut c_void, usize) -> ResultCode>,
    pub write: Option<unsafe extern "C" fn(*mut c_void, usize, *const c_void, usize) -> ResultCode>,
    pub erase: Option<unsafe extern "C" fn(*mut c_void, usize, usize) -> ResultCode>,
    pub sync: Option<unsafe extern "C" fn(*mut c_void) -> ResultCode>,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct TransportFragment {
    pub event_id: u32,
    pub envelope_crc: u32,
    pub total_length: u32,
    pub offset: u32,
    pub fragment_capacity: u32,
    pub fragment_crc: u32,
    pub fragment_index: u16,
    pub fragment_count: u16,
    pub data: *const u8,
    pub length: usize,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct TransportBackend {
    pub name: *const c_char,
    pub priority: i32,
    pub available: Option<unsafe extern "C" fn(*mut c_void) -> bool>,
    pub send: Option<unsafe extern "C" fn(*mut c_void, *const u8, usize) -> ResultCode>,
    pub send_fragment: Option<
        unsafe extern "C" fn(*mut c_void, u32, u16, u16, *const u8, usize, u32) -> ResultCode,
    >,
    pub max_payload: Option<unsafe extern "C" fn(*mut c_void) -> usize>,
    pub context: *mut c_void,
    pub capabilities: u32,
    pub energy_cost: u16,
    pub monetary_cost: u16,
    pub send_fragment_v2:
        Option<unsafe extern "C" fn(*mut c_void, *const TransportFragment) -> ResultCode>,
    pub retry: Option<unsafe extern "C" fn(*mut c_void, u8, ResultCode) -> bool>,
    pub retry_limit: u8,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct QuickstartOptions {
    pub identity: *const Identity,
    pub platform: *const Platform,
    pub storage: *mut StorageBackend,
    pub transport: *mut TransportBackend,
    pub prepare_capture: bool,
}

#[repr(i32)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum DiagnosticCode {
    Ok = 0,
    MissingIdentity = 1,
    MissingTimestamp = 2,
    MissingReset = 3,
    MissingResetInfo = 4,
    MissingCritical = 5,
    MissingStorage = 6,
    MissingTransport = 7,
    StorageTooSmall = 8,
    InvalidBuildId = 9,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Diagnostic {
    pub code: DiagnosticCode,
    pub message: *const c_char,
}

pub type FaultKind = i32;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct ArchContext {
    pub architecture: Architecture,
    pub fault: FaultKind,
    pub registers: [u32; 32],
    pub r: [u32; 13],
    pub lr: u32,
    pub pc: u32,
    pub xpsr: u32,
    pub msp: u32,
    pub psp: u32,
    pub control: u32,
    pub primask: u32,
    pub basepri: u32,
    pub faultmask: u32,
    pub exc_return: u32,
    pub cfsr: u32,
    pub hfsr: u32,
    pub dfsr: u32,
    pub afsr: u32,
    pub mmfar: u32,
    pub bfar: u32,
    pub shcsr: u32,
    pub icsr: u32,
    pub vtor: u32,
    pub sfsr: u32,
    pub sfar: u32,
    pub s: [u32; 16],
    pub fpscr: u32,
    pub mcause: u32,
    pub mtval: u32,
    pub mstatus: u32,
    pub mepc: u32,
    pub exccause: u32,
    pub excvaddr: u32,
    pub ps: u32,
    pub sar: u32,
    pub fault_address: usize,
    pub signal_number: i32,
    pub has_fpu: bool,
    pub fpu_lazy: bool,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Riscv64Context {
    pub x: [u64; 32],
    pub mstatus: u64,
    pub mcause: u64,
    pub mtval: u64,
    pub mepc: u64,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct MinimalSnapshot {
    pub magic: u32,
    pub version: u32,
    pub pc: u32,
    pub lr: u32,
    pub msp: u32,
    pub psp: u32,
    pub cfsr: u32,
    pub hfsr: u32,
    pub build_hash: u32,
    pub crc: u32,
    pub fault: u32,
    pub flags: u32,
    pub exc_return: u32,
    pub xpsr: u32,
    pub fpscr: u32,
    pub emergency_stack_used: u32,
    pub fault_sequence: u32,
    pub extension_crc: u32,
    pub architecture: u32,
    pub registers: [u32; 16],
    pub ps: u32,
    pub sar: u32,
    pub exccause: u32,
    pub excvaddr: u32,
    pub context_crc: u32,
}

#[repr(i32)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PowerfailReason {
    None = 0,
    Brownout = 1,
    PowerLoss = 2,
    Pvd = 3,
}

#[repr(i32)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PowerfailTier {
    Ram = 0,
    BackupRam = 1,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct PowerfailSealInfo {
    pub reason: PowerfailReason,
    pub tier: PowerfailTier,
    pub vcap_mv: u16,
    pub boot_id: u32,
    pub fault: u32,
    pub sealed_ok: bool,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct SpoolStats {
    pub capacity: usize,
    pub committed: usize,
    pub reserved_critical: usize,
    pub reserved_emergency: usize,
    pub high_watermark: usize,
    pub dropped_records: u32,
    pub corrupt_records: u32,
    pub transport_failures: u32,
    pub retry_saturated: u32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct TransportReassembly {
    pub data: *mut u8,
    pub capacity: usize,
    pub received: *mut u8,
    pub received_capacity: usize,
    pub event_id: u32,
    pub envelope_crc: u32,
    pub total_length: u32,
    pub fragment_capacity: u32,
    pub fragment_count: u16,
    pub received_count: u16,
    pub active: bool,
    pub complete: bool,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct WideContextSnapshot {
    pub magic: u32,
    pub version: u32,
    pub architecture: u32,
    pub fault: u32,
    pub build_hash: u32,
    pub fault_sequence: u32,
    pub context: Riscv64Context,
    pub crc: u32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Config {
    pub identity: *const Identity,
    pub architecture: Architecture,
    pub rtos: *const c_char,
    pub region: *const c_char,
    pub device_group: *const c_char,
    pub timestamp_ms: Option<unsafe extern "C" fn(*mut c_void) -> u32>,
    pub timestamp_context: *mut c_void,
    pub reset: Option<unsafe extern "C" fn(*mut c_void)>,
    pub reset_context: *mut c_void,
    pub reset_info: Option<unsafe extern "C" fn(*mut c_void) -> ResetInfo>,
    pub reset_info_context: *mut c_void,
    pub enter_critical: Option<unsafe extern "C" fn(*mut c_void)>,
    pub leave_critical: Option<unsafe extern "C" fn(*mut c_void)>,
    pub critical_context: *mut c_void,
}

unsafe extern "C" {
    pub fn ls_boot() -> ResultCode;
    pub fn ls_flush() -> ResultCode;
    pub fn ls_breadcrumb(message: *const c_char);
    pub fn ls_metric_i32(name: *const c_char, value: i32);
    pub fn ls_metric_u32(name: *const c_char, value: u32);
    pub fn ls_capture_message(message: *const c_char, severity: Severity);
    pub fn ls_span_begin(id: u16) -> ResultCode;
    pub fn ls_span_end(id: u16) -> ResultCode;
    pub fn ls_boot_loop_detected() -> bool;
    pub fn ls_build_id() -> *const c_char;
    pub fn ls_init(config: *const Config) -> ResultCode;
    pub fn ls_default_config(
        config: *mut Config,
        identity: *const Identity,
        platform: *const Platform,
    ) -> ResultCode;
    pub fn ls_config_validate(
        config: *const Config,
        out: *mut Diagnostic,
        capacity: usize,
    ) -> usize;
    pub fn ls_diagnose(out: *mut Diagnostic, capacity: usize) -> usize;
    pub fn ls_storage_register(backend: *mut StorageBackend);
    pub fn ls_transport_register(backend: *mut TransportBackend);
    pub fn ls_transport_unregister(backend: *mut TransportBackend);
    pub fn ls_transport_clear();
    pub fn ls_transport_select(priority: i32, event_size: usize) -> *mut TransportBackend;
    pub fn ls_transport_can_send(transport: *const TransportBackend, event_size: usize) -> bool;
    pub fn ls_transport_result_is_retryable(result: ResultCode) -> bool;
    pub fn ls_transport_send(
        transport: *mut TransportBackend,
        event_id: u32,
        data: *const u8,
        length: usize,
    ) -> ResultCode;
    pub fn ls_quickstart(options: *const QuickstartOptions) -> ResultCode;
    pub fn ls_capture_error(error: *const c_void);
    pub fn ls_capture_cpu_context(context: *const ArchContext) -> ResultCode;
    pub fn ls_previous_boot_crashed() -> bool;
    pub fn ls_get_reset_info() -> ResetInfo;
    pub fn ls_uptime_ms() -> u32;
    pub fn ls_capture_minimal_prepare();
    pub fn ls_capture_minimal(context: *const ArchContext) -> ResultCode;
    pub fn ls_capture_minimal_context_fault(context: *const c_void);
    pub fn ls_capture_minimal_fault(
        pc: u32,
        lr: u32,
        msp: u32,
        psp: u32,
        cfsr: u32,
        hfsr: u32,
        fault: FaultKind,
        exc_return: u32,
        xpsr: u32,
        fpscr: u32,
        flags: u32,
        emergency_stack_used: u32,
        fault_sequence: u32,
    );
    pub fn ls_capture_minimal_riscv64_fault(
        registers: *const u64,
        mstatus: u64,
        mcause: u64,
        mtval: u64,
        mepc: u64,
    );
    pub fn ls_capture_minimal_recover() -> ResultCode;
    pub fn ls_minimal_snapshot_read(snapshot: *mut MinimalSnapshot) -> bool;
    pub fn ls_minimal_snapshot_clear();
    pub fn ls_wide_context_snapshot_read(snapshot: *mut WideContextSnapshot) -> bool;
    pub fn ls_transport_reassembly_init(
        reassembly: *mut TransportReassembly,
        data: *mut u8,
        capacity: usize,
        received: *mut u8,
        received_capacity: usize,
    );
    pub fn ls_transport_reassembly_reset(reassembly: *mut TransportReassembly);
    pub fn ls_transport_reassembly_push(
        reassembly: *mut TransportReassembly,
        fragment: *const TransportFragment,
        envelope_length: *mut usize,
    ) -> ResultCode;
    pub fn ls_spool_get_stats(stats: *mut SpoolStats) -> ResultCode;
    pub fn ls_powerfail_install_backup(ram: *mut u8, size: usize);
    pub fn ls_powerfail_seal(reason: PowerfailReason, vcap_mv: u16);
    pub fn ls_powerfail_last_seal() -> PowerfailSealInfo;
    pub fn ls_powerfail_sealed_read(out: *mut PowerfailSealInfo) -> bool;
    pub fn ls_powerfail_sealed_clear();
    pub fn ls_powerfail_recover() -> ResultCode;
    pub fn ls_ota_stage_candidate(
        backend: *const c_void,
        version_counter: u32,
        signing_key_id: u32,
        image: *const u8,
        image_length: usize,
        signature: *const u8,
        signature_length: usize,
    ) -> ResultCode;
    pub fn ls_ota_confirm_running(backend: *const c_void, version_counter: u32) -> ResultCode;
    pub fn ls_ota_request_rollback(backend: *const c_void, failed_version: u32) -> ResultCode;
    pub fn ls_envelope_validate(
        data: *const u8,
        length: usize,
        info_out: *mut c_void,
    ) -> ResultCode;
    pub fn ls_envelope_verify_auth(data: *const u8, length: usize) -> ResultCode;
    pub fn ls_envelope_decrypt_payload(
        data: *const u8,
        length: usize,
        plaintext: *mut u8,
        capacity: usize,
        plaintext_length: *mut usize,
    ) -> ResultCode;
    pub fn ls_envelope_visit_secure_replay(
        data: *const u8,
        length: usize,
        replay: *mut c_void,
        workspace: *mut u8,
        workspace_size: usize,
        visitor: Option<unsafe extern "C" fn(*mut c_void, u16, *const u8, u16) -> ResultCode>,
        context: *mut c_void,
    ) -> ResultCode;
    pub fn ls_replay_accept(sequence: u32) -> bool;
    pub fn ls_security_set_key(key: *const u8, length: usize) -> ResultCode;
    pub fn ls_security_clear_key();
    pub fn ls_security_set_policy(policy: *const c_void) -> ResultCode;
    pub fn ls_security_set_entropy_provider(provider: *const c_void) -> ResultCode;
    pub fn ls_security_clear_entropy_provider();
    pub fn ls_security_entropy_provider_ready() -> bool;
    pub fn ls_security_set_crypto_provider(provider: *const c_void) -> ResultCode;
    pub fn ls_security_clear_crypto_provider();
    pub fn ls_security_crypto_provider_ready() -> bool;
    pub fn ls_security_set_pq_provider(provider: *const c_void) -> ResultCode;
    pub fn ls_security_clear_pq_provider();
    pub fn ls_security_pq_provider_ready() -> bool;
    pub fn ls_security_random(output: *mut u8, length: usize) -> ResultCode;
    pub fn ls_secure_zero(data: *mut c_void, length: usize);
    pub fn ls_secure_storage_sealed_size(logical_capacity: usize) -> usize;
    pub fn ls_secure_storage_init(
        secure: *mut c_void,
        storage: *mut StorageBackend,
        workspace: *mut u8,
        workspace_size: usize,
        logical_capacity: usize,
        key: *const u8,
        key_id: u32,
        random: Option<unsafe extern "C" fn(*mut c_void, *mut u8, usize) -> ResultCode>,
        random_context: *mut c_void,
    ) -> ResultCode;
    pub fn ls_secure_storage_destroy(secure: *mut c_void);
    pub fn ls_secure_storage_rotate_key(
        secure: *mut c_void,
        new_key: *const u8,
        new_key_id: u32,
    ) -> ResultCode;
    pub fn ls_libsodium_set_crypto_provider() -> ResultCode;
    pub fn ls_libsodium_set_entropy_provider() -> ResultCode;
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::mem::{align_of, size_of};

    #[test]
    fn layout_matches_c_contracts() {
        assert_eq!(size_of::<ls_result_t>(), 4);
        assert_eq!(size_of::<ResultCode>(), 4);
        assert_eq!(size_of::<Severity>(), 4);
        assert_eq!(size_of::<i32>(), 4);
        assert_eq!(size_of::<usize>(), size_of::<*const u8>());
        assert_eq!(
            size_of::<Option<unsafe extern "C" fn()>>(),
            size_of::<usize>()
        );
        assert_eq!(size_of::<*const c_char>(), size_of::<usize>());
        assert_eq!(align_of::<ResultCode>(), align_of::<i32>());
    }

    #[test]
    fn ten_original_externs_kept() {
        // Compile-time presence smoke: these symbols exist in ffi.
        let _ = ls_boot as unsafe extern "C" fn() -> ResultCode;
        let _ = ls_flush as unsafe extern "C" fn() -> ResultCode;
        let _ = ls_breadcrumb as unsafe extern "C" fn(*const c_char);
        let _ = ls_metric_i32 as unsafe extern "C" fn(*const c_char, i32);
        let _ = ls_metric_u32 as unsafe extern "C" fn(*const c_char, u32);
        let _ = ls_capture_message as unsafe extern "C" fn(*const c_char, Severity);
        let _ = ls_span_begin as unsafe extern "C" fn(u16) -> ResultCode;
        let _ = ls_span_end as unsafe extern "C" fn(u16) -> ResultCode;
        let _ = ls_boot_loop_detected as unsafe extern "C" fn() -> bool;
        let _ = ls_build_id as unsafe extern "C" fn() -> *const c_char;
    }
}
