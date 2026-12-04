// SPDX-License-Identifier: Apache-2.0
//! Caller-owned transport backend boundary with explicit unregister.
use crate::ffi::{self, ResultCode};
use core::ffi::c_void;

pub trait TransportBackend {
    fn send(&mut self, data: &[u8]) -> Result<(), ResultCode>;
    fn can_send(&self, length: usize) -> bool;
}

/// Guard that unregisters a raw transport on drop. Constructed only by unsafe raw API.
pub struct RegistrationGuard {
    backend: *mut c_void,
    active: bool,
}

impl RegistrationGuard {
    pub fn dismiss(mut self) {
        self.active = false;
    }
}

impl Drop for RegistrationGuard {
    fn drop(&mut self) {
        if self.active && !self.backend.is_null() {
            unsafe { ffi::ls_transport_unregister(self.backend); }
            self.active = false;
        }
    }
}

/// Raw registration. # Safety: `backend` must point to a valid C `ls_transport_backend_t`
/// that outlives Latch and is not moved while registered; callbacks must not re-enter.
pub unsafe fn register_transport_raw(backend: *mut c_void) -> Result<RegistrationGuard, ResultCode> {
    let result = ffi::ls_transport_register(backend);
    if result == ResultCode::Ok {
        Ok(RegistrationGuard { backend, active: true })
    } else {
        Err(result)
    }
}
