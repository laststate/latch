// SPDX-License-Identifier: Apache-2.0
//! Safe security facade. Key bytes are never exposed; no `Debug` of key material.
use crate::ffi::{self, ResultCode};
use core::ffi::{c_char, c_void};

pub const KEY_SIZE: usize = 32;

/// 32-byte key; zeroized on drop. No `Debug`/`Display`.
pub struct Key {
    bytes: [u8; KEY_SIZE],
}

impl Key {
    pub fn new(bytes: [u8; KEY_SIZE]) -> Self {
        Self { bytes }
    }
}

impl Drop for Key {
    fn drop(&mut self) {
        unsafe { ffi::ls_secure_zero(self.bytes.as_mut_ptr().cast::<c_void>(), self.bytes.len()) };
        self.bytes.fill(0);
    }
}

#[repr(C)]
pub struct SecurityPolicy {
    pub algorithm: SecurityAlgorithm,
    pub key_id: u32,
    pub reject_plaintext: bool,
    pub allow_legacy_hmac: bool,
}

pub type Policy = SecurityPolicy;

#[repr(i32)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum SecurityAlgorithm {
    HmacSha256 = 1,
    XChaCha20Poly1305 = 2,
}

#[repr(i32)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum CryptoAssurance {
    Unspecified = 0,
    TestOnly = 1,
    ExternalReviewed = 2,
    ExternalAudited = 3,
}

#[repr(C)]
pub struct CryptoProvider {
    pub name: *const c_char,
    pub version: *const c_char,
    pub audit_reference: *const c_char,
    pub assurance: CryptoAssurance,
    pub context: *mut c_void,
    pub hkdf_sha256: Option<
        unsafe extern "C" fn(
            *mut c_void,
            *const u8,
            usize,
            *const u8,
            usize,
            *const u8,
            usize,
            *mut u8,
            usize,
        ) -> ResultCode,
    >,
    pub xchacha20_poly1305_encrypt: Option<
        unsafe extern "C" fn(
            *mut c_void,
            *const u8,
            *const u8,
            *const u8,
            usize,
            *const u8,
            *mut u8,
            usize,
            *mut u8,
        ) -> ResultCode,
    >,
    pub xchacha20_poly1305_decrypt: Option<
        unsafe extern "C" fn(
            *mut c_void,
            *const u8,
            *const u8,
            *const u8,
            usize,
            *const u8,
            *mut u8,
            usize,
            *const u8,
        ) -> ResultCode,
    >,
}

#[repr(C)]
pub struct EntropyProvider {
    pub name: *const c_char,
    pub version: *const c_char,
    pub audit_reference: *const c_char,
    pub assurance: CryptoAssurance,
    pub context: *mut c_void,
    pub random: Option<unsafe extern "C" fn(*mut c_void, *mut u8, usize) -> ResultCode>,
}

pub const X25519_PUBLIC_KEY_SIZE: usize = 32;
pub const X25519_SECRET_SIZE: usize = 32;
pub const MLKEM768_CIPHERTEXT_SIZE: usize = 1088;
pub const MLKEM768_PUBLIC_KEY_SIZE: usize = 1184;
pub const MLKEM768_SHARED_KEY_SIZE: usize = 32;
pub const ED25519_SIGNATURE_SIZE: usize = 64;
pub const MLDSA65_SIGNATURE_SIZE: usize = 3309;

type X25519PublicFn = unsafe extern "C" fn(*mut c_void, *const u8, *mut u8) -> ResultCode;
type X25519AgreeFn =
    unsafe extern "C" fn(*mut c_void, *const u8, *const u8, *mut u8) -> ResultCode;
type KemEncapsulateFn =
    unsafe extern "C" fn(*mut c_void, *const u8, *mut u8, *mut u8) -> ResultCode;
type KemDecapsulateFn = unsafe extern "C" fn(*mut c_void, *const u8, *mut u8) -> ResultCode;
type Ed25519SignFn = unsafe extern "C" fn(*mut c_void, *const u8, usize, *mut u8) -> ResultCode;
type Ed25519VerifyFn =
    unsafe extern "C" fn(*mut c_void, *const u8, usize, *const u8) -> ResultCode;
type MldsaSignFn =
    unsafe extern "C" fn(*mut c_void, *const u8, usize, *const c_char, *mut u8) -> ResultCode;
type MldsaVerifyFn =
    unsafe extern "C" fn(*mut c_void, *const u8, usize, *const c_char, *const u8) -> ResultCode;

/// LEP v3 hybrid provider. Latch supplies no primitives; all callbacks come
/// from a maintained external implementation and are mandatory.
#[repr(C)]
pub struct PqCryptoProvider {
    pub name: *const c_char,
    pub version: *const c_char,
    pub audit_reference: *const c_char,
    pub assurance: CryptoAssurance,
    pub context: *mut c_void,
    pub x25519_public: Option<X25519PublicFn>,
    pub x25519_agree: Option<X25519AgreeFn>,
    pub mlkem768_encapsulate: Option<KemEncapsulateFn>,
    pub mlkem768_decapsulate: Option<KemDecapsulateFn>,
    pub ed25519_sign: Option<Ed25519SignFn>,
    pub ed25519_verify: Option<Ed25519VerifyFn>,
    pub mldsa65_sign: Option<MldsaSignFn>,
    pub mldsa65_verify: Option<MldsaVerifyFn>,
}

pub struct Security;

impl Security {
    pub fn set_key(key: &Key) -> ResultCode {
        // Key bytes stay opaque to callers; C copies them. Not exposed.
        // SAFETY: key is valid for `KEY_SIZE`.
        unsafe { ffi::ls_security_set_key(key.bytes.as_ptr(), key.bytes.len()) }
    }

    pub fn clear_key() {
        unsafe { ffi::ls_security_clear_key() }
    }

    pub fn set_policy(policy: &Policy) -> ResultCode {
        if policy.key_id == 0 {
            return ResultCode::Invalid;
        }
        unsafe { ffi::ls_security_set_policy(policy as *const Policy as *const c_void) }
    }

    /// Installs the shared audited C provider (libsodium adapter) through FFI.
    pub fn install_libsodium_provider() -> ResultCode {
        unsafe { ffi::ls_libsodium_set_crypto_provider() }
    }

    pub fn install_libsodium_entropy() -> ResultCode {
        unsafe { ffi::ls_libsodium_set_entropy_provider() }
    }

    pub fn set_entropy_provider(provider: &EntropyProvider) -> ResultCode {
        unsafe {
            ffi::ls_security_set_entropy_provider(
                provider as *const EntropyProvider as *const c_void,
            )
        }
    }

    pub fn set_crypto_provider(provider: &CryptoProvider) -> ResultCode {
        unsafe {
            ffi::ls_security_set_crypto_provider(provider as *const CryptoProvider as *const c_void)
        }
    }

    /// Optional RustCrypto provider. NOT formally audited. Requires
    /// `reviewed-crypto-provider` + `acknowledge-reviewed-not-audited` features.
    /// Rejected by `LS_REQUIRE_EXTERNAL_CRYPTO_PROVIDER`.
    #[cfg(all(
        feature = "reviewed-crypto-provider",
        feature = "acknowledge-reviewed-not-audited"
    ))]
    pub fn install_reviewed_crypto_provider() -> ResultCode {
        crate::reviewed_crypto::install_reviewed_crypto_provider()
    }

    pub fn clear_crypto_provider() {
        unsafe { ffi::ls_security_clear_crypto_provider() }
    }

    pub fn clear_entropy_provider() {
        unsafe { ffi::ls_security_clear_entropy_provider() }
    }

    pub fn provider_ready() -> bool {
        unsafe { ffi::ls_security_crypto_provider_ready() }
    }

    pub fn set_pq_provider(provider: &PqCryptoProvider) -> ResultCode {
        unsafe {
            ffi::ls_security_set_pq_provider(provider as *const PqCryptoProvider as *const c_void)
        }
    }

    pub fn clear_pq_provider() {
        unsafe { ffi::ls_security_clear_pq_provider() }
    }

    pub fn pq_ready() -> bool {
        unsafe { ffi::ls_security_pq_provider_ready() }
    }

    pub fn entropy_ready() -> bool {
        unsafe { ffi::ls_security_entropy_provider_ready() }
    }

    pub fn random(output: &mut [u8]) -> ResultCode {
        unsafe { ffi::ls_security_random(output.as_mut_ptr(), output.len()) }
    }
}
