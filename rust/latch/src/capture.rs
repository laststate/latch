// SPDX-License-Identifier: Apache-2.0
//! Normal-runtime capture helpers. Fault/ISR-only paths are in `fault`.
use crate::ffi::{self, ResultCode, Severity};
use core::ffi::CStr;

pub fn breadcrumb(message: &CStr) {
    unsafe { ffi::ls_breadcrumb(message.as_ptr()) }
}

pub fn metric_i32(name: &CStr, value: i32) {
    unsafe { ffi::ls_metric_i32(name.as_ptr(), value) }
}

pub fn metric_u32(name: &CStr, value: u32) {
    unsafe { ffi::ls_metric_u32(name.as_ptr(), value) }
}

pub fn capture(message: &CStr, severity: Severity) {
    unsafe { ffi::ls_capture_message(message.as_ptr(), severity) }
}

pub fn boot_loop_detected() -> bool {
    unsafe { ffi::ls_boot_loop_detected() }
}

pub fn build_id() -> &'static CStr {
    unsafe { CStr::from_ptr(ffi::ls_build_id()) }
}

pub struct Span {
    id: u16,
    active: bool,
}

impl Span {
    pub fn begin(id: u16) -> Self {
        let active = unsafe { ffi::ls_span_begin(id) == ResultCode::Ok };
        Self { id, active }
    }
    pub fn finish(mut self) -> ResultCode {
        self.active = false;
        unsafe { ffi::ls_span_end(self.id) }
    }
}

impl Drop for Span {
    fn drop(&mut self) {
        if self.active {
            let _ = unsafe { ffi::ls_span_end(self.id) };
        }
    }
}

/// Fault/ISR-only writers. C emergency-stack and bounded-buffer invariants apply.
pub mod fault {
    /// # Safety: caller must guarantee C `ls_capture_minimal_fault` preconditions
    /// (emergency stack, bounded retained region, no callbacks). Not wrapped safe.
    pub unsafe fn capture_minimal_fault() {
        // Requires an FFI binding added with the C layout mirror; intentionally
        // not a safe convenience. Kept `unsafe` and empty to avoid inventing API.
    }
}
