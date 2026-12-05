// SPDX-License-Identifier: Apache-2.0
//! Caller-owned storage backend boundary.
use crate::ffi::{self, ResultCode};

/// Storage backend trait. Implementations must not re-enter Latch from callbacks.
pub trait StorageBackend {
    fn required_size(&self) -> usize;
    fn read(&mut self, address: usize, output: &mut [u8]) -> Result<(), ResultCode>;
    fn write(&mut self, address: usize, data: &[u8]) -> Result<(), ResultCode>;
    fn erase(&mut self, address: usize, length: usize) -> Result<(), ResultCode>;
    fn sync(&mut self) -> Result<(), ResultCode>;
}

/// Raw registration.
///
/// # Safety
/// `backend` must point to a valid C `ls_storage_backend_t` that outlives Latch
/// and is not moved; no C registration guard exists for storage.
pub unsafe fn register_storage_raw(backend: *mut ffi::StorageBackend) {
    unsafe { ffi::ls_storage_register(backend) }
}
