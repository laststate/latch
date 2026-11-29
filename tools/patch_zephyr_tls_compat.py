# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/patch_zephyr_tls_compat.py
#
# CI-only helper: newer upstream Zephyr fetches an mbedTLS whose session API
# declarations are conditional, while sockets_tls.c calls them unconditionally.
# Insert compatible forward declarations after the include block so the
# native_sim TLS integration keeps compiling without editing vendored source
# in this repository (the file is downloaded during CI).

from __future__ import annotations

import pathlib
import sys

MARK = "/* Latch CI compat: mbedTLS session API declarations */"
DECLARATIONS = """/* Latch CI compat: mbedTLS session API declarations */
#ifndef LATCH_MBEDTLS_SESSION_COMPAT_H
#define LATCH_MBEDTLS_SESSION_COMPAT_H
typedef struct mbedtls_ssl_context mbedtls_ssl_context;
typedef struct mbedtls_ssl_session mbedtls_ssl_session;
typedef struct mbedtls_ssl_config mbedtls_ssl_config;
int mbedtls_ssl_get_session(const mbedtls_ssl_context *, mbedtls_ssl_session *);
int mbedtls_ssl_set_session(mbedtls_ssl_context *, const mbedtls_ssl_session *);
int mbedtls_ssl_conf_session_cache(mbedtls_ssl_config *, void *,
                                   int (*)(void *, mbedtls_ssl_session *),
                                   int (*)(void *, const mbedtls_ssl_session *));
#endif
"""


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: patch_zephyr_tls_compat.py <sockets_tls.c>", file=sys.stderr)
        return 2
    path = pathlib.Path(sys.argv[1])
    if not path.is_file():
        print(f"file not found: {path}", file=sys.stderr)
        return 2
    text = path.read_text(encoding="utf-8")
    if MARK in text:
        return 0
    lines = text.splitlines(keepends=True)
    includes = [index for index, line in enumerate(lines)
                if line.lstrip().startswith("#include")]
    if not includes:
        print("no include block found", file=sys.stderr)
        return 1
    lines.insert(max(includes) + 1, DECLARATIONS + "\n")
    path.write_text("".join(lines), encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
