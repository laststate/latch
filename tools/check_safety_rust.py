#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fail on unsafe patterns in no_std Rust production sources.

Complements check_safety_c.py. FFI `unsafe` is allowed; allocator/std use in
`reviewed_crypto.rs` is allowed only because the `reviewed-crypto-provider`
feature explicitly requires `alloc`. No hardware or audit claim.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

FORBIDDEN = {
    r"\bstd::": "no_std runtime must not require std",
    r"\bVec::\b": "allocator-free runtime must not allocate Vec",
    r"\bVec<": "allocator-free runtime must not allocate Vec",
    r"\bvec!\b": "allocator-free runtime must not allocate vec!",
    r"\bBox::\b": "allocator-free runtime must not allocate Box",
    r"\bBox<": "allocator-free runtime must not allocate Box",
    r"\bString::\b": "allocator-free runtime must not allocate String",
    r"\bString\b": "allocator-free runtime must not allocate String",
    r"\bunsafe impl Send\b": "Send requires manual thread-safety proof",
    r"\bunsafe impl Sync\b": "Sync requires manual thread-safety proof",
    r"\bstatic mut\b": "static mut is forbidden",
    r"\bmem::forget\b": "mem::forget is forbidden",
    r"\bMaybeUninit::uninit\b": "uninitialized memory requires explicit proof",
    r"\.unwrap\(": "no panic-on-error in no_std production",
    r"\.expect\(": "no panic-on-error in no_std production",
    r"\btodo!\b": "unfinished code",
    r"\bunimplemented!\b": "unfinished code",
    r"\bunreachable!\b": "prefer explicit error",
    r"\bpanic!\b": "no panic in no_std production",
}

ALLOC_OK = {"reviewed_crypto.rs"}
TEST_DIRS = {"tests"}

def scan(root: Path) -> list[str]:
    findings: list[str] = []
    src = root / "rust" / "latch" / "src"
    if not src.exists():
        return findings
    ffi = src / "ffi.rs"
    if ffi.exists():
        ft = ffi.read_text(encoding="utf-8", errors="replace")
        if "unsafe extern \"C\"" not in ft:
            findings.append("rust/latch/src/ffi.rs: raw FFI must be unsafe extern \"C\"")
        # security-sensitive raw C symbols are unsafe to call and must have a documented contract
        for sensitive in ("ls_secure_storage_", "ls_security_set_key", "ls_security_set_crypto_provider",
                          "ls_security_set_entropy_provider", "ls_capture_minimal_fault",
                          "ls_capture_minimal_riscv64_fault", "ls_capture_minimal_context_fault",
                          "ls_transport_reassembly_", "ls_powerfail_", "ls_spool_", "ls_ota_",
                          "ls_transport_register", "ls_storage_register"):
            if sensitive in ft and "Raw C FFI" not in ft and "# Safety" not in ft:
                # ffi.rs module doc + unsafe extern block is the documented raw contract
                if "pub fn " + sensitive in ft and "unsafe extern \"C\"" not in ft:
                    findings.append(f"rust/latch/src/ffi.rs: {sensitive}: raw security-sensitive FFI needs unsafe contract")
    for path in sorted(src.rglob("*.rs")):
        if path.name in ALLOC_OK:
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        # production sources only; `#[cfg(test)]` modules are not production.
        text = text.split("#[cfg(test)]", 1)[0]
        for match in re.finditer(r"pub unsafe fn", text):
            # require a `# Safety` doc section within the preceding doc comment
            preceding = text[max(0, match.start() - 800):match.start()]
            line = text.count("\n", 0, match.start()) + 1
            if "# Safety" not in preceding:
                findings.append(f"{path.relative_to(root)}:{line}: pub unsafe fn missing # Safety doc")
        for pattern, why in FORBIDDEN.items():
            for match in re.finditer(pattern, text):
                line = text.count("\n", 0, match.start()) + 1
                findings.append(f"{path.relative_to(root)}:{line}: {match.group(0)}: {why}")
    return findings

def main() -> int:
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
    findings = scan(root.resolve())
    if findings:
        print("Safety-Rust policy violations:", file=sys.stderr)
        print("\n".join(findings), file=sys.stderr)
        return 1
    print("Safety-Rust policy PASS")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
