// SPDX-License-Identifier: Apache-2.0
//! Secure-element adapter contract. No fallback PRNG; no raw key in safe API.
use crate::ffi::ResultCode;
use core::ffi::c_void;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct SecureElement {
    pub context: *mut c_void,
    pub random: Option<unsafe extern "C" fn(*mut c_void, *mut u8, usize) -> ResultCode>,
    pub sign_sha256: Option<unsafe extern "C" fn(*mut c_void, *const u8, *mut u8) -> ResultCode>,
    pub read_certificate:
        Option<unsafe extern "C" fn(*mut c_void, *mut u8, usize, *mut usize) -> ResultCode>,
    pub derive_key:
        Option<unsafe extern "C" fn(*mut c_void, u32, *const u8, usize, *mut u8) -> ResultCode>,
    pub destroy_key: Option<unsafe extern "C" fn(*mut c_void, u32) -> ResultCode>,
}

unsafe extern "C" {
    fn ls_secure_element_validate(element: *const SecureElement) -> ResultCode;
    fn ls_secure_element_random(context: *mut c_void, output: *mut u8, length: usize)
    -> ResultCode;
    fn ls_secure_element_sign(
        element: *const SecureElement,
        digest: *const u8,
        signature: *mut u8,
    ) -> ResultCode;
    fn ls_secure_element_certificate(
        element: *const SecureElement,
        output: *mut u8,
        capacity: usize,
        length: *mut usize,
    ) -> ResultCode;
    fn ls_secure_element_derive(
        element: *const SecureElement,
        key_id: u32,
        context_data: *const u8,
        context_length: usize,
        output: *mut u8,
    ) -> ResultCode;
    fn ls_secure_element_destroy_key(element: *const SecureElement, key_id: u32) -> ResultCode;
}

impl SecureElement {
    pub fn validate(&self) -> ResultCode {
        unsafe { ls_secure_element_validate(self) }
    }

    pub fn random(&self, output: &mut [u8]) -> ResultCode {
        unsafe { ls_secure_element_random(self.context, output.as_mut_ptr(), output.len()) }
    }

    pub fn sign_sha256(&self, digest: &[u8; 32], signature: &mut [u8; 64]) -> ResultCode {
        unsafe { ls_secure_element_sign(self, digest.as_ptr(), signature.as_mut_ptr()) }
    }

    pub fn certificate(&self, output: &mut [u8], length: &mut usize) -> ResultCode {
        unsafe { ls_secure_element_certificate(self, output.as_mut_ptr(), output.len(), length) }
    }

    /// # Safety
    /// `output` receives key material; caller must not expose it and must zeroize it.
    pub unsafe fn derive_key(
        &self,
        key_id: u32,
        context_data: &[u8],
        output: &mut [u8; 32],
    ) -> ResultCode {
        unsafe {
            ls_secure_element_derive(
                self,
                key_id,
                context_data.as_ptr(),
                context_data.len(),
                output.as_mut_ptr(),
            )
        }
    }

    pub fn destroy_key(&self, key_id: u32) -> ResultCode {
        unsafe { ls_secure_element_destroy_key(self, key_id) }
    }
}
