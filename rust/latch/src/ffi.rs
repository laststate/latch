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
    pub fn ls_init(config: *const c_void) -> ResultCode;
    pub fn ls_default_config(
        config: *mut Config,
        identity: *const Identity,
        platform: *const Platform,
    ) -> ResultCode;
    pub fn ls_quickstart(options: *const c_void) -> ResultCode;
    pub fn ls_config_validate(config: *const Config, out: *mut c_void, capacity: usize) -> usize;
    pub fn ls_diagnose(out: *mut c_void, capacity: usize) -> usize;
    pub fn ls_storage_register(backend: *mut c_void);
    pub fn ls_transport_register(backend: *mut c_void);
    pub fn ls_transport_unregister(backend: *mut c_void);
    pub fn ls_capture_minimal_context_fault(context: *const c_void);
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
    pub fn ls_security_random(output: *mut u8, length: usize) -> ResultCode;
    pub fn ls_secure_zero(data: *mut c_void, length: usize);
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
