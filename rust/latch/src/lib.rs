#![no_std]
// SPDX-License-Identifier: Apache-2.0
//! `no_std` Rust facade over the compact C Latch runtime. No allocation; no default dependencies.

pub mod capture;
pub mod ffi;
pub mod lep;
pub mod provisioning;
#[cfg(all(
    feature = "reviewed-crypto-provider",
    feature = "acknowledge-reviewed-not-audited"
))]
pub mod reviewed_crypto;
pub mod runtime;
pub mod secure_element;
pub mod security;
pub mod storage;
pub mod transport;

pub use ffi::{Identity, OpaqueContext, ResultCode, Severity};
pub use lep::{
    DecodeError, Envelope, ReplayWindow, Tlv, TlvIterator, VerifiedEnvelope, crc32, hkdf_label,
};

pub const LEP_HEADER_SIZE: usize = lep::LEP_HEADER_SIZE;
pub const LEP_VERSION_1: u8 = lep::LEP_VERSION_1;
pub const LEP_VERSION_2: u8 = lep::LEP_VERSION_2;
pub const LEP_MIN_SUPPORTED_VERSION: u8 = lep::LEP_MIN_SUPPORTED_VERSION;
pub const LEP_CURRENT_VERSION: u8 = lep::LEP_CURRENT_VERSION;
pub const ARCH_UNKNOWN: u8 = 0;
pub const ARCH_CORTEX_M: u8 = 1;
pub const ARCH_RISCV32: u8 = 2;
pub const ARCH_XTENSA: u8 = 3;
pub const ARCH_LINUX: u8 = 4;
pub const ARCH_RISCV64: u8 = 5;
pub const TLV_CPU64: u16 = 16;
pub const ENVELOPE_AUTHENTICATED: u8 = lep::ENVELOPE_AUTHENTICATED;
pub const ENVELOPE_ENCRYPTED: u8 = lep::ENVELOPE_ENCRYPTED;
pub const ENVELOPE_AEAD: u8 = lep::ENVELOPE_AEAD;
pub const ENVELOPE_TRUNCATED: u8 = lep::ENVELOPE_TRUNCATED;
pub const ENVELOPE_COMPRESSED: u8 = lep::ENVELOPE_COMPRESSED;
pub const ENVELOPE_KNOWN_FLAGS: u8 = lep::ENVELOPE_KNOWN_FLAGS;
pub const ENVELOPE_SECURITY_METADATA_SIZE: usize = lep::ENVELOPE_SECURITY_METADATA_SIZE;
pub const AEAD_TAG_SIZE: usize = lep::AEAD_TAG_SIZE;
pub const HMAC_SHA256_SIZE: usize = lep::HMAC_SHA256_SIZE;

pub use capture::{
    Span, boot_loop_detected, breadcrumb, build_id, capture, metric_i32, metric_u32,
};

pub fn boot() -> ResultCode {
    unsafe { ffi::ls_boot() }
}
pub fn flush() -> ResultCode {
    unsafe { ffi::ls_flush() }
}
