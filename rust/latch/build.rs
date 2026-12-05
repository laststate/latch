// SPDX-License-Identifier: Apache-2.0
// No-op by default. Only the test-only `link-c` feature emits link search paths.
fn main() {
    println!("cargo:rerun-if-changed=build.rs");
    println!("cargo:rerun-if-env-changed=LATCH_C_LIB_DIR");
    #[cfg(feature = "link-c")]
    {
        if let Ok(dir) = std::env::var("LATCH_C_LIB_DIR") {
            println!("cargo:rustc-link-search=native={dir}");
            println!("cargo:rustc-link-lib=static=latch");
            #[cfg(feature = "link-c-libsodium")]
            {
                println!("cargo:rustc-link-lib=static=latch-crypto-libsodium");
                println!("cargo:rustc-link-lib=dylib=sodium");
            }
        }
    }
}
