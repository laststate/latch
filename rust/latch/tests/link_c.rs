// SPDX-License-Identifier: Apache-2.0
// Host-only real Rust↔C link test. Compiled only with `--features link-c`.
#![cfg(feature = "link-c")]

use laststate_latch::ffi::ResultCode;
use laststate_latch::lep::crc32;

#[link(name = "latch")]
unsafe extern "C" {
    fn ls_security_crypto_provider_ready() -> bool;
}

#[test]
fn links_real_c_runtime() {
    assert_eq!(crc32(b"123456789"), 0xcbf4_3926);
    let _ = unsafe { ls_security_crypto_provider_ready() };
    assert!(matches!(ResultCode::Ok, ResultCode::Ok));
}
