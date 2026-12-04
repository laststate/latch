// SPDX-License-Identifier: Apache-2.0
//! Optional RustCrypto provider. NOT formally audited. Requires two explicit opt-ins.
//! Rejected by the C commercial profile (`LS_REQUIRE_EXTERNAL_CRYPTO_PROVIDER`).
#![cfg(all(
    feature = "reviewed-crypto-provider",
    feature = "acknowledge-reviewed-not-audited"
))]

extern crate alloc;

use crate::ffi::{self, ResultCode};
use crate::security::{CryptoAssurance, CryptoProvider, Security};
use aead::{AeadInPlace, KeyInit};
use alloc::vec;
use chacha20poly1305::XChaCha20Poly1305;
use core::ffi::c_void;
use hkdf::Hkdf;
use sha2::Sha256;

const TAG_SIZE: usize = 16;

unsafe extern "C" fn hkdf_sha256(
    _context: *mut c_void,
    salt: *const u8,
    salt_length: usize,
    ikm: *const u8,
    ikm_length: usize,
    info: *const u8,
    info_length: usize,
    output: *mut u8,
    output_length: usize,
) -> ResultCode {
    if (salt.is_null() && salt_length != 0)
        || (ikm.is_null() && ikm_length != 0)
        || (info.is_null() && info_length != 0)
        || (output.is_null() && output_length != 0)
    {
        return ResultCode::Invalid;
    }
    let salt_slice = if salt_length == 0 {
        &[][..]
    } else {
        unsafe { core::slice::from_raw_parts(salt, salt_length) }
    };
    let ikm_slice = if ikm_length == 0 {
        &[][..]
    } else {
        unsafe { core::slice::from_raw_parts(ikm, ikm_length) }
    };
    let info_slice = if info_length == 0 {
        &[][..]
    } else {
        unsafe { core::slice::from_raw_parts(info, info_length) }
    };
    let hkdf = Hkdf::<Sha256>::new(
        if salt_slice.is_empty() {
            None
        } else {
            Some(salt_slice)
        },
        ikm_slice,
    );
    let mut okm = vec![0u8; output_length];
    if hkdf.expand(info_slice, &mut okm).is_err() {
        return ResultCode::Auth;
    }
    if output_length != 0 {
        unsafe {
            core::ptr::copy_nonoverlapping(okm.as_ptr(), output, output_length);
        }
    }
    ResultCode::Ok
}

fn read_key(key: *const u8) -> [u8; 32] {
    let mut out = [0u8; 32];
    if !key.is_null() {
        unsafe {
            core::ptr::copy_nonoverlapping(key, out.as_mut_ptr(), 32);
        }
    }
    out
}

fn read_nonce(nonce: *const u8) -> [u8; 24] {
    let mut out = [0u8; 24];
    if !nonce.is_null() {
        unsafe {
            core::ptr::copy_nonoverlapping(nonce, out.as_mut_ptr(), 24);
        }
    }
    out
}

fn read_tag(tag: *const u8) -> [u8; TAG_SIZE] {
    let mut out = [0u8; TAG_SIZE];
    if !tag.is_null() {
        unsafe {
            core::ptr::copy_nonoverlapping(tag, out.as_mut_ptr(), TAG_SIZE);
        }
    }
    out
}

unsafe extern "C" fn xchacha_encrypt(
    _context: *mut c_void,
    key: *const u8,
    nonce: *const u8,
    aad: *const u8,
    aad_length: usize,
    plaintext: *const u8,
    ciphertext: *mut u8,
    length: usize,
    tag: *mut u8,
) -> ResultCode {
    if key.is_null()
        || nonce.is_null()
        || (aad.is_null() && aad_length != 0)
        || (plaintext.is_null() && length != 0)
        || ciphertext.is_null()
        || tag.is_null()
    {
        return ResultCode::Invalid;
    }
    let key = read_key(key);
    let nonce = read_nonce(nonce);
    let aad = if aad_length == 0 {
        &[][..]
    } else {
        unsafe { core::slice::from_raw_parts(aad, aad_length) }
    };
    let pt = if length == 0 {
        &[][..]
    } else {
        unsafe { core::slice::from_raw_parts(plaintext, length) }
    };
    let mut buf = vec![0u8; length];
    buf.copy_from_slice(pt);
    let aead = XChaCha20Poly1305::new((&key).into());
    let n = aead::Nonce::<XChaCha20Poly1305>::from(nonce);
    let tag_out = match aead.encrypt_in_place_detached(&n, aad, &mut buf) {
        Ok(t) => t,
        Err(_) => return ResultCode::Auth,
    };
    if length != 0 {
        unsafe {
            core::ptr::copy_nonoverlapping(buf.as_ptr(), ciphertext, length);
        }
    }
    unsafe {
        core::ptr::copy_nonoverlapping(tag_out.as_ptr(), tag, TAG_SIZE);
    }
    ResultCode::Ok
}

unsafe extern "C" fn xchacha_decrypt(
    _context: *mut c_void,
    key: *const u8,
    nonce: *const u8,
    aad: *const u8,
    aad_length: usize,
    ciphertext: *const u8,
    plaintext: *mut u8,
    length: usize,
    tag: *const u8,
) -> ResultCode {
    if key.is_null()
        || nonce.is_null()
        || (aad.is_null() && aad_length != 0)
        || (ciphertext.is_null() && length != 0)
        || tag.is_null()
    {
        return ResultCode::Invalid;
    }
    let key = read_key(key);
    let nonce = read_nonce(nonce);
    let aad = if aad_length == 0 {
        &[][..]
    } else {
        unsafe { core::slice::from_raw_parts(aad, aad_length) }
    };
    let ct = if length == 0 {
        &[][..]
    } else {
        unsafe { core::slice::from_raw_parts(ciphertext, length) }
    };
    let mut buf = vec![0u8; length];
    buf.copy_from_slice(ct);
    let aead = XChaCha20Poly1305::new((&key).into());
    let n = aead::Nonce::<XChaCha20Poly1305>::from(nonce);
    let tag_arr = read_tag(tag);
    let tag_ref: &aead::Tag<XChaCha20Poly1305> = tag_arr.as_slice().into();
    if aead
        .decrypt_in_place_detached(&n, aad, &mut buf, tag_ref)
        .is_err()
    {
        return ResultCode::Auth;
    }
    // verify-only `plaintext == NULL` is supported via internal copy.
    if !plaintext.is_null() && length != 0 {
        unsafe {
            core::ptr::copy_nonoverlapping(buf.as_ptr(), plaintext, length);
        }
    }
    ResultCode::Ok
}

pub fn install_reviewed_crypto_provider() -> ResultCode {
    let provider = CryptoProvider {
        name: c"rustcrypto-reviewed".as_ptr(),
        version: c"pinned-in-lockfile".as_ptr(),
        audit_reference: c"reviewed, not formally audited".as_ptr(),
        assurance: CryptoAssurance::ExternalReviewed,
        context: core::ptr::null_mut(),
        hkdf_sha256: Some(hkdf_sha256),
        xchacha20_poly1305_encrypt: Some(xchacha_encrypt),
        xchacha20_poly1305_decrypt: Some(xchacha_decrypt),
    };
    Security::set_crypto_provider(&provider)
}

// Keep ffi referenced for no_std linkage clarity.
#[allow(dead_code)]
fn _ffi(_: ffi::ResultCode) {}
