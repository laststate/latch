#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/footprint_table.py
#
# D3 footprint table per profile. Builds Latch for a target per
# LS_PROFILE (minimal/standard/rich) into <build-root>/arm-<name>,
# measures with tools/measure_footprint.py, and emits a Markdown
# table. NOT hardware-tested; archive-member aggregate, not final
# linked firmware. Use `measure_footprint.py` on your final image for
# real numbers.
#
# Example:
#   python tools/footprint_table.py \
#     --tool .tools/arm-none-eabi/official/bin/arm-none-eabi-size.exe \
#     --build-root build --target arm-cortex-m4
"""Emit a per-profile footprint table."""
import argparse, subprocess, sys, shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PROFILES = [("minimal", 1), ("standard", 2), ("rich", 3)]

def run(cmd):
    return subprocess.run(cmd, cwd=ROOT, check=False, capture_output=True, text=True)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tool", required=True, help="size tool, e.g. arm-none-eabi-size")
    ap.add_argument("--build-root", default="build")
    ap.add_argument("--target", default="arm-cortex-m4", help="cmake configure preset")
    ap.add_argument("--artifact", default="liblatch.a")
    args = ap.parse_args()
    size_tool = shutil.which(args.tool) or args.tool

    rows = []
    for name, prof in PROFILES:
        bd = ROOT / args.build_root / f"footprint-{name}"
        run(["cmake", "--preset", args.target, "-S", str(ROOT), "-B", str(bd),
             f"-DLS_PROFILE={prof}"])
        run(["cmake", "--build", str(bd)])
        artifact = bd / args.artifact
        out = run([sys.executable, str(ROOT / "tools/measure_footprint.py"), str(artifact),
                   "--tool", size_tool, "--format", "json"])
        flash = ram = None
        if out.returncode == 0:
            import json
            data = json.loads(out.stdout)
            m = data
            flash = m.get("flash_estimate_bytes", m.get("flash_estimate"))
            ram = m.get("static_ram_estimate_bytes", m.get("ram_estimate"))
        rows.append((name, flash, ram))

    print("| profile | flash estimate (.text+.data) | static RAM estimate (.data+.bss) |")
    print("| --- | ---: | ---: |")
    for name, flash, ram in rows:
        print(f"| {name} | {flash if flash is not None else 'n/a'} | {ram if ram is not None else 'n/a'} |")
    print()
    print("NOT hardware-tested; archive-member aggregate, not final linked firmware.")
    print("Measure your final image with `python tools/measure_footprint.py <image> --tool arm-none-eabi-size`.")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
