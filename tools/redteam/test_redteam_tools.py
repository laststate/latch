# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/test_redteam_tools.py
#
# Self-checks for the red-team simulation tooling.
#
# Heap-free, bounded, deterministic.

import contextlib
import io
import os
import sys
import tempfile
import unittest

from .report import Result, summary
from .runner import run_cmd
from .sim_lep import classify_lep, encrypted_envelope, find_harness
from .ui import UI


class CoreTest(unittest.TestCase):
    def test_json_ui_emits_no_ansi(self):
        ui = UI(json=True)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            ui.ok("done")
        self.assertNotIn("\x1b[", out.getvalue())
        self.assertIn("◆", out.getvalue())

    def test_summary_counts_statuses(self):
        results = [Result("a", "PASS", ""), Result("b", "FAIL", "x"), Result("c", "SKIP", "no tool")]
        self.assertEqual(summary(results), {"pass": 1, "fail": 1, "skip": 1})

    def test_runner_timeout_is_recorded_not_raised(self):
        r = run_cmd([sys.executable, "-c", "import time; time.sleep(5)"], timeout_s=1)
        self.assertTrue(r.timed_out)
        self.assertNotEqual(r.rc, 0)

    def test_lep_rejects_bad_magic(self):
        case = classify_lep(b"XXXX" + b"\0" * 32)
        self.assertIn(case.expected, {"EINVAL", "EAUTH", "ECORRUPT"})

    def test_harness_rejects_null_workspace_on_encrypted_envelope(self):
        path = find_harness(os.environ.get("LATCH_REDTEAM_HARNESS"))
        if path is None:
            self.skipTest("harness not built")
        with tempfile.TemporaryDirectory() as directory:
            input_path = os.path.join(directory, "encrypted.bin")
            with open(input_path, "wb") as stream:
                stream.write(encrypted_envelope())
            r = run_cmd([path, "lep-null", input_path], timeout_s=10)
        self.assertEqual(r.rc, 0, r.stderr)
        self.assertIn("RESULT EINVAL", r.stdout)

    def test_harness_unknown_subcommand_is_usage_error(self):
        path = find_harness(os.environ.get("LATCH_REDTEAM_HARNESS"))
        if path is None:
            self.skipTest("harness not built")
        r = run_cmd([path, "not-a-mode", "does-not-exist.bin"], timeout_s=10)
        self.assertEqual(r.rc, 2)
        self.assertIn("unknown subcommand", r.stderr)
        self.assertNotIn("RESULT", r.stdout)

    def test_harness_prints_result_token(self):
        # The harness is optional in this test environment; when present it must
        # print a RESULT line and exit 0 for a valid subcommand.
        path = os.environ.get("LATCH_REDTEAM_HARNESS")
        if not path or not os.path.exists(path):
            self.skipTest("harness not built")
        with tempfile.NamedTemporaryFile() as f:
            f.write(b"not-a-lep-envelope")
            f.flush()
            r = run_cmd([path, "lep", f.name], timeout_s=10)
        self.assertEqual(r.rc, 0)
        self.assertRegex(r.stdout, r"RESULT [A-Z]+")


if __name__ == "__main__":
    unittest.main()
