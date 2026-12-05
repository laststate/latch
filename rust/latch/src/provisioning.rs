// SPDX-License-Identifier: Apache-2.0
//! Provisioning lifecycle. Keys are referenced by key ID, not raw key bytes.
use crate::ffi::ResultCode;
use core::ffi::c_void;

pub type KeyId = u32;

#[repr(i32)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ProvisioningStateCode {
    Unprovisioned = 0,
    Active = 1,
    Rotating = 2,
    Revoked = 3,
    Decommissioned = 4,
    Decommissioning = 5,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct ProvisioningState {
    pub state: ProvisioningStateCode,
    pub key_id: KeyId,
    pub pending_key_id: KeyId,
    pub generation: u32,
    pub monotonic_counter: u32,
}

unsafe extern "C" {
    fn ls_provisioning_get_state() -> ProvisioningState;
    fn ls_provisioning_activate(key_id: KeyId, monotonic_counter: u32) -> ResultCode;
    fn ls_provisioning_begin_rotation(new_key_id: KeyId, monotonic_counter: u32) -> ResultCode;
    fn ls_provisioning_commit_rotation() -> ResultCode;
    fn ls_provisioning_revoke() -> ResultCode;
    fn ls_provisioning_decommission() -> ResultCode;
    fn ls_provisioning_decommission_secure(element: *const c_void) -> ResultCode;
    fn ls_provisioning_attest(
        element: *const c_void,
        challenge: *const u8,
        challenge_length: usize,
        digest: *mut u8,
        signature: *mut u8,
    ) -> ResultCode;
}

pub struct Provisioning;

impl Provisioning {
    pub fn state() -> ProvisioningState {
        unsafe { ls_provisioning_get_state() }
    }

    pub fn activate(key_id: KeyId, monotonic_counter: u32) -> ResultCode {
        unsafe { ls_provisioning_activate(key_id, monotonic_counter) }
    }

    pub fn begin_rotation(new_key_id: KeyId, monotonic_counter: u32) -> ResultCode {
        unsafe { ls_provisioning_begin_rotation(new_key_id, monotonic_counter) }
    }

    pub fn commit_rotation() -> ResultCode {
        unsafe { ls_provisioning_commit_rotation() }
    }

    pub fn revoke() -> ResultCode {
        unsafe { ls_provisioning_revoke() }
    }

    pub fn decommission() -> ResultCode {
        unsafe { ls_provisioning_decommission() }
    }

    /// # Safety
    /// `element` must point to a valid `ls_secure_element_t`.
    pub unsafe fn decommission_secure(element: *const c_void) -> ResultCode {
        unsafe { ls_provisioning_decommission_secure(element) }
    }

    /// # Safety
    /// `element` must point to a valid `ls_secure_element_t`.
    pub unsafe fn attest(
        element: *const c_void,
        challenge: &[u8],
        digest: &mut [u8; 32],
        signature: &mut [u8; 64],
    ) -> ResultCode {
        unsafe {
            ls_provisioning_attest(
                element,
                challenge.as_ptr(),
                challenge.len(),
                digest.as_mut_ptr(),
                signature.as_mut_ptr(),
            )
        }
    }
}
