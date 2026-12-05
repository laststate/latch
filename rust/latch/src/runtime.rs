// SPDX-License-Identifier: Apache-2.0
//! Safe runtime facade over `ls_init`/`ls_boot`/`ls_flush`.
use crate::ffi::{self, Identity, ResultCode};
use core::ffi::c_void;
use core::marker::PhantomData;

/// Raw C config pointer kept explicit; layout is owned by `include/laststate/`.
pub struct Config<'a> {
    raw: *const c_void,
    _identity: PhantomData<&'a Identity>,
}

impl<'a> Config<'a> {
    /// # Safety
    /// `raw` must point to a valid `ls_config_t` whose identity and backends
    /// outlive the runtime and are not mutated while registered.
    pub unsafe fn from_raw(raw: *const c_void, identity: &'a Identity) -> Self {
        let _ = identity;
        Self {
            raw,
            _identity: PhantomData,
        }
    }
}

pub struct Runtime<'a> {
    _identity: PhantomData<&'a Identity>,
    _not_send_sync: PhantomData<*mut ()>,
}

impl<'a> Runtime<'a> {
    pub fn init(config: &Config<'a>) -> Result<Self, ResultCode> {
        let result = unsafe { ffi::ls_init(config.raw.cast::<ffi::Config>()) };
        if result == ResultCode::Ok {
            Ok(Self {
                _identity: PhantomData,
                _not_send_sync: PhantomData,
            })
        } else {
            Err(result)
        }
    }

    pub fn boot(&self) -> ResultCode {
        unsafe { ffi::ls_boot() }
    }

    pub fn flush(&self) -> ResultCode {
        unsafe { ffi::ls_flush() }
    }

    pub fn diagnose(&self) -> usize {
        unsafe { ffi::ls_diagnose(core::ptr::null_mut(), 0) }
    }
}
