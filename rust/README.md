# Rust SDK

`laststate-latch` is a `#![no_std]` binding layer over the C runtime. It adds safe wrappers for breadcrumbs, metrics, captures, RAII spans, runtime init, security provider installation, provisioning, authenticated LEP receive, and caller-owned storage/transport boundaries without allocating. The final firmware links this crate with the C Latch libraries for its architecture (including `latch-crypto-libsodium` for production); no `#[link]` or Cargo build script is added by default. Production crypto is provider-first; `builtin-unqualified` is development-only.

```rust
use core::ffi::c_str;
use laststate_latch::{breadcrumb, metric_u32, Span};

breadcrumb(c_str!("boot_complete"));
metric_u32(c_str!("battery_mv"), 3712);
let _span = Span::begin(7);
```
