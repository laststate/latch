# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/test_cpack_archive.py
#
# CPack archive test. Validates package layout and contents.
#
# Heap-free, bounded, deterministic.

#!/usr/bin/env python3
"""Extract a CPack archive and build a clean external C/C++ consumer."""

from __future__ import annotations

import argparse
import shutil
import subprocess
import tempfile
from pathlib import Path


def run(command: list[str]) -> None:
    completed = subprocess.run(command, text=True, capture_output=True)
    if completed.returncode != 0:
        detail = (completed.stderr or completed.stdout or "no output")[:1200]
        raise SystemExit("PACKAGE_CMAKE_ERROR: " + detail.replace("\n", " | "))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--consumer", type=Path, required=True)
    parser.add_argument("--config", default="Release")
    args = parser.parse_args()
    archive = args.archive.resolve()
    if not archive.is_file():
        raise SystemExit(f"archive does not exist: {archive}")
    with tempfile.TemporaryDirectory(prefix="latch-package-") as directory:
        root = Path(directory)
        shutil.unpack_archive(archive, root / "prefix")
        prefixes = list((root / "prefix").glob("*/lib/cmake/laststate-latch"))
        if len(prefixes) != 1:
            raise SystemExit(f"expected one packaged CMake config, found {len(prefixes)}")
        prefix = prefixes[0].parents[2]
        build = root / "consumer-build"
        # The exported imported locations may live in a config-specific file
        # (...-targets-debug.cmake) or in the plain targets file. Match the
        # archive's actual shape instead of assuming --config names a config
        # the exporter wrote.
        config_files = []
        for libdir in ("lib", "lib64"):
            config_files.extend((prefix / libdir / "cmake/laststate-latch").glob(
                "laststate-latch-targets-*.cmake"))
        imported_config = ""
        if config_files:
            imported_config = config_files[0].name.split("targets-", 1)[1].removesuffix(".cmake").capitalize()
        # Accept whatever config the exporter wrote (Debug, Release or none).
        config_map = "DEBUG;RELEASE;RELWITHDEBINFO;MINSIZEREL;NONE"
        cmake_argv = ["cmake", "-S", str(args.consumer.resolve()), "-B", str(build),
                      f"-DCMAKE_PREFIX_PATH={prefix}",
                      f"-DCMAKE_BUILD_TYPE={imported_config}"]
        for requested in ("DEBUG", "RELEASE"):
            cmake_argv.append(f"-DCMAKE_MAP_IMPORTED_CONFIG_{requested}={config_map}")
        run(cmake_argv)
        run(["cmake", "--build", str(build), "--config", args.config])
        c_program = build / ("c-consumer.exe" if shutil.which("where") else "c-consumer")
        if not c_program.exists() and (build / args.config / "c-consumer.exe").exists():
            c_program = build / args.config / "c-consumer.exe"
        run([str(c_program)])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
