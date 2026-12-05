// SPDX-License-Identifier: Apache-2.0
// Host-only real Rust↔C link test. Compiled only with `--features link-c`.
#![cfg(feature = "link-c")]

use laststate_latch::ffi::ResultCode;
use laststate_latch::lep::crc32;

#[link(name = "latch")]
unsafe extern "C" {
    fn ls_security_crypto_provider_ready() -> bool;
    fn ls_transport_clear();
    fn ls_capture_minimal_prepare();
    fn ls_minimal_snapshot_clear();
    fn ls_transport_result_is_retryable(result: laststate_latch::ResultCode) -> bool;
    fn ls_previous_boot_crashed() -> bool;
}

#[test]
fn links_real_c_runtime() {
    assert_eq!(crc32(b"123456789"), 0xcbf4_3926);
    let _ = unsafe { ls_security_crypto_provider_ready() };
    unsafe {
        ls_transport_clear();
    }
    unsafe {
        ls_capture_minimal_prepare();
    }
    unsafe {
        ls_minimal_snapshot_clear();
    }
    let _ = unsafe { ls_transport_result_is_retryable(ResultCode::Again) };
    let _ = unsafe { ls_previous_boot_crashed() };
    assert!(matches!(ResultCode::Ok, ResultCode::Ok));
}
